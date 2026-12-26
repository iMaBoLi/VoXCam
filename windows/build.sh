#!/bin/sh
# Cross-compiles with MinGW-w64 (also works from an MSYS2 shell on Windows).
set -e
cd "$(dirname "$0")"
x86_64-w64-mingw32-windres resource.rc resource.o
x86_64-w64-mingw32-gcc -Os -s -static -municode -mwindows -Wall -Wextra \
  -finput-charset=UTF-8 main.c resource.o -o Voice.exe \
  -lws2_32 -lole32 -liphlpapi -lgdiplus -lgdi32 -ldwmapi -lshell32 -ladvapi32 -lm
rm resource.o
