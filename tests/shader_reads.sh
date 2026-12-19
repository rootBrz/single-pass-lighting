#!/bin/sh
# Builds tests/shader_reads.cpp natively and runs it on the stock refraction shaders.
set -e
cd "$(dirname "$0")"
mkdir -p ../build
g++ -O1 -std=c++17 -I../src shader_reads.cpp -o ../build/shader_reads_test
../build/shader_reads_test ../build/shaders/stock ../build/shaders/stock/SM3034.vso
