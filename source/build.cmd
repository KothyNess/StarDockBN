@echo off
setlocal
cd /d "%~dp0"
rem Add the bin folder from llvm-mingw (UCRT) to PATH before building.
x86_64-w64-mingw32-windres -i app.rc -o app.res.o || exit /b 1
x86_64-w64-mingw32-clang++ -std=c++17 -Os -Wall -Wextra -Wpedantic -static -fno-exceptions -fno-rtti -ffunction-sections -fdata-sections -municode -mwindows -Wl,--gc-sections,--dynamicbase,--nxcompat,--high-entropy-va -s switcher.cpp app.res.o -o ..\StarDockBN.exe -lgdiplus -lgdi32 -lshell32 -ldwmapi -lole32 -loleaut32 -ltaskschd -lwinhttp -luuid -lcrypt32 -ladvapi32 -luser32 || exit /b 1
del app.res.o
