#!/bin/sh
# Builds tests/shader_files.cpp and runs it under wine on a plugin shader set marked by tools/shaders/mark.py:
# complete, with one file replaced by an unmarked one (another mod's), with one
# missing, and with one marked by a release up to 1.6. Also the check that the driver accepts them, with one cut short.
set -e
cd "$(dirname "$0")"
work=../build/shader_files_test
loose=$work/Data/Shaders/Loose
rm -rf "$work"
mkdir -p "$loose"
for name in SM3000.pso SM3001.pso SM3003.pso SM3011.pso SM3002.pso SM3004.pso SM3006.pso SM3008.pso SM3009.pso \
            SM3010.pso SM3037.pso SM3000.vso SM3002.vso SM3003.vso SM3005.vso SM3012.vso SM3013.vso SM3014.vso \
            SM3015.vso SM3024.pso SM3025.pso SM3025.vso SM3026.vso SM3027.vso SM3028.vso SM3029.pso; do
  case $name in *.pso) type=377 ;; *) type=376 ;; esac
  printf "\\000\\003\\$type\\377\\000\\000\\000\\000\\377\\377\\000\\000" >"$loose/$name" # version token, nop, end token
done
python3 ../tools/shaders/mark.py "$loose"/*
i686-w64-mingw32-g++ -O2 -std=c++17 -static -I../src -include windows.h -include cstdio shader_files.cpp \
  ../src/lighting/shader_files.cpp ../src/support/log.cpp -o "$work/shader_files_test.exe"
cd "$work"
export WINEDEBUG=-all
wine shader_files_test.exe none
truncate -s -4 Data/Shaders/Loose/SM3011.pso
wine shader_files_test.exe cut
printf '\000\003\376\377\037\000\000\000' >Data/Shaders/Loose/SM3011.pso
wine shader_files_test.exe SM3011.pso
rm Data/Shaders/Loose/SM3011.pso
wine shader_files_test.exe SM3011.pso
printf '\000\003\376\377\376\377\005\000SinglePassLighting\000\000\037\000\000\000' >Data/Shaders/Loose/SM3011.pso
wine shader_files_test.exe SM3011.pso
