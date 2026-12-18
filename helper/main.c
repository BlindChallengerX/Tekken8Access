/*
 * TekkenA11y helper. Started by the Lua mod when the game starts; exits when
 * the game exits. Reads commands from \\.\pipe\TekkenA11y, one per line:
 *
 *   S1<tab>text     speak, interrupting       S0<tab>text  speak after current
 *   X               stop speech
 *   F<tab>numbers   fight frame for the beacon (see beacon.c)
 *   F0              fight over: beacon silent
 *   BL<tab>numbers  Tekken Ball: screen depth height dist (beacon.c)   BL0 stop
 *   T<tab>name      UI sound (edge, ...), throw break cue (throw1, throw2, throw12),
 *                   combo challenge (stepN, drop, clear)
 *   A<tab>me<tab>m  attack height sounds: me = player number, m 1 opponent / 2 own / 3 both; A0 off
 *   C<tab>key<tab>v config value
 *   L<tab>text      write text to the log
 *
 * Log: %TEMP%\TekkenA11y\helper.log (SAY lines carry millisecond times, to
 * measure key-to-speech delay).
 *
 * The game is the process that opens the pipe (the Lua mod runs inside it), so
 * the helper learns the game's process id from the pipe connection
 * (GetNamedPipeClientProcessId) and never lists the running processes. An
 * earlier build that walked the process list was removed by Windows Defender
 * as a machine-learning false positive (NOTES.md "Defender").
 */
#include "access.h"
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

wchar_t g_mod_dir[MAX_PATH];
volatile DWORD g_game_pid;              /* set when the mod (inside the game) connects */
static HANDLE g_connected;              /* signalled on the first connection */
static FILE *g_log;
static CRITICAL_SECTION g_loglock;

void log_line(const char *fmt, ...) {
    if (!g_log) return;
    SYSTEMTIME st; GetLocalTime(&st);
    EnterCriticalSection(&g_loglock);
    fprintf(g_log, "%02d:%02d:%02d.%03d ", st.wHour, st.wMinute, st.wSecond, st.wMilliseconds);
    va_list ap; va_start(ap, fmt); vfprintf(g_log, fmt, ap); va_end(ap);
    fputc('\n', g_log); fflush(g_log);
    LeaveCriticalSection(&g_loglock);
}

char *to_utf8(const wchar_t *w) {
    int n = WideCharToMultiByte(CP_UTF8, 0, w, -1, NULL, 0, NULL, NULL);
    char *s = malloc(n > 0 ? n : 1);
    if (!s) return NULL;
    if (n > 0) WideCharToMultiByte(CP_UTF8, 0, w, -1, s, n, NULL, NULL); else s[0] = 0;
    return s;
}

wchar_t *from_utf8(const char *s) {
    int n = MultiByteToWideChar(CP_UTF8, 0, s, -1, NULL, 0);
    wchar_t *w = malloc(sizeof(wchar_t) * (n > 0 ? n : 1));
    if (!w) return NULL;
    if (n > 0) MultiByteToWideChar(CP_UTF8, 0, s, -1, w, n); else w[0] = 0;
    return w;
}

/* UI sounds: short, quiet, out of the way of speech */
static void ui_sound(const char *name) {
    if (!strcmp(name, "edge")) tone(220, 200, 0.06f, 0.10f, 0, W_SOFT);
    else if (!strcmp(name, "open")) { tone(440, 440, 0.05f, 0.07f, 0, W_SOFT); tone_at(0.06f, 660, 660, 0.06f, 0.07f, 0, W_SOFT); }
    else if (!strcmp(name, "round")) { tone(330, 330, 0.08f, 0.10f, 0, W_SOFT); tone_at(0.09f, 495, 495, 0.12f, 0.10f, 0, W_SOFT); }
    /* combo challenge: a step landed (rising with the step number), the combo
       dropped, the challenge cleared */
    else if (!strncmp(name, "step", 4)) {
        int k = atoi(name + 4); if (k < 1) k = 1; if (k > 12) k = 12;
        float f = 440 * powf(2, (k - 1) * 2 / 12.0f);
        tone(f, f, 0.05f, 0.12f, 0, W_TRI);
    }
    else if (!strcmp(name, "drop")) tone(260, 180, 0.15f, 0.10f, 0, W_SOFT);
    /* online: an opponent was found (standby practice ended): three rising notes */
    else if (!strcmp(name, "found")) {
        tone(392, 392, 0.09f, 0.14f, 0, W_SOFT); tone_at(0.10f, 523, 523, 0.09f, 0.14f, 0, W_SOFT);
        tone_at(0.20f, 784, 784, 0.18f, 0.14f, 0, W_SOFT);
    }
    else if (!strcmp(name, "clear")) {
        tone(523, 523, 0.10f, 0.14f, 0, W_SOFT); tone_at(0.10f, 659, 659, 0.10f, 0.14f, 0, W_SOFT);
        tone_at(0.20f, 784, 784, 0.10f, 0.14f, 0, W_SOFT); tone_at(0.30f, 1047, 1047, 0.25f, 0.14f, 0, W_SOFT);
    }
    /* opponent's throw is starting: which button breaks it. Reed, louder than
       the soft beacon ping. 1 (also the cue for plain throws, which 1 or 2
       break) = one low note; 2 = two quick high notes; 1+2 = a fast high
       trill of four, so it is not taken for the low note */
    else if (!strcmp(name, "throw1")) tone(392, 392, 0.14f, 0.20f, 0, W_REED);
    else if (!strcmp(name, "throw2")) { tone(784, 784, 0.06f, 0.18f, 0, W_REED); tone_at(0.09f, 784, 784, 0.06f, 0.18f, 0, W_REED); }
    else if (!strcmp(name, "atk_demo")) attack_demo();
    else if (!strcmp(name, "stat")) audio_stat();      /* testing: what is sounding */
    else if (!strcmp(name, "throw12"))
        for (int i = 0; i < 4; i++) tone_at(i * 0.055f, 1047, 1047, 0.035f, 0.17f, 0, W_REED);
}

