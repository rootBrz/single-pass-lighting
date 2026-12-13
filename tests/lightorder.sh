#!/bin/sh
# Builds tests/lightorder.cpp as a 32-bit Windows program and runs it under wine.
set -e
cd "$(dirname "$0")"
mkdir -p ../build
i686-w64-mingw32-g++ -O2 -std=c++17 -static -I../src lightorder.cpp -o ../build/lightorder_test.exe
WINEDEBUG=-all wine ../build/lightorder_test.exe
