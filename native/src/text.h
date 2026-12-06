// Speakable text: rich text cleanup, Tekken command icons to notation, button names.
// Ported from the Lua mod's lib/ui.lua (UI.clean), lib/notation.lua and lib/pad.lua.
#pragma once

#include <filesystem>
#include <string>
#include <string_view>

namespace t8::text {

// "<img id=..."/>" icons to notation or button names, other markup dropped, spaces tidied.
// Empty result for nothing speakable (as UI.clean returning nil).
std::string clean(std::string_view raw);

// "<img id="cmd_07"/><img id="cmd_22"/>" -> "f+1+2"
std::string notation(std::string_view rich);

// Button name style: "xbox" (default), "playstation", "keyboard". Kept in pad.txt.
void load_pad_style(const std::filesystem::path& file);
std::string cycle_pad_style();  // returns what to say
std::string pad_picture(std::string_view suffix);  // "PS5_SQUARE" -> "X button"; "" if unknown
std::string pad_key(int scancode);                 // keyboard key picture -> pad name; "" for the key itself
std::string key_name(int scancode);                // "J key"

std::string title_case(std::string_view s);        // "DEVIL JIN" -> "Devil Jin"
bool all_upper(std::string_view s);
std::string trim(std::string_view s);
bool contains(std::string_view s, std::string_view part);
bool starts_with(std::string_view s, std::string_view part);
bool ends_with(std::string_view s, std::string_view part);

}
