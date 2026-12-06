#include "engine.h"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include <cstdio>
#include <cstring>
#include <optional>
#include <vector>

namespace t8 {
namespace {

struct Signature {
    const char* name;
    const char* pattern;
    int disp;  // offset of a RIP disp32 in the match (instruction ends 4 bytes later), -1 = match is the target
};

// Made by tools/make_sigs.py against the Steam build of 2026-11-25 (exe size 168555592).
constexpr Signature signatures[] = {
    {"GUObjectArray", "48 8D 0D ?? ?? ?? ?? E8 ?? ?? ?? ?? 48 8D 8D 68", 3},
    {"FNamePool", "48 8D 05 ?? ?? ?? ?? EB 13 48 8D 0D ?? ?? ?? ?? E8 ?? ?? ?? ?? C6 05 ?? ?? ?? ?? 01 0F 10 07 4C", 3},
    {"GMalloc", "48 8B 0D ?? ?? ?? ?? 48 8B 01 FF 50 78 45 33 C0", 3},
    {"ProcessEvent", "40 55 56 57 41 54 41 55 41 56 41 57 48 81 EC 10 01 00 00 48 8D 6C 24 30", -1},
    {"ProcessLocalScriptFunction", "48 89 5C 24 08 55 56 57 48 83 EC 70 48 8B 05 ?? ?? ?? ?? 48 33 C4 48 89 44 24 60 48 8B 4A 20 48", -1},
};

struct Pattern {
    std::vector<std::uint8_t> bytes;
    std::vector<bool> known;
};

Pattern parse(const char* text)
{
    Pattern result;
    for (const char* p = text; *p;) {
        if (*p == ' ') { ++p; continue; }
        if (p[0] == '?') {
            result.bytes.push_back(0);
            result.known.push_back(false);
            p += p[1] == '?' ? 2 : 1;
            continue;
        }
        const auto nibble = [](char c) {
            return c <= '9' ? c - '0' : (c | 0x20) - 'a' + 10;
        };
        result.bytes.push_back(static_cast<std::uint8_t>(nibble(p[0]) * 16 + nibble(p[1])));
        result.known.push_back(true);
        p += 2;
    }
    return result;
}

// Every match of pattern in [begin, end). Code pages of the game image are always readable.
std::vector<Address> find_all(Address begin, Address end, const Pattern& pattern, std::size_t limit)
{
    std::vector<Address> result;
    const auto size = pattern.bytes.size();
    if (!size || end - begin < size) return result;
    const auto first = pattern.bytes[0];
    const auto* data = reinterpret_cast<const std::uint8_t*>(begin);
    const auto length = end - begin - size;
    for (std::size_t i = 0; i <= length; ++i) {
        const void* hit = std::memchr(data + i, first, length - i + 1);
        if (!hit) break;
        i = static_cast<const std::uint8_t*>(hit) - data;
        bool match = true;
        for (std::size_t k = 1; k < size; ++k) {
            if (pattern.known[k] && data[i + k] != pattern.bytes[k]) { match = false; break; }
        }
        if (match) {
            result.push_back(begin + i);
            if (result.size() >= limit) break;
        }
    }
    return result;
}

std::optional<std::pair<Address, Address>> text_section(Address base)
{
    const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(base + dos->e_lfanew);
    const auto* section = IMAGE_FIRST_SECTION(nt);
    for (unsigned i = 0; i < nt->FileHeader.NumberOfSections; ++i, ++section) {
        if (std::memcmp(section->Name, ".text", 6) == 0)
            return std::make_pair(base + section->VirtualAddress,
                                  base + section->VirtualAddress + section->Misc.VirtualSize);
    }
    return std::nullopt;
}
}

EngineScan scan_engine(Address base)
{
    EngineScan scan;
    const auto text = text_section(base);
    if (!text) {
        scan.report = "no .text section";
        return scan;
    }
    scan.api.code_begin = text->first;
    scan.api.code_end = text->second;
    Address found[std::size(signatures)]{};
    bool all = true;
    char line[256];
    for (std::size_t i = 0; i < std::size(signatures); ++i) {
        const auto& signature = signatures[i];
        const auto hits = find_all(text->first, text->second, parse(signature.pattern), 2);
        if (hits.size() != 1) {
            std::snprintf(line, sizeof line, "%s: %zu matches\n", signature.name, hits.size());
            scan.report += line;
            all = false;
            continue;
        }
        Address target = hits[0];
        if (signature.disp >= 0) {
            std::int32_t disp{};
            std::memcpy(&disp, reinterpret_cast<const void*>(hits[0] + signature.disp), 4);
            target = hits[0] + signature.disp + 4 + disp;
        }
        found[i] = target;
        std::snprintf(line, sizeof line, "%s: rva 0x%llx\n", signature.name,
                      static_cast<unsigned long long>(target - base));
        scan.report += line;
    }
    scan.api.object_array = found[0];
    scan.api.name_pool = found[1];
    scan.api.gmalloc = found[2];
    scan.api.process_event = reinterpret_cast<decltype(scan.api.process_event)>(found[3]);
    scan.process_local_script_function = found[4];
    scan.ok = all;
    return scan;
}

bool validate_engine(Unreal& engine, const EngineScan& scan, std::string& report)
{
    if (!engine.readable()) {
        report = "object array not readable yet";
        return false;
    }
    if (engine.name({0, 0}) != "None") {
        report = "name table check failed (index 0 is not None)";
        return false;
    }
    // Any UClass object: its vtable inherits UObject::ProcessEvent at slot 77 (0x268).
    const auto object_class = engine.find_class("Object");
    const auto vtable = object_class ? read<Address>(object_class.address).value_or(0) : 0;
    const auto slot = vtable ? read<Address>(vtable + 77 * 8).value_or(0) : 0;
    if (slot != reinterpret_cast<Address>(scan.api.process_event)) {
        report = "ProcessEvent is not at vtable slot 77";
        return false;
    }
    report = "engine checks passed";
    return true;
}

}
