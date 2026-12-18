/*
 * Attack height sounds: the opponent's move is read from the game's fight
 * data (outside the game, ReadProcessMemory on this helper's own thread, so
 * the game does no extra work) and a short sound plays as each attack starts:
 * high / mid / low / special mid / unblockable. Found 2026-11-11 (NOTES.md
 * "Attack height"):
 *
 *   [exe + root] -> battle object; +0x30 / +0x38 = player 0 / player 1 block
 *   block + 0x511  attack type (dword; low byte 1 low, 2 mid, 4 special mid,
 *                  5 high, 7 unblockable, 0x0a throw; 0xc00000 = recovering)
 *   block + 0x550  move id (changes with every move, so jab, jab plays twice)
 *   block + self, + self + 0x80  pointers back to the block (used to recognise
 *                  it; self was 0x3540 until the 2026-11-11 patch moved it to
 *                  0x3600, so it is searched for when neither fits)
 *   block + 0x168  fighter id (small number, a sanity check)
 *
 * root changes with every game patch, so it is found by scanning the exe's
 * writable data sections (from its own section table) for a pointer whose
 * +0x30 and +0x38 are two such blocks, and kept in attack_root.txt with the
 * exe's build stamp. The type moves before the hit: about 0.2 s ahead of the
 * active frames for a 13-frame mid.
 *
 * The game's process id comes from the pipe connection (main.c) and its exe
 * base from the first module; no process list or memory-map walk (Defender's
 * machine-learning scan removed a build that did both, NOTES.md "Defender").
 *
 * The mod sends "A<tab>me<tab>mode" while a fight is on screen and no menu is
 * open (me = the player's PlayerNumber; mode 1 = opponent's attacks, 2 = your
 * own, 3 = both), "A0" otherwise. Your own attacks play on your side of the
 * screen and quieter, so the opponent's stand out when both are on. "T atk_demo" plays each sound
 * with its name.
 */
#include "access.h"
#include <psapi.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>
#include <mmsystem.h>

#define OFF_TYPE   0x511
#define OFF_MOVE   0x550
#define OFF_CHAR   0x168
#define OFF_P0     0x30
#define SELF_LO    0x3000          /* where the back pointers may be searched for */
#define SELF_HI    0x4000

static volatile LONG s_cfg = -1;        /* me * 4 + mode (1 opponent, 2 self, 3 both); -1 = off */
static HANDLE s_proc;
static uintptr_t s_exe, s_exe_size, s_root;
static uintptr_t s_sections;            /* offset of the exe's section table */
static unsigned s_nsec;
static DWORD s_stamp;
static DWORD s_next_scan;               /* the object only exists once a fight has loaded: retry */
static uintptr_t s_self = 0x3600;       /* back pointer offset in this build */
static const uintptr_t KNOWN_SELF[] = { 0x3600, 0x3540 };

static int rd(uintptr_t a, void *out, size_t n) {
    SIZE_T got = 0;
    return s_proc && ReadProcessMemory(s_proc, (LPCVOID)a, out, n, &got) && got == n;
}
static uintptr_t rq(uintptr_t a) { uintptr_t v = 0; return rd(a, &v, 8) ? v : 0; }
static int heap_ptr(uintptr_t v) { return v >= 0x10000000000ull && v < 0x7ff000000000ull && !(v & 7); }

static int block_at(uintptr_t b, uintptr_t self) {
    unsigned id = 0xffffffff;
    return heap_ptr(b) && rq(b + self) == b && rq(b + self + 0x80) == b
        && rd(b + OFF_CHAR, &id, 4) && id < 200;
}
static int valid_block(uintptr_t b) { return block_at(b, s_self); }

/* the back pointer offset of a pair of blocks: the known ones first, then a
   search of the block for a pointer to itself repeated 0x80 further on */
