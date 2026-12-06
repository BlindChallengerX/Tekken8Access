#include "text.h"

#include <array>
#include <cctype>
#include <cstdio>
#include <fstream>
#include <map>
#include <vector>

namespace t8::text {
namespace {

// ---------------------------------------------------------------- pad names (lib/pad.lua)
std::string style = "xbox";
std::filesystem::path style_file;

struct Names {
    std::map<std::string, std::string, std::less<>> map;
};

const std::map<std::string, std::string, std::less<>>& names_for(std::string_view which)
{
    static const std::map<std::string, std::string, std::less<>> xbox = {
        {"west", "X button"}, {"north", "Y button"}, {"south", "A button"}, {"east", "B button"},
        {"l1", "LB"}, {"r1", "RB"}, {"l2", "LT"}, {"r2", "RT"}, {"l3", "Left stick click"},
        {"r3", "Right stick click"}, {"start", "Menu button"}, {"select", "View button"},
        {"up", "Up"}, {"down", "Down"}, {"left", "Left"}, {"right", "Right"}, {"ls", "Left stick"},
        {"rs", "Right stick"}, {"dpad", "D-pad"}, {"dup", "D-pad up"}, {"ddown", "D-pad down"},
        {"dleft", "D-pad left"}, {"dright", "D-pad right"}, {"none", "none"}};
    static const std::map<std::string, std::string, std::less<>> playstation = {
        {"west", "Square"}, {"north", "Triangle"}, {"south", "Cross"}, {"east", "Circle"},
        {"l1", "L1"}, {"r1", "R1"}, {"l2", "L2"}, {"r2", "R2"}, {"l3", "L3"}, {"r3", "R3"},
        {"start", "Options button"}, {"select", "Create button"},
        {"up", "Up"}, {"down", "Down"}, {"left", "Left"}, {"right", "Right"}, {"ls", "Left stick"},
        {"rs", "Right stick"}, {"dpad", "D-pad"}, {"dup", "D-pad up"}, {"ddown", "D-pad down"},
        {"dleft", "D-pad left"}, {"dright", "D-pad right"}, {"none", "none"}};
    return which == "playstation" ? playstation : xbox;
}

std::string logical_name(std::string_view logical)
{
    const auto& names = names_for(style);
    const auto found = names.find(logical);
    return found == names.end() ? std::string{} : found->second;
}

// keyboard scan code (+128 extended) -> logical button, Keyboard Settings 1 (read 2026-11-11)
const char* key_to_button(int scancode)
{
    switch (scancode) {
    case 17: case 200: return "up";
    case 30: case 203: return "left";
    case 31: case 208: return "down";
    case 32: case 205: return "right";
    case 22: return "west";
    case 23: return "north";
    case 36: case 75: return "south";
    case 37: return "east";
    case 24: return "l1";
    case 25: return "r1";
    case 38: return "l2";
    case 39: return "r2";
    case 46: return "l3";
    case 49: return "r3";
    case 48: return "start";
    case 47: return "select";
    default: return nullptr;
    }
}

const std::map<std::string, std::string, std::less<>>& pictures()
{
    static const std::map<std::string, std::string, std::less<>> map = {
        {"SQUARE", "west"}, {"TRIANGLE", "north"}, {"CROSS", "south"}, {"CIRCLE", "east"},
        {"X", "west"}, {"Y", "north"}, {"A", "south"}, {"B", "east"},
        {"L1", "l1"}, {"R1", "r1"}, {"L2", "l2"}, {"R2", "r2"}, {"L3", "l3"}, {"R3", "r3"},
        {"LB", "l1"}, {"RB", "r1"}, {"LT", "l2"}, {"RT", "r2"}, {"LS", "ls"}, {"RS", "rs"},
        {"L", "ls"}, {"R", "rs"}, {"LSB", "l3"}, {"RSB", "r3"},
        {"UP", "up"}, {"DOWN", "down"}, {"LEFT", "left"}, {"RIGHT", "right"},
        {"NOSELECT", "none"}, {"ARROW_ALL", "dpad"}, {"ARROW_UP", "dup"}, {"ARROW_DOWN", "ddown"},
        {"ARROW_LEFT", "dleft"}, {"ARROW_RIGHT", "dright"},
        {"OPTIONS", "start"}, {"MENU", "start"}, {"START", "start"}, {"VIEW", "select"},
        {"SHARE", "select"}, {"CREATE", "select"}};
    return map;
}

const char* picture_logical(std::string_view key)
{
    const auto& map = pictures();
    auto found = map.find(key);
    if (found == map.end() && starts_with(key, "RS_")) found = map.find(key.substr(3));
    return found == map.end() ? nullptr : found->second.c_str();
}

// ---------------------------------------------------------------- keys (lib/notation.lua KEYS)
std::string scan_key(int sc)
{
    static const std::map<int, std::string> keys = [] {
        std::map<int, std::string> k = {
            {1, "Escape"}, {14, "Backspace"}, {15, "Tab"}, {28, "Enter"}, {29, "Control"},
            {42, "Shift"}, {54, "Right Shift"}, {56, "Alt"}, {57, "Space"}, {58, "Caps Lock"},
            {71, "Numpad 7"}, {72, "Numpad 8"}, {73, "Numpad 9"}, {74, "Numpad minus"},
            {75, "Numpad 4"}, {76, "Numpad 5"}, {77, "Numpad 6"}, {78, "Numpad plus"},
            {79, "Numpad 1"}, {80, "Numpad 2"}, {81, "Numpad 3"}, {82, "Numpad 0"},
            {83, "Numpad period"}, {39, "Semicolon"}, {40, "Apostrophe"}, {41, "Grave"},
            {43, "Backslash"}, {51, "Comma"}, {52, "Period"}, {53, "Slash"}, {55, "Numpad star"},
            {87, "F11"}, {88, "F12"}, {156, "Numpad Enter"}, {157, "Right Control"},
            {181, "Numpad slash"}, {184, "Right Alt"}, {199, "Home"}, {200, "Up arrow"},
            {201, "Page Up"}, {203, "Left arrow"}, {205, "Right arrow"}, {207, "End"},
            {208, "Down arrow"}, {209, "Page Down"}, {210, "Insert"}, {211, "Delete"}};
        const char* digits[] = {"1", "2", "3", "4", "5", "6", "7", "8", "9", "0", "minus", "equals"};
        for (int i = 0; i < 12; ++i) k[i + 2] = digits[i];
        for (int i = 0; i < 10; ++i) k[16 + i] = std::string(1, "QWERTYUIOP"[i]);
        for (int i = 0; i < 9; ++i) k[30 + i] = std::string(1, "ASDFGHJKL"[i]);
        for (int i = 0; i < 7; ++i) k[44 + i] = std::string(1, "ZXCVBNM"[i]);
        for (int i = 1; i <= 10; ++i) k[58 + i] = "F" + std::to_string(i);
        return k;
    }();
    const auto found = keys.find(sc);
    return found == keys.end() ? "keyboard" : found->second;
}

// ---------------------------------------------------------------- icons (lib/notation.lua icon)
enum class Icon { Dir, Button, Key, Word };
struct IconText {
    Icon kind;
    std::string text;
};

bool parse_int(std::string_view digits, int& out)
{
    if (digits.empty() || digits.size() > 6) return false;
    int value = 0;
    for (const char ch : digits) {
        if (ch < '0' || ch > '9') return false;
        value = value * 10 + (ch - '0');
    }
    out = value;
    return true;
}

IconText icon(std::string_view id)
{
    if (starts_with(id, "cmd_")) {
        auto digits = id.substr(4);
        if (!digits.empty() && digits.back() == 'd') digits.remove_suffix(1);  // the dimmed picture
        int n{};
        if (parse_int(digits, n)) {
            static const char* dirs[] = {nullptr, nullptr, nullptr, "d/b", "d", "d/f", "b", "f", "u/b",
                "u", "u/f", "hold d/b", "hold d", "hold d/f", "hold b", "hold f", "hold u/b",
                "hold u", "hold u/f", "n"};
            if (n >= 3 && n <= 19) return {Icon::Dir, dirs[n]};
            if (n >= 20 && n <= 34) {
                const int mask = n - 19;
                std::string buttons;
                for (int b = 1; b <= 4; ++b) {
                    if (mask & (1 << (b - 1))) {
                        if (!buttons.empty()) buttons += '+';
                        buttons += char('0' + b);
                    }
                }
                return {Icon::Button, buttons};
            }
            if (n == 1) return {Icon::Word, "bracket"};
            if (n == 2) return {Icon::Word, "end bracket"};
            if (n == 35) return {Icon::Dir, "n"};
            if (n == 38) return {Icon::Word, "then"};
            return {Icon::Word, "icon " + std::to_string(n)};
        }
    }
    if (starts_with(id, "gui_bank0_")) {
        const auto g = id.substr(10);
        if (g == "LP") return {Icon::Button, "1"};
        if (g == "RP") return {Icon::Button, "2"};
        if (g == "LK") return {Icon::Button, "3"};
        if (g == "RK") return {Icon::Button, "4"};
        std::string word(g);
        for (auto& ch : word) if (ch == '_') ch = ' ';
        if (!word.empty() && std::islower(static_cast<unsigned char>(word[0])))
            word[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(word[0])));
        return {Icon::Word, word + " button"};
    }
    if (starts_with(id, "kbd_")) {
        std::size_t end = 4;
        while (end < id.size() && std::isdigit(static_cast<unsigned char>(id[end]))) ++end;
        int sc{};
        if (parse_int(id.substr(4, end - 4), sc)) {
            auto name = pad_key(sc);
            if (name.empty()) name = key_name(sc);
            return {Icon::Key, name};
        }
    }
    if (starts_with(id, "btn_")) {
        // btn_<Xbox name>_<family>: btn_LB_xsx, btn_A_ps5
        const auto rest = id.substr(4);
        const auto cut = rest.rfind('_');
        if (cut != rest.npos) {
            std::string key(rest.substr(0, cut)), family(rest.substr(cut + 1));
            for (auto& ch : key) ch = static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));
            for (auto& ch : family) ch = static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));
            auto name = pad_picture(family + "_" + key);
            if (!name.empty()) return {Icon::Key, name};
        }
    }
    std::string word(id);
    for (auto& ch : word) if (ch == '_') ch = ' ';
    return {Icon::Word, word};
}