static void handle(char *line) {
    size_t n = strlen(line);
    while (n && (line[n - 1] == '\r' || line[n - 1] == '\n')) line[--n] = 0;
    if (!n) return;
    char *arg = strchr(line, '\t');
    if (arg) *arg++ = 0; else arg = line + n;
    if (!strcmp(line, "S1") || !strcmp(line, "S0")) {
        /* the mod sends \n inside text as the two characters \ n */
        for (char *p = arg; *p; p++) if (p[0] == '\\' && p[1] == 'n') { p[0] = ' '; p[1] = ' '; }
        speak_utf8(arg, line[1] == '1');
    } else if (!strcmp(line, "X")) speech_stop();
    else if (!strcmp(line, "F")) {
        float v[16]; int k = 0;
        char *p = arg;
        while (*p && k < 16) { char *e; v[k] = strtof(p, &e); if (e == p) break; k++; p = e; while (*p == '\t' || *p == ' ') p++; }
        beacon_frame(v, k);
    } else if (!strcmp(line, "F0")) beacon_off();
    else if (!strcmp(line, "W")) {
        /* wall boxes: count, then cx cy hx hy cos sin kind per wall */
        static float v[1 + 64 * 7]; int k = 0;
        char *p = arg;
        while (*p && k < (int)(sizeof v / sizeof *v)) { char *e; v[k] = strtof(p, &e); if (e == p) break; k++; p = e; while (*p == '\t' || *p == ' ') p++; }
        walls_set(v, k);
    } else if (!strcmp(line, "W0")) walls_set(NULL, 0);
    else if (!strcmp(line, "WS")) walls_say();
    else if (!strcmp(line, "BL")) {
        float v[8]; int k = 0;
        char *p = arg;
        while (*p && k < 8) { char *e; v[k] = strtof(p, &e); if (e == p) break; k++; p = e; while (*p == '\t' || *p == ' ') p++; }
        ball_frame(v, k);
    } else if (!strcmp(line, "BL0")) ball_off();
    else if (!strcmp(line, "T")) ui_sound(arg);
    else if (!strcmp(line, "A")) {
        char *m = strchr(arg, '\t');
        attack_watch(atoi(arg), m ? atoi(m + 1) : 1);
    } else if (!strcmp(line, "A0")) attack_watch(-1, 0);
    else if (!strcmp(line, "C")) {
        char *v = strchr(arg, '\t');
        if (v) { *v++ = 0; beacon_config(arg, strtof(v, NULL)); walls_config(arg, strtof(v, NULL)); }
    } else if (!strcmp(line, "L")) log_line("mod: %s", arg);
    else log_line("unknown command %s", line);
}

static volatile DWORD g_last_cmd;       /* GetTickCount of the last line from the mod */