static uintptr_t find_self(uintptr_t b0, uintptr_t b1) {
    for (size_t i = 0; i < sizeof KNOWN_SELF / sizeof *KNOWN_SELF; i++)
        if (block_at(b0, KNOWN_SELF[i]) && block_at(b1, KNOWN_SELF[i])) return KNOWN_SELF[i];
    static uintptr_t w[(SELF_HI - SELF_LO + 0x88) / 8];
    if (!rd(b0 + SELF_LO, w, sizeof w)) return 0;
    for (size_t k = 0; k + 16 < sizeof w / 8; k++)
        if (w[k] == b0 && w[k + 16] == b0) {
            uintptr_t self = SELF_LO + k * 8;
            if (block_at(b0, self) && block_at(b1, self)) return self;
        }
    return 0;
}

static int open_game(void) {
    if (s_proc) {
        DWORD code = 0;
        if (GetExitCodeProcess(s_proc, &code) && code == STILL_ACTIVE) return 1;
        CloseHandle(s_proc); s_proc = NULL; s_exe = 0; s_root = 0;
    }
    DWORD pid = g_game_pid;
    if (!pid) return 0;
    s_proc = OpenProcess(PROCESS_VM_READ | PROCESS_QUERY_INFORMATION, FALSE, pid);
    if (!s_proc) { log_line("attack: OpenProcess failed %lu", GetLastError()); return 0; }
    /* the first module of a process is its exe */
    HMODULE mod = NULL; DWORD need = 0;
    IMAGE_NT_HEADERS64 nt; DWORD lfanew = 0;
    if (!K32EnumProcessModules(s_proc, &mod, sizeof mod, &need) || !mod) {
        log_line("attack: exe module not found (%lu)", GetLastError()); goto fail;
    }
    s_exe = (uintptr_t)mod;
    if (!rd(s_exe + 0x3c, &lfanew, 4) || !rd(s_exe + lfanew, &nt, sizeof nt)
        || nt.Signature != IMAGE_NT_SIGNATURE || (nt.FileHeader.Characteristics & IMAGE_FILE_DLL)) {
        log_line("attack: exe header not readable"); goto fail;
    }
    s_stamp = nt.FileHeader.TimeDateStamp;         /* changes with every build */
    s_exe_size = nt.OptionalHeader.SizeOfImage;
    s_sections = lfanew + offsetof(IMAGE_NT_HEADERS64, OptionalHeader) + nt.FileHeader.SizeOfOptionalHeader;
    s_nsec = nt.FileHeader.NumberOfSections;
    log_line("attack: exe at %llx size %llx stamp %08lx", (unsigned long long)s_exe, (unsigned long long)s_exe_size, s_stamp);
    return 1;
fail:
    CloseHandle(s_proc); s_proc = NULL; s_exe = 0;
    return 0;
}

static void root_file(wchar_t *p) { wcscpy(p, g_mod_dir); wcscat(p, L"..\\attack_root.txt"); }

static int root_ok(uintptr_t root) {
    uintptr_t obj = rq(s_exe + root);
    return heap_ptr(obj) && valid_block(rq(obj + OFF_P0)) && valid_block(rq(obj + OFF_P0 + 8));
}

/* place (in the exe) holds v; v + 0x30 / + 0x38 two blocks? -> root or 0, sets s_self */
static uintptr_t root_with_pair(uintptr_t place, uintptr_t v) {
    uintptr_t pair[2];
    if (!rd(v + OFF_P0, pair, 16) || !heap_ptr(pair[0]) || !heap_ptr(pair[1]) || pair[0] == pair[1]) return 0;
    uintptr_t self = find_self(pair[0], pair[1]);
    if (!self) return 0;
    s_self = self;
    return place - s_exe;
}

/* look through one chunk of exe data for the battle object pointer */
static uintptr_t scan_chunk(uintptr_t p, const uintptr_t *buf, size_t n) {
    for (size_t i = 0; i < n / 8; i++) {
        uintptr_t v = buf[i];
        if (!heap_ptr(v)) continue;
        uintptr_t root = root_with_pair(p + i * 8, v);
        if (root) return root;
    }
    return 0;
}

