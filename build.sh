#!/bin/sh
# Builds the TekkenA11y helper with the 64-bit w64devkit and assembles the mod in out/TekkenA11y.
set -e
cd "$(dirname "$0")"
export PATH="/c/Users/michm/tools/w64x64/w64devkit/bin:$PATH"
mkdir -p out/TekkenA11y/speaker out/TekkenA11y/Scripts out/obj
# version info + manifest: an unlabelled helper was removed by Defender as a !ml false positive
(cd helper && windres -O coff helper.rc -o ../out/obj/helper_res.o)
# subsystem/OS version 6.0 (MinGW's default 5.2 is an XP-era value no modern program carries)
gcc -O2 -Wall -Wextra -Wno-unused-parameter -Wno-misleading-indentation -mwindows -municode -s \
  -Wl,--major-subsystem-version,6,--minor-subsystem-version,0,--major-os-version,6,--minor-os-version,0 -o out/TekkenA11y/speaker/TekkenA11yHelper.exe \
  helper/main.c helper/speech.c helper/audio.c helper/beacon.c helper/attack.c helper/walls.c out/obj/helper_res.o\
  -Ithird_party/prism -Ihelper -static -lole32 -luuid -lsapi -lwinmm
cp -u third_party/prism/prism.dll out/TekkenA11y/speaker/
cp -r mod/Scripts/. out/TekkenA11y/Scripts/
cp mod/README.txt out/TekkenA11y/ 2>/dev/null || true
touch out/TekkenA11y/enabled.txt
echo built
