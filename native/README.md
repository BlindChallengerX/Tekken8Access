# Tekken 8 Access, native reader (proof of concept)

A C++ DLL loaded by Reloaded II that replaces UE4SS + Lua. It reads game objects on the game
thread with guarded reads, so a freed object is a failed read instead of a crash.

The engine layer (`src/unreal.*`) and the game-thread model are adapted from
[Sparking Instinct](https://github.com/buu420/sparking-instinct) by Buu420, used with his
permission (asked 2026-12-05). The repo has no licence file, so keep the credit in the sources and
README.

## State (2026-12-05, stage 1: menus)

Ported: menus.lua, options.lua, news.lua, and the text helpers (UI.clean, notation, pad names),
plus F7 (repeat move), F8 (repeat last), F9 (read screen), F11 (speech on/off) and Shift+F11
(button names). The fight module, watch.lua (Jukebox carousel, subtitles), story.lua, tutorial.lua
and tam.lua are not ported yet, and neither are the helper's sounds.

Verified in the game by the test bot (`tools/drive.py`, Lua mod off, NVDA through Prism):
- The "Connecting to the server" dialog at boot.
- Main menu tabs and rows, with help lines after a pause, and the shortcut bar.
- Side select; character select (names, info line, "selected", "Opponent:"); stage select.
- Practice menu, including a value column; move list (tabs, move count, notation, notes, F7).
- Combo challenge list (steps, difficulty); Throw Escape Training (both columns).
- The Return to Main Menu dialog and its Yes and No buttons.
- Options list and Sound Settings, with volume values.
- News: screen title, headlines with "new" and "2 of 7", the article body with its buttons.
- F8; F9 reads only widgets in the viewport.
- Key to speech: 78–90 ms, the same as the Lua mod.

Not tried yet: Tekken Ball select, story chapter select, character episodes, the result screen,
Punishment Training, keyboard settings and controller setup, notices, and Arcade Quest text events.

Known gaps:
- Returning to a main menu tab often speaks only the tab name or the help line. The Lua mod does
  the same, because the game doesn't fire the row's hover event again.
- `Widgets::loc` doesn't release the FText it gets back, a small leak per call.

## Lessons from the port

- Unreal compares FNames without regard to case, and the Lua mod's member names rely on that (UE4SS
  looks members up by FName). Property and function lookups here are case-insensitive. Throw
  Escape Training's move column read only placeholders until this was fixed.
- No preloading or hook registration is needed. The dispatcher sees every Blueprint function the
  first time it runs, and `Menus::choose` decides by defining class and function name, the same
  rule the Lua mod's scan_classes applied.
- Hook arguments are read from `FFrame::Locals` (+0x28) after the original function returns. The
  frame is still alive then.

## How it works

- `engine.cpp` finds five anchors by byte signature in `.text`: GUObjectArray, FNamePool, GMalloc,
  `UObject::ProcessEvent` and `ProcessLocalScriptFunction`. Once the engine is up it checks that name
  0 is "None" and that ProcessEvent is UObject vtable slot 77.
- `entry.cpp` hooks `ProcessLocalScriptFunction` with MinHook. Every Blueprint function the game
  runs passes through it on the game thread. Each UFunction's reader is decided once
  (`Menus::choose`) and cached by address, checked against the object index. `FFrame::Node` is at
  +0x10. A 35 ms tick runs the delayed help line, deferred reads and the keys.
- `widgets.cpp` reads UMG by reflection: WidgetTree.RootWidget, PanelWidget.Slots[].Content,
  Visibility, the text widgets' Text, ListView.ListItems, IsInViewport and IsAnimationPlaying.
- `menus.cpp` and `menus_options_news.cpp` hold the screen readers. `text.cpp` holds the text
  cleanup, notation and pad names. `reader.cpp` holds the speech timing rules from out.lua.
- Text comes from `KismetTextLibrary.Conv_TextToString` through ProcessEvent. The returned FString
  is freed with `GMalloc->Free` (vtable +0x40).
- Classes are found by walking GUObjectArray incrementally (`find_class`), not with
  StaticFindObject.
- Speech goes to Prism on a worker thread. The log is `Logs\native.log` in the mod folder.

UE 5.2 layout used (same as Sparking Instinct's 5.1): FUObjectItem 0x18, UObject name +0x18, outer
+0x20, UStruct super +0x40 / children +0x48 / child properties +0x50 / size +0x58, FField next +0x20
/ name +0x28, FProperty offset +0x4C, UFunction flags +0xB0 / Func +0xD8.

## Build, deploy, test

```
cmake -S native -B native/build -A x64
cmake --build native/build --config Release
native/build/Release/scan_test.exe "<game>\Polaris\Binaries\Win64\Polaris-Win64-Shipping.exe"
native/build/Release/text_test.exe
python native/tools/deploy.py ue4ss-off     # game closed; copies into C:\Reloaded-II, Lua mod off
C:\Reloaded-II\Reloaded-II.exe --launch "<game>\Polaris\Binaries\Win64\Polaris-Win64-Shipping.exe"
python native/tools/drive.py boot           # Enter through the intro (Esc on News)
python native/tools/drive.py keys down down b wait2   # keys, with what was spoken and how fast
python native/tools/deploy.py ue4ss-on      # Lua mod back
```

- `scan_test` maps the exe without running it and checks that every signature resolves to the
  known address. Run it after a game patch. If it fails, make new signatures with
  `tools/make_sigs.py`, after `tools/find_engine*.py` finds the moved addresses again (UE4SS.log
  prints GUObjectArray, GMalloc and FName::ToString).
- The shared Reloaded II install (`C:\Reloaded-II`, 1.30.2) is also used by Persona 4 Golden
  Access. deploy.py only adds `Mods\tekken8.access.native` and `Apps\polaris-win64-shipping.exe`.
- Reloaded's Steam hook writes `steam_appid.txt` (1778820) next to the exe. Delete it after a test.
- A launch through Reloaded skips Steam's Play button. The Lua mod runs from a normal Steam launch.

## Porting plan

Port in stages and keep releasing the Lua mod until the native one covers it.
1. Menus and dialogs: done (above).
2. Fights: fight.lua, plus the helper's C cues (attack heights, walls, beacon, Tekken Ball) moved
   in-process, and the combo challenge step tones. Measure the hook's cost in a fight first.
3. watch.lua (Jukebox, subtitles), story.lua, tutorial.lua and tam.lua (Arcade Quest).
4. A release loader: bundled Reloaded II like KakarotAccess, or the shared install.
