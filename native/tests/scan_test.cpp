// Maps Polaris-Win64-Shipping.exe as an image (no code runs) and checks that every engine
// signature resolves to the address tools/find_engine*.py found.
#include "engine.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <cstdio>

int wmain(int argc, wchar_t** argv)
{
    if (argc < 2) {
        std::printf("usage: scan_test <path to Polaris-Win64-Shipping.exe>\n");
        return 2;
    }
    const wchar_t* exe = argv[1];
    const auto module = LoadLibraryExW(exe, nullptr, LOAD_LIBRARY_AS_IMAGE_RESOURCE);
    if (!module) { std::printf("could not map the exe (%lu)\n", GetLastError()); return 2; }
    const auto base = reinterpret_cast<t8::Address>(module) & ~t8::Address(3);  // resource handles are tagged
    const auto scan = t8::scan_engine(base);
    std::printf("%s", scan.report.c_str());
    const struct { const char* name; t8::Address got, want; } checks[] = {
        {"GUObjectArray", scan.api.object_array - base, 0x9A62420},
        {"FNamePool", scan.api.name_pool - base, 0x99BC380},
        {"GMalloc", scan.api.gmalloc - base, 0x9982840},
        {"ProcessEvent", reinterpret_cast<t8::Address>(scan.api.process_event) - base, 0x31A6970},
        {"ProcessLocalScriptFunction", scan.process_local_script_function - base, 0x31A6E60},
    };
    int failed = !scan.ok;
    for (const auto& check : checks) {
        const bool ok = check.got == check.want;
        failed += !ok;
        std::printf("%-28s %s (got 0x%llx want 0x%llx)\n", check.name, ok ? "ok" : "WRONG",
                    (unsigned long long)check.got, (unsigned long long)check.want);
    }
    std::printf(failed ? "FAILED\n" : "all anchors match\n");
    return failed ? 1 : 0;
}
