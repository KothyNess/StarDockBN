#!/usr/bin/env sh
set -eu
cd "$(dirname "$0")"
# Set LLVM_MINGW to the absolute path of an extracted llvm-mingw distribution.
bin="${LLVM_MINGW:-../llvm}/bin/x86_64-w64-mingw32"
"$bin-windres" -i app.rc -o app.res.o
"$bin-clang++" -std=c++17 -Os -Wall -Wextra -Wpedantic -static -fno-exceptions -fno-rtti -ffunction-sections -fdata-sections -municode -mwindows -Wl,--gc-sections,--dynamicbase,--nxcompat,--high-entropy-va -s switcher.cpp app.res.o -o ../StarDockBN.exe -lgdiplus -lgdi32 -lshell32 -ldwmapi -lole32 -loleaut32 -ltaskschd -lwinhttp -luuid -lcrypt32 -ladvapi32 -luser32
rm -f app.res.o