std::string strip_tags(std::string_view s, const char* replacement)
{
    std::string out;
    bool in_tag = false;
    for (const char ch : s) {
        if (ch == '<') { in_tag = true; continue; }
        if (ch == '>' && in_tag) { in_tag = false; out += replacement; continue; }
        if (!in_tag) out += ch;
    }
    return out;
}

std::string collapse_spaces(std::string_view s)
{
    std::string out;
    for (char ch : s) {
        if (ch == '\t' || ch == '\r' || ch == '\n') ch = ' ';
        if (ch == ' ' && (out.empty() || out.back() == ' ')) continue;
        out += ch;
    }
    while (!out.empty() && out.back() == ' ') out.pop_back();
    return out;
}

void replace_all(std::string& s, std::string_view from, std::string_view to)
{
    if (from.empty()) return;
    for (std::size_t at = s.find(from); at != s.npos; at = s.find(from, at + to.size()))
        s.replace(at, from.size(), to);
}

bool has_non_space(std::string_view s)
{
    for (const char ch : s) if (!std::isspace(static_cast<unsigned char>(ch))) return true;
    return false;
}
}

std::string trim(std::string_view s)
{
    std::size_t a = 0, b = s.size();
    while (a < b && std::isspace(static_cast<unsigned char>(s[a]))) ++a;
    while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1]))) --b;
    return std::string(s.substr(a, b - a));
}

