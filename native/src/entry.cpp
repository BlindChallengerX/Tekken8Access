// Tekken 8 Access native reader.
// Loaded by Reloaded II (ReloadedStart). Finds the engine by signature and hooks
// ProcessLocalScriptFunction: every Blueprint function the game runs passes through it, on the
// game thread, and the menu readers (menus.cpp) pick the events the Lua mod hooked.
//
// The game-thread model and guarded reads follow Sparking Instinct by Buu420
// (github.com/buu420/sparking-instinct), used with permission.
#include "engine.h"
#include "log.h"
#include "menus.h"
#include "reader.h"
#include "speech.h"
#include "text.h"
#include "unreal.h"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <tlhelp32.h>
#include <MinHook.h>

#include <atomic>
#include <chrono>
#include <filesystem>
#include <map>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace {
using t8::Address;
using t8::ObjectRef;
using Clock = std::chrono::steady_clock;
using ScriptFunction = void (*)(Address context, Address stack, void* result);

constexpr std::uint32_t frame_node_offset = 0x10;    // FFrame::Node (FOutputDevice base is 0x10)
constexpr std::uint32_t frame_locals_offset = 0x28;  // FFrame::Locals: the parameters

struct State {
    explicit State(t8::EngineApi api) : engine(api), reader(engine), menus(reader) {}
    t8::Unreal engine;
    t8::Reader reader;
    t8::Menus menus;
    bool validated{};
    bool disabled{};
    unsigned calls_logged{};
};

std::unique_ptr<t8::EngineScan> scan_result;
std::atomic<bool> started{};
std::atomic<State*> reader{};
std::atomic<DWORD> game_thread{};
ScriptFunction original_script_function{};
thread_local bool inside{};

std::filesystem::path module_path(HMODULE module)
{
    std::wstring buffer(32768, L'\0');
    const auto length = GetModuleFileNameW(module, buffer.data(), static_cast<DWORD>(buffer.size()));
    if (!length || length >= buffer.size()) return {};
    buffer.resize(length);
    return buffer;
}

// The game thread is the process's main thread: the one created first.
DWORD main_thread_id()
{
    const auto snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
    if (snapshot == INVALID_HANDLE_VALUE) return 0;
    THREADENTRY32 entry{sizeof entry};
    DWORD best{};
    ULONGLONG best_time = ~0ull;
    for (BOOL more = Thread32First(snapshot, &entry); more; more = Thread32Next(snapshot, &entry)) {
        if (entry.th32OwnerProcessID != GetCurrentProcessId()) continue;
        const auto thread = OpenThread(THREAD_QUERY_LIMITED_INFORMATION, FALSE, entry.th32ThreadID);
        if (!thread) continue;
        FILETIME created{}, exited{}, kernel{}, user{};
        if (GetThreadTimes(thread, &created, &exited, &kernel, &user)) {
            const auto time = (ULONGLONG(created.dwHighDateTime) << 32) | created.dwLowDateTime;
            if (time < best_time) {
                best_time = time;
                best = entry.th32ThreadID;
            }
        }
        CloseHandle(thread);
    }
    CloseHandle(snapshot);
    return best;
}

// ---------------------------------------------------------------- dispatch
// Each Blueprint function is looked at once: its class and name decide its reader (Menus::choose),
// and the answer is cached by UFunction address. A cached entry is checked against the
// function's object index, so a freed and reused address is looked at again.
struct Entry {
    std::int32_t index{-1};
    t8::Handler handler;
    std::vector<t8::Field> params;
};

std::unordered_map<Address, Entry> cache;
double next_tick{};
double next_cache_trim{};
std::map<int, bool> key_down;

bool foreground_game()
{
    DWORD process{};
    GetWindowThreadProcessId(GetForegroundWindow(), &process);
    return process == GetCurrentProcessId();
}

// pressed edge of a key (with Shift held or not)
bool pressed(int vk, bool shift)
{
    const bool down = (GetAsyncKeyState(vk) & 0x8000) != 0;
    const bool shift_down = (GetAsyncKeyState(VK_SHIFT) & 0x8000) != 0;
    const int key = vk * 2 + (shift ? 1 : 0);
    const bool was = key_down[key];
    const bool now_down = down && shift_down == shift;
    key_down[key] = now_down;
    return now_down && !was;
}

void keys(State& current)
{
    if (!foreground_game()) return;
    if (pressed(VK_F7, false)) current.menus.repeat_move();
    if (pressed(VK_F8, false)) current.reader.out.repeat_last();
    if (pressed(VK_F9, false)) current.menus.read_screen();
    if (pressed(VK_F11, false)) current.reader.out.toggle();
    if (pressed(VK_F11, true)) t8::speech::say(t8::text::cycle_pad_style(), true);
}

void tick(State& current)
{
    const auto t = t8::now();
    if (t < next_tick) return;
    next_tick = t + 0.035;
    keys(current);
    current.reader.out.tick();
    current.reader.run_deferred();
    if (t >= next_cache_trim) {
        next_cache_trim = t + 60;
        std::erase_if(cache, [](const auto& item) { return !item.second.handler; });
    }
}

