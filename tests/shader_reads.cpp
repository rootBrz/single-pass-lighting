// Checks ParseShaderReads on stock shader files. Build and run: tests/shader_reads.sh
#include "lighting/shader_reads.hpp"

#include <cassert>
#include <cstdlib>
#include <string>
#include <cstdio>
#include <vector>

static std::vector<uint32_t> Load(const char* path) {
    FILE* f = fopen(path, "rb");
    if (!f) {
        fprintf(stderr, "cannot open %s\n", path);
        exit(1);
    }
    std::vector<uint32_t> words;
    uint32_t w;
    while (fread(&w, 4, 1, f) == 1)
        words.push_back(w);
    fclose(f);
    return words;
}

static lighting::ShaderReads Parse(const char* path) {
    auto code = Load(path);
    lighting::ShaderReads r;
    assert(lighting::ParseShaderReads(code.data(), code.size(), r));
    return r;
}

int main(int, char** argv) {
    const std::string dir = argv[1]; // build/shaders/stock
    // SM3033.vso (refraction, not skinned): dp4 c0-c3 to oPos, dp3 c4/c5 normal rows, c6/c7 are def
    auto a = Parse((dir + "/SM3033.vso").c_str());
    for (int r = 0; r < 256; ++r)
        assert(a.read[r] == (r <= 5));
    assert(a.defined[6] && a.defined[7] && !a.defined[5]);
    assert(a.indexedCount == 0);
    // SM3035.vso: c0-c6, c38 and c40; c7 is def
    auto b = Parse((dir + "/SM3035.vso").c_str());
    for (int r = 0; r < 256; ++r)
        assert(b.read[r] == (r <= 6 || r == 38 || r == 40));
    // Skinned refraction: the bone palette through a0 from c52 on, the normal rows from c24 and c25
    auto c = Parse(argv[2]);
    assert(c.indexedCount >= 3 && c.indexed[0] == 52);
    assert(c.read[24] && c.read[25] && c.read[20] && c.read[23]);
    // Not a shader
    uint32_t junk[4] = {1, 2, 3, 4};
    lighting::ShaderReads r;
    assert(!lighting::ParseShaderReads(junk, 4, r));
    puts("PASS");
}