bool contains(std::string_view s, std::string_view part) { return s.find(part) != s.npos; }
bool starts_with(std::string_view s, std::string_view part) { return s.substr(0, part.size()) == part; }
bool ends_with(std::string_view s, std::string_view part)
{
    return s.size() >= part.size() && s.substr(s.size() - part.size()) == part;
}

std::string key_name(int scancode) { return scan_key(scancode) + " key"; }

std::string pad_key(int scancode)
{
    if (style == "keyboard") return {};
    const auto logical = key_to_button(scancode);
    return logical ? logical_name(logical) : std::string{};
}

std::string pad_picture(std::string_view suffix)
{
    if (suffix.empty()) return {};
    std::string_view family, key = suffix;
    const auto cut = suffix.find('_');
    if (cut != suffix.npos) {
        family = suffix.substr(0, cut);
        key = suffix.substr(cut + 1);
        if (!picture_logical(key)) { family = {}; key = suffix; }
    }
    const auto logical = picture_logical(key);
    if (!logical) return {};
    const auto& names = style == "keyboard"
        ? names_for(starts_with(family, "PS") ? "playstation" : "xbox") : names_for(style);
    const auto found = names.find(logical);
    if (found == names.end()) return {};
    if (starts_with(key, "RS_")) {
        std::string dir(key.substr(3));
        for (auto& ch : dir) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
        return "Right stick " + dir;
    }
    return found->second;
}

void load_pad_style(const std::filesystem::path& file)
{
    style_file = file;
    std::ifstream in(file);
    std::string word;
    if (in >> word && (word == "xbox" || word == "playstation" || word == "keyboard")) style = word;
}