Entry& resolve(State& current, Address function)
{
    auto& engine = current.engine;
    Entry entry;
    const auto ref = engine.capture(function);
    if (ref) {
        entry.index = ref.index;
        const auto owner = engine.outer(ref);
        const auto cls = engine.name_of(owner);
        const auto fn = engine.name_of(ref);
        const bool widget = engine.class_name(owner) == "WidgetBlueprintGeneratedClass";
        entry.handler = current.menus.choose(cls, fn, widget);
        if (entry.handler) {
            for (const auto& field : engine.fields(ref))
                if ((field.flags & 0x80) && !(field.flags & 0x400)) entry.params.push_back(field);  // CPF_Parm, not return
            t8::log::line("reading " + cls + ":" + fn);
        }
    }
    return cache.insert_or_assign(function, std::move(entry)).first->second;
}

void on_script_call(State& current, Address context, Address function, Address locals)
{
    if (!current.validated) {
        const auto t = t8::now();
        if (t < next_tick) return;
        next_tick = t + 1;
        std::string report;
        if (!t8::validate_engine(current.engine, *scan_result, report)) {
            if (current.calls_logged++ < 5) t8::log::line("waiting for engine: " + report);
            return;
        }
        current.validated = true;
        t8::log::line(report);
        t8::speech::say("Tekken 8 native reader ready", false);
        return;
    }
    tick(current);
    auto found = cache.find(function);
    Entry* entry = found != cache.end() ? &found->second : nullptr;
    if (entry && entry->handler) {
        std::int32_t index{-1};
        t8::guarded_copy(&index, function + 0xC, sizeof index);
        if (index != entry->index) entry = nullptr;
    }
    if (!entry) entry = &resolve(current, function);
    if (entry->handler) {
        t8::Call call{current.engine, current.reader.w, current.engine.capture(context),
                      current.engine.capture(function), locals, entry->params};
        entry->handler(call);
    }
    if (current.engine.faulted()) {
        current.disabled = true;
        t8::log::line("a guarded engine call faulted; reader paused for this session");
    }
}

void script_function(Address context, Address stack, void* result)
{
    Address function{}, locals{};
    t8::guarded_copy(&function, stack + frame_node_offset, sizeof function);
    t8::guarded_copy(&locals, stack + frame_locals_offset, sizeof locals);
    original_script_function(context, stack, result);
    auto* current = reader.load(std::memory_order_acquire);
    if (!current || current->disabled || inside || GetCurrentThreadId() != game_thread.load()) return;
    inside = true;
    try {
        on_script_call(*current, context, function, locals);
    } catch (...) {
        current->disabled = true;
        t8::log::line("reader exception; reader paused for this session");
    }
    inside = false;
}

void scan_into(Address base, t8::EngineScan* out)
{
    *out = t8::scan_engine(base);
}

// The scan reads the whole code section; a fault there means an unexpected image, not a crash.
bool scan_guarded(Address base, t8::EngineScan* out)
{
    __try {
        scan_into(base, out);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

DWORD WINAPI initialize(void* module)
{
    const auto own_file = module_path(static_cast<HMODULE>(module));
    const auto mod_dir = own_file.parent_path();
    t8::log::open(mod_dir / L"Logs");
    t8::log::line("Tekken 8 Access native reader " TEKKEN_NATIVE_VERSION " starting");
    const auto base = reinterpret_cast<Address>(GetModuleHandleW(nullptr));
    const auto exe = module_path(nullptr);
    if (_wcsicmp(exe.filename().c_str(), L"Polaris-Win64-Shipping.exe") != 0) {
        t8::log::line("not the Tekken 8 game executable; not starting");
        return 0;
    }
    scan_result = std::make_unique<t8::EngineScan>();
    if (!scan_guarded(base, scan_result.get())) {
        t8::log::line("signature scan faulted");
        return 0;
    }
    t8::log::line(scan_result->report);
    if (!scan_result->ok) {
        t8::log::line("engine not found (game update?); reader not started");
        return 0;
    }
    if (GetModuleHandleW(L"UE4SS.dll"))
        t8::log::line("note: UE4SS is also loaded (Lua mod running alongside)");
    t8::speech::start(mod_dir / L"prism.dll");
    game_thread.store(main_thread_id());
    t8::log::line("game thread " + std::to_string(game_thread.load()));
    t8::text::load_pad_style(mod_dir / L"pad.txt");
    reader.store(new State(scan_result->api), std::memory_order_release);

    if (MH_Initialize() != MH_OK) {
        t8::log::line("MinHook init failed");
        return 0;
    }
    auto* target = reinterpret_cast<void*>(scan_result->process_local_script_function);
    void* trampoline{};
    if (MH_CreateHook(target, reinterpret_cast<void*>(&script_function), &trampoline) != MH_OK) {
        t8::log::line("could not hook ProcessLocalScriptFunction");
        return 0;
    }
    original_script_function = reinterpret_cast<ScriptFunction>(trampoline);
    if (MH_EnableHook(target) != MH_OK) {
        t8::log::line("could not enable the hook");
        return 0;
    }
    t8::log::line("hook active");
    return 0;
}
}

extern "C" __declspec(dllexport) void ReloadedStart()
{
    if (started.exchange(true)) return;
    HMODULE module{};
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_PIN,
                            reinterpret_cast<LPCWSTR>(&ReloadedStart), &module)) return;
    if (const auto worker = CreateThread(nullptr, 0, initialize, module, 0, nullptr)) CloseHandle(worker);
}

extern "C" __declspec(dllexport) bool ReloadedCanUnload() { return false; }
extern "C" __declspec(dllexport) bool ReloadedCanSuspend() { return false; }
