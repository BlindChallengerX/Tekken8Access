// Plain text log in the mod folder (Logs\native.log), safe from any thread.
#pragma once

#include <filesystem>
#include <string_view>

namespace t8::log {

void open(const std::filesystem::path& directory);
void line(std::string_view text);

}
