#include "log.h"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include <cstdio>
#include <mutex>
#include <string>

namespace t8::log {
namespace {
std::mutex mutex;
std::FILE* file{};
ULONGLONG started{};
std::size_t written{};
constexpr std::size_t max_bytes = 8 * 1024 * 1024;
}

void open(const std::filesystem::path& directory)
{
    std::lock_guard lock(mutex);
    std::error_code error;
    std::filesystem::create_directories(directory, error);
    const auto path = directory / L"native.log";
    const auto previous = directory / L"native.previous.log";
    std::filesystem::rename(path, previous, error);
    file = _wfsopen(path.c_str(), L"wb", _SH_DENYWR);
    started = GetTickCount64();
}

void line(std::string_view text)
{
    std::lock_guard lock(mutex);
    if (!file || written > max_bytes) return;
    const auto ms = GetTickCount64() - started;
    written += std::fprintf(file, "[%7llu.%03llu] %.*s\r\n", ms / 1000, ms % 1000,
                            static_cast<int>(text.size()), text.data());
    std::fflush(file);
}

}
