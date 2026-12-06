#include "speech.h"
#include "log.h"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <objbase.h>

#include "prism.h"

#include <condition_variable>
#include <deque>
#include <mutex>
#include <string>
#include <thread>

namespace t8::speech {
namespace {
// The few Prism entry points used (see third_party/prism/prism.h).
using ConfigInit = PrismConfig (PRISM_CALL*)();
using Init = PrismContext* (PRISM_CALL*)(PrismConfig*);
using AcquireBest = PrismBackend* (PRISM_CALL*)(PrismContext*);
using Initialize = PrismError (PRISM_CALL*)(PrismBackend*);
using Output = PrismError (PRISM_CALL*)(PrismBackend*, const char*, bool);
using Name = const char* (PRISM_CALL*)(PrismBackend*);

struct Item {
    std::string text;
    bool interrupt{};
};

std::mutex mutex;
std::condition_variable ready;
std::deque<Item> queue;

void worker(std::filesystem::path dll)
{
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    HMODULE module = LoadLibraryExW(dll.c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
    if (!module) {
        log::line("speech: prism.dll not found at " + dll.string());
        return;
    }
    const auto config_init = reinterpret_cast<ConfigInit>(GetProcAddress(module, "prism_config_init"));
    const auto init = reinterpret_cast<Init>(GetProcAddress(module, "prism_init"));
    const auto acquire = reinterpret_cast<AcquireBest>(GetProcAddress(module, "prism_registry_acquire_best"));
    const auto initialize = reinterpret_cast<Initialize>(GetProcAddress(module, "prism_backend_initialize"));
    const auto output = reinterpret_cast<Output>(GetProcAddress(module, "prism_backend_output"));
    const auto backend_name = reinterpret_cast<Name>(GetProcAddress(module, "prism_backend_name"));
    if (!config_init || !init || !acquire || !initialize || !output) {
        log::line("speech: prism.dll is missing functions");
        return;
    }
    PrismConfig config = config_init();
    PrismContext* context = init(&config);
    PrismBackend* backend = context ? acquire(context) : nullptr;
    if (!backend) {
        log::line("speech: Prism found no screen reader or voice");
        return;
    }
    initialize(backend);
    log::line(std::string("speech: Prism, speaking through ") + (backend_name ? backend_name(backend) : "?"));
    for (;;) {
        Item item;
        {
            std::unique_lock lock(mutex);
            ready.wait(lock, [] { return !queue.empty(); });
            item = std::move(queue.front());
            queue.pop_front();
        }
        output(backend, item.text.c_str(), item.interrupt);
    }
}
}

bool start(const std::filesystem::path& prism_dll)
{
    if (!std::filesystem::exists(prism_dll)) {
        log::line("speech: missing " + prism_dll.string());
        return false;
    }
    std::thread(worker, prism_dll).detach();
    return true;
}

void say(std::string_view text, bool interrupt)
{
    if (text.empty()) return;
    {
        std::lock_guard lock(mutex);
        if (interrupt) queue.clear();
        if (queue.size() >= 64) queue.pop_front();
        queue.push_back({std::string(text), interrupt});
    }
    ready.notify_one();
    log::line("say: " + std::string(text));
}

}