/* scan the exe's writable data sections for the battle object pointer (once per build) */
static uintptr_t scan_root(void) {
    DWORD t0 = GetTickCount();
    static uintptr_t buf[0x10000 / 8];
    static IMAGE_SECTION_HEADER sec[96];
    unsigned nsec = s_nsec < 96 ? s_nsec : 96;
    if (!nsec || !rd(s_exe + s_sections, sec, nsec * sizeof *sec)) {
        log_line("attack: exe section table not readable"); return 0;
    }
    for (unsigned j = 0; j < nsec; j++) {
        DWORD ch = sec[j].Characteristics;
        if (!(ch & IMAGE_SCN_MEM_WRITE) || (ch & IMAGE_SCN_MEM_EXECUTE)) continue;     /* data only */
        uintptr_t base = s_exe + sec[j].VirtualAddress;
        uintptr_t end = base + (sec[j].Misc.VirtualSize ? sec[j].Misc.VirtualSize : sec[j].SizeOfRawData);
        end &= ~(uintptr_t)7;
        for (uintptr_t p = base; p < end; p += sizeof buf) {
            size_t n = end - p < sizeof buf ? end - p : sizeof buf;
            uintptr_t root = 0;
            if (rd(p, buf, n)) root = scan_chunk(p, buf, n);
            else                    /* a page in the chunk is not readable: page by page */
                for (uintptr_t q = p; q < p + n && !root; q += 0x1000) {
                    size_t m = p + n - q < 0x1000 ? p + n - q : 0x1000;
                    if (rd(q, buf, m)) root = scan_chunk(q, buf, m);
                }
            if (root) {
                log_line("attack: root exe+%llx (blocks point back at +%llx) found in %lu ms",
                         (unsigned long long)root, (unsigned long long)s_self, GetTickCount() - t0);
                return root;
            }
        }
    }
    log_line("attack: no battle object found (%lu ms); game layout changed?", GetTickCount() - t0);
    return 0;
}

static int find_root(void) {
    if (s_root && root_ok(s_root)) return 1;
    wchar_t path[MAX_PATH]; root_file(path);
    FILE *f = _wfopen(path, L"r");
    if (f) {
        unsigned long stamp = 0; unsigned long long off = 0, self = 0;
        int n = fscanf(f, "%lx %llx %llx", &stamp, &off, &self);
        if (n >= 2 && stamp == s_stamp) {
            if (n == 3) s_self = (uintptr_t)self;
            if (root_ok((uintptr_t)off)) { fclose(f); s_root = (uintptr_t)off; return 1; }
        }
        fclose(f);
    }
    if (GetTickCount() < s_next_scan) return 0;
    uintptr_t r = scan_root();
    if (!r) { s_next_scan = GetTickCount() + 3000; return 0; }
    s_root = r;
    f = _wfopen(path, L"w");
    if (f) { fprintf(f, "%08lx %llx %llx\n", s_stamp, (unsigned long long)r, (unsigned long long)s_self); fclose(f); }
    return 1;
}

/* ------------------------------------------------------------------ sounds */
/* height = pitch register, twice over: a short pluck (880 / 440 / 220 Hz)
   and a swing whoosh (band-passed noise, bright and rising for high, falling
   for low). Special mid = mid pluck then low. Unblockable = a low buzz.
   Panned to the opponent's side like the beacon. Throws keep their reed
   notes (ui_sound "throw1"). */
void attack_sound(int code, float pan, float vol) {
    const float g = 0.15f * vol, s = 0.12f * vol;
    switch (code) {
    case 5:  /* high */
        tone(1100, 2200, 0.09f, s, pan, W_SWISH);
        tone(880, 920, 0.07f, g, pan, W_TRI);
        break;
    case 2:  /* mid */
        tone(650, 800, 0.09f, s, pan, W_SWISH);
        tone(440, 440, 0.07f, g, pan, W_TRI);
        break;
    case 1:  /* low */
        tone(520, 260, 0.11f, s, pan, W_SWISH);
        tone(220, 205, 0.09f, g * 1.2f, pan, W_TRI);
        break;
    case 4:  /* special mid: blockable crouching too */
        tone(650, 500, 0.12f, s, pan, W_SWISH);
        tone(440, 440, 0.05f, g, pan, W_TRI);
        tone_at(0.06f, 220, 220, 0.06f, g * 1.2f, pan, W_TRI);
        break;
    case 7:  /* unblockable */
        tone(160, 150, 0.22f, g * 0.8f, pan, W_SAW);
        tone(400, 300, 0.2f, s, pan, W_SWISH);
        break;
    }
}

