#!/bin/sh
# Builds tests/modules.cpp and three test plugins as 32-bit Windows programs and runs them under wine.
set -e
cd "$(dirname "$0")"
out=../build/modules_test/Data/NVSE/Plugins
mkdir -p "$out"
printf 'extern "C" __declspec(dllexport) int Plain() { return 1; }\n' >../build/plain.cpp
printf 'extern "C" __declspec(dllexport) const char* Marker() { return "ObjectTemplate"; }\n' >../build/marker.cpp
printf 'unsigned old; extern "C" __declspec(dllexport) void Detour(unsigned f) { old = f; }\n' >../build/detour.cpp
i686-w64-mingw32-g++ -O2 -shared -static ../build/detour.cpp -o "$out/detour.dll"
i686-w64-mingw32-g++ -O2 -shared -static ../build/plain.cpp -o "$out/plain.dll"
i686-w64-mingw32-g++ -O2 -shared -static ../build/marker.cpp -o "$out/marker.dll"
i686-w64-mingw32-g++ -O2 -std=c++17 -static -I../src -include windows.h modules.cpp ../src/support/modules.cpp \
  -o ../build/modules_test.exe
cd ../build && WINEDEBUG=-all wine modules_test.exe