static DWORD WINAPI pipe_thread(LPVOID unused) {
    (void)unused;
    static char buf[65536];
    for (;;) {
        HANDLE h = CreateNamedPipeW(L"\\\\.\\pipe\\TekkenA11y", PIPE_ACCESS_INBOUND,
                                    PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT, 1, 0, 65536, 0, NULL);
        if (h == INVALID_HANDLE_VALUE) { log_line("CreateNamedPipe failed %lu", GetLastError()); Sleep(1000); continue; }
        if (!ConnectNamedPipe(h, NULL) && GetLastError() != ERROR_PIPE_CONNECTED) { CloseHandle(h); Sleep(200); continue; }
        ULONG client = 0;
        GetNamedPipeClientProcessId(h, &client);
        log_line("mod connected (game process %lu)", client);
        if (client && !g_game_pid) { g_game_pid = client; SetEvent(g_connected); }
        size_t have = 0;
        for (;;) {
            DWORD got = 0;
            if (!ReadFile(h, buf + have, (DWORD)(sizeof buf - 1 - have), &got, NULL) || !got) break;
            have += got; buf[have] = 0;
            g_last_cmd = GetTickCount();
            char *start = buf, *nl;
            while ((nl = memchr(start, '\n', have - (start - buf)))) { *nl = 0; handle(start); start = nl + 1; }
            have -= start - buf;
            memmove(buf, start, have);
            if (have >= sizeof buf - 1) have = 0;     /* runaway line: drop it */
        }
        log_line("mod disconnected");
        DisconnectNamedPipe(h); CloseHandle(h);
    }
    return 0;
}

/* the game's visible top-level window (it swaps windows while starting) */
static HWND s_found; static DWORD s_find_pid;
static BOOL CALLBACK find_win(HWND h, LPARAM unused) {
    (void)unused;
    DWORD pid = 0; GetWindowThreadProcessId(h, &pid);
    if (pid == s_find_pid && IsWindowVisible(h) && !GetWindow(h, GW_OWNER)) { s_found = h; return FALSE; }
    return TRUE;
}
static HWND game_window(DWORD pid) {
    s_found = NULL; s_find_pid = pid;
    EnumWindows(find_win, 0);
    return s_found;
}

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE prev, PWSTR cmd, int show) {
    (void)inst; (void)prev; (void)cmd; (void)show;
    CreateMutexW(NULL, TRUE, L"TekkenA11yHelper");
    if (GetLastError() == ERROR_ALREADY_EXISTS) return 0;

    GetModuleFileNameW(NULL, g_mod_dir, MAX_PATH);
    wchar_t *slash = wcsrchr(g_mod_dir, L'\\'); if (slash) slash[1] = 0;

    wchar_t logp[MAX_PATH];
    DWORD tn = GetEnvironmentVariableW(L"TEMP", logp, MAX_PATH);
    if (!tn || tn > MAX_PATH - 40) wcscpy(logp, L"C:\\Temp");
    wcscat(logp, L"\\TekkenA11y"); CreateDirectoryW(logp, NULL);
    wcscat(logp, L"\\helper.log");
    InitializeCriticalSection(&g_loglock);
    g_log = _wfopen(logp, L"w");
    log_line("Tekken 8 Access helper 1.0.3 started");

    g_connected = CreateEventW(NULL, TRUE, FALSE, NULL);
    speech_init();
    audio_init();
    attack_init();
    CloseHandle(CreateThread(NULL, 0, pipe_thread, NULL, 0, NULL));

    /* live as long as the game: the mod connects as it loads; give it 2 minutes */
    if (WaitForSingleObject(g_connected, 120000) != WAIT_OBJECT_0) {
        log_line("the mod never connected, exiting"); return 0;
    }
    HANDLE game = OpenProcess(SYNCHRONIZE | PROCESS_QUERY_LIMITED_INFORMATION, FALSE, g_game_pid);
    if (!game) { log_line("cannot watch the game process (%lu), exiting", GetLastError()); return 0; }
    wchar_t image[MAX_PATH]; DWORD il = MAX_PATH;
    if (QueryFullProcessImageNameW(game, 0, image, &il)) {
        char *u = to_utf8(image); log_line("game: %s", u ? u : "?"); free(u);
    }
    /* freeze watch (2026-11-13: the game froze in standby practice with no
       report): log when the game window stops and starts answering, and how
       long before that the mod last wrote to the pipe, to tell a game freeze
       from the mod stalling */
    DWORD next_hang_check = 0; int hung = 0;
    for (;;) {
        if (WaitForSingleObject(game, 20) == WAIT_OBJECT_0) break;
        beacon_tick();
        walls_tick();
        DWORD now = GetTickCount();
        if (now >= next_hang_check) {
            next_hang_check = now + 1000;
            HWND w = game_window(g_game_pid);
            int h = w && IsHungAppWindow(w);
            if (h != hung) {
                hung = h;
                if (h) log_line("game not responding; mod last wrote %lu ms ago", now - g_last_cmd);
                else log_line("game responding again");
            }
        }
    }
    log_line("game exited");
    return 0;
}