static DWORD WINAPI demo_thread(LPVOID unused) {
    (void)unused;
    static const struct { const wchar_t *name; int code; } d[] = {
        { L"High", 5 }, { L"Mid", 2 }, { L"Low", 1 }, { L"Special mid", 4 }, { L"Unblockable", 7 } };
    for (int i = 0; i < 5; i++) {
        speak(d[i].name, 1);
        Sleep(650);
        attack_sound(d[i].code, 0, 1);
        Sleep(700);
    }
    return 0;
}
void attack_demo(void) { CloseHandle(CreateThread(NULL, 0, demo_thread, NULL, 0, NULL)); }

/* ------------------------------------------------------------------ watcher */
void attack_watch(int me, int mode) { InterlockedExchange(&s_cfg, mode > 0 && me >= 0 ? me * 4 + mode : -1); }

static DWORD WINAPI watch_thread(LPVOID unused) {
    (void)unused;
    timeBeginPeriod(1);
    unsigned last_move[2] = { 0 }, last_type[2] = { 0 };
    DWORD next_check = 0, last_cue[2] = { 0 };
    int was = -1;
    for (;;) {
        int cfg = (int)s_cfg;
        if (cfg < 0) { was = -1; Sleep(20); continue; }
        if (cfg != was) {               /* a fight, side or mode started: (re)find the data */
            if (!open_game() || !find_root()) { Sleep(500); continue; }
            was = cfg; next_check = 0;
            memset(last_move, 0, sizeof last_move); memset(last_type, 0, sizeof last_type);
        }
        int me = cfg / 4 > 1 ? 1 : cfg / 4, mode = cfg & 3;
        /* slot 0 = opponent, slot 1 = you */
        int idx[2] = { 1 - me, me }, want[2] = { mode & 1, mode & 2 };
        DWORD now = GetTickCount();
        uintptr_t obj = rq(s_exe + s_root);
        int broken = 0;
        for (int k = 0; k < 2 && !broken; k++) {
            if (!want[k]) continue;
            uintptr_t blk = rq(obj + OFF_P0 + 8 * idx[k]);
            if (now >= next_check && !valid_block(blk)) { broken = 1; break; }
            unsigned char raw[OFF_MOVE + 4 - OFF_TYPE];
            if (!rd(blk + OFF_TYPE, raw, sizeof raw)) { broken = 1; break; }
            unsigned type, move;
            memcpy(&type, raw, 4); memcpy(&move, raw + (OFF_MOVE - OFF_TYPE), 4);
            int code = type & 0xff;
            int height = (type >> 16) && (code == 1 || code == 2 || code == 4 || code == 5 || code == 7);
            if (height && (move != last_move[k] || type != last_type[k]) && now - last_cue[k] > 60) {
                float pan = beacon_pan();
                attack_sound(code, k ? -pan : pan, k ? 0.6f : 1.0f);
                last_cue[k] = now;
                log_line("attack %s %d (type %08x move %x)", k ? "own" : "opponent", code, type, move);
            }
            last_move[k] = move; last_type[k] = type;
        }
        if (now >= next_check) next_check = now + 500;     /* blocks rechecked twice a second */
        if (broken) { was = -1; s_root = s_root && root_ok(s_root) ? s_root : 0; Sleep(200); continue; }
        Sleep(2);
    }
    return 0;
}

void attack_init(void) { CloseHandle(CreateThread(NULL, 0, watch_thread, NULL, 0, NULL)); }
