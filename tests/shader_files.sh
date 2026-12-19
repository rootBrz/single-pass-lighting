#!/bin/sh
# Builds tests/shader_files.cpp and runs it under wine on a plugin shader set marked by tools/shaders/mark.py:
# complete, with one file replaced by an unmarked one (another mod's), and with one missing.
set -e
cd "$(dirname "$0")"
work=../build/shader_files_test
loose=$work/Data/Shaders/Loose
rm -rf "$work"
mkdir -p "$loose"
for name in SM3000.pso SM3001.pso SM3003.pso SM3011.pso SM3002.pso SM3004.pso SM3006.pso SM3008.pso SM3009.pso \
            SM3010.pso SM3037.pso SM3000.vso SM3002.vso SM3003.vso SM3005.vso SM3025.vso SM3026.vso SM3027.vso \
            SM3028.vso SM3029.pso; do
  printf '\000\003\376\377\037\000\000\000' >"$loose/$name" # ps_3_0-style version token, then an instruction
done
python3 ../tools/shaders/mark.py "$loose"/*
i686-w64-mingw32-g++ -O2 -std=c++17 -static -I../src -include windows.h shader_files.cpp \
  ../src/lighting/shader_files.cpp -o "$work/shader_files_test.exe"
cd "$work"
export WINEDEBUG=-all
wine shader_files_test.exe none
printf '\000\003\376\377\037\000\000\000' >Data/Shaders/Loose/SM3011.pso
wine shader_files_test.exe SM3011.pso
rm Data/Shaders/Loose/SM3011.pso
wine shader_files_test.exe SM3011.pso