std::string cycle_pad_style()
{
    style = style == "xbox" ? "playstation" : style == "playstation" ? "keyboard" : "xbox";
    if (!style_file.empty()) {
        std::ofstream out(style_file, std::ios::trunc);
        out << style << "\n";
    }
    return style == "xbox" ? "Xbox button names"
         : style == "playstation" ? "PlayStation button names" : "Keyboard key names";
}

std::string notation(std::string_view s)
{
    if (s.empty()) return {};
    enum Prev { None, Text, Space, Dir, Button, Key, Word } prev = None;
    std::vector<std::string> out;
    const auto emit_text = [&](std::string_view part) {
        const auto t = strip_tags(part, "");
        if (has_non_space(t)) {
            out.push_back(t);
            prev = Text;
        } else if (!t.empty() && (prev == Dir || prev == Button)) {
            prev = Space;
        }
    };
    std::size_t pos = 0;
    while (true) {
        const auto start = s.find("<img id=\"", pos);
        if (start == s.npos) { emit_text(s.substr(pos)); break; }
        const auto id_start = start + 9;
        const auto id_end = s.find('"', id_start);
        const auto close = id_end == s.npos ? s.npos : s.find("/>", id_end);
        if (close == s.npos) { emit_text(s.substr(pos)); break; }
        emit_text(s.substr(pos, start - pos));
        const auto ic = icon(s.substr(id_start, id_end - id_start));
        const bool after_input = prev == Dir || prev == Button || prev == Space;
        if (ic.kind == Icon::Button && prev == Dir) {
            out.back() += "+" + ic.text;
        } else if (ic.kind == Icon::Dir || ic.kind == Icon::Button) {
            if (after_input && !out.empty()) out.back() += ",";
            out.push_back(ic.text);
        } else if (ic.kind == Icon::Key && prev == Key && !out.empty() && out.back() == ic.text) {
            // the same button twice (two keyboard keys bound to one pad button)
        } else {
            if (after_input && ic.text == "then" && !out.empty()) out.back() += ",";
            out.push_back(ic.text);
        }
        prev = ic.kind == Icon::Dir ? Dir : ic.kind == Icon::Button ? Button
             : ic.kind == Icon::Key ? Key : Word;
        pos = close + 2;
    }
    std::string joined;
    for (const auto& part : out) {
        if (!joined.empty()) joined += ' ';
        joined += part;
    }
    joined = collapse_spaces(joined);
    replace_all(joined, " ,", ",");
    return trim(joined);
}

std::string clean(std::string_view raw)
{
    std::string s(raw);
    // raw game text writes icons as {cmd_25} / {gui_bank0_heat}: same as <img>
    if (contains(s, "{")) {
        std::string out;
        for (std::size_t i = 0; i < s.size(); ++i) {
            if (s[i] == '{' && i + 1 < s.size() && std::isalpha(static_cast<unsigned char>(s[i + 1]))) {
                std::size_t j = i + 1;
                while (j < s.size() && (std::isalnum(static_cast<unsigned char>(s[j])) || s[j] == '_')) ++j;
                if (j < s.size() && s[j] == '}') {
                    out += "<img id=\"" + s.substr(i + 1, j - i - 1) + "\"/>";
                    i = j;
                    continue;
                }
            }
            out += s[i];
        }
        s = std::move(out);
    }
    if (contains(s, "<img")) s = notation(s);
    s = collapse_spaces(strip_tags(s, " "));
    s = trim(s);
    replace_all(s, "( ", "(");
    replace_all(s, " )", ")");
    replace_all(s, "\xE2\x80\x8B", "");  // stray zero-width space in some names
    for (const char* mark : {" .", " :", " ,", " ;", " !", " ?"}) replace_all(s, mark, mark + 1);
    replace_all(s, "Hold hold ", "Hold ");
    replace_all(s, "hold hold ", "hold ");
    replace_all(s, "\"\"", "\"");
    if (s.empty() || starts_with(s, "err(")) return {};
    return s;
}

std::string title_case(std::string_view s)
{
    std::string out(s);
    bool start = true;
    for (auto& ch : out) {
        const auto c = static_cast<unsigned char>(ch);
        if (std::isalpha(c)) {
            ch = static_cast<char>(start ? std::toupper(c) : std::tolower(c));
            start = false;
        } else if (!std::isalnum(c) && ch != '\'') {
            start = true;
        }
    }
    return out;
}

bool all_upper(std::string_view s)
{
    bool letters = false;
    for (const char ch : s) {
        const auto c = static_cast<unsigned char>(ch);
        if (std::islower(c)) return false;
        if (std::isupper(c)) letters = true;
    }
    return letters;
}

}
