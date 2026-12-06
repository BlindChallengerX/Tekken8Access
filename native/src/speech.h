// Screen reader output through Prism (prism.dll next to the mod DLL), on its own worker
// thread so the game thread only queues text.
#pragma once

#include <filesystem>
#include <string_view>

namespace t8::speech {

bool start(const std::filesystem::path& prism_dll);
void say(std::string_view utf8_text, bool interrupt);

}
