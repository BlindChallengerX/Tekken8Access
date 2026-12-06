// Checks the text port against the cases the Lua mod's lib/notation.lua and lib/ui.lua document.
#include "text.h"

#include <cstdio>
#include <string>

int main()
{
    int failed = 0;
    const auto check = [&](const std::string& got, const std::string& want, const char* what) {
        const bool ok = got == want;
        failed += !ok;
        std::printf("%s %-28s got \"%s\"%s\n", ok ? "ok  " : "FAIL", what, got.c_str(),
                    ok ? "" : (" want \"" + want + "\"").c_str());
    };
    using t8::text::clean;
    using t8::text::notation;
    check(notation("<img id=\"cmd_07\"/><img id=\"cmd_22\"/>"), "f+1+2", "f+1+2");
    check(notation("<img id=\"cmd_06\"/><img id=\"cmd_21\"/> <img id=\"cmd_21\"/>"), "b+2, 2", "b+2, 2");
    check(notation("<img id=\"cmd_04\"/><img id=\"cmd_20\"/><img id=\"cmd_38\"/><img id=\"cmd_23\"/>"),
          "d+1, then 3", "d+1, then 3");
    check(notation("<img id=\"cmd_15\"/><img id=\"cmd_27\"/>"), "hold f+4", "hold f+4");
    check(notation("<img id=\"cmd_07d\"/><img id=\"cmd_35\"/><img id=\"cmd_04\"/><img id=\"cmd_05\"/><img id=\"cmd_21\"/>"),
          "f, n, d, d/f+2", "electric (star = n)");
    check(clean("Press <img id=\"kbd_036_en_US\"/> to confirm ."), "Press A button to confirm.", "keyboard key as pad name");
    check(clean("<img id=\"btn_LB_xsx\"/> Change tab"), "LB Change tab", "pad picture");
    check(clean("{gui_bank0_LP}{gui_bank0_heat}"), "1 Heat button", "raw braces");
    check(clean("<span style=\"x\">Story</span>:  The Dark Awakens "), "Story: The Dark Awakens", "markup and spaces");
    check(clean("err(TEXT_X)"), "", "err() is nothing");
    check(clean("Hold hold <img id=\"cmd_07\"/>"), "Hold f", "hold hold");
    check(t8::text::title_case("DEVIL JIN"), "Devil Jin", "title case");
    check(t8::text::title_case("JACK-8"), "Jack-8", "title case hyphen");
    std::printf(failed ? "%d FAILED\n" : "all text checks pass\n", failed);
    return failed ? 1 : 0;
}
