#!/bin/sh
# Builds tests/vertex_layout.cpp as a 32-bit Windows program and runs it under wine.
set -e
cd "$(dirname "$0")"
mkdir -p ../build
i686-w64-mingw32-g++ -O2 -std=c++17 -static -I../src vertex_layout.cpp -o ../build/vertex_layout_test.exe
WINEDEBUG=-all wine ../build/vertex_layout_test.exe
