#!/bin/sh
# Cross-compiles with MinGW-w64 (also works from an MSYS2 shell on Windows).
set -e
cd "$(dirname "$0")"
# the Windows 11 camera, carried inside the exe
x86_64-w64-mingw32-gcc -O2 -s -static -shared -Wall mfcam/mfcam.c mfcam/mfcam.def \
  -o mfcam/VoXCamMF.dll -lmfplat -lmfuuid -lole32 -luuid -ladvapi32
x86_64-w64-mingw32-windres resource.rc resource.o
# -w: rnnoise/ is third-party code, its warnings are not ours to fix
for f in rnnoise/*.c; do
  x86_64-w64-mingw32-gcc -O3 -w -Irnnoise -c "$f" -o "${f%.c}.o"
done
x86_64-w64-mingw32-gcc -O3 -s -static -municode -mwindows -Wall -Wextra \
  -finput-charset=UTF-8 main.c rnnoise/*.o resource.o -o VoXCam.exe \
  -lws2_32 -lole32 -liphlpapi -lgdiplus -lgdi32 -ldwmapi -lshell32 -ladvapi32 -lm
rm resource.o rnnoise/*.o
