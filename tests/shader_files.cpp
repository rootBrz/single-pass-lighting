// Checks FindForeignShader on a Data\Shaders\Loose folder in the working directory. The argument is the file the
// check must report, or "none". With "none" it also checks FindRejectedShader on a stand-in device: every shader
// accepted, then the pixel shaders refused. With "cut" SM3011.pso has lost its end. Build and run: tests/shader_files.sh
#include "lighting/shader_files.hpp"

#include <d3d9.h>

#include <cassert>
#include <cstdio>
#include <cstring>

static bool gRefusePixelShaders;

static HRESULT WINAPI CreateVertex(void*, const DWORD* code, void**) {
    assert(code[0] == 0xFFFE0300);
    return D3D_OK;
}
static HRESULT WINAPI CreatePixel(void*, const DWORD* code, void**) {
    assert(code[0] == 0xFFFF0300);
    return gRefusePixelShaders ? D3DERR_INVALIDCALL : D3D_OK;
}

int main(int argc, char** argv) {
    assert(argc == 2);
    void* table[119] = {}; // IDirect3DDevice9's methods, in d3d9.h order
    table[91] = reinterpret_cast<void*>(CreateVertex);
    table[106] = reinterpret_cast<void*>(CreatePixel);
    void* device = table;
    if (!strcmp(argv[1], "cut")) {
        const char* rejected = lighting::FindRejectedShader(&device);
        assert(rejected && !strcmp(rejected, "SM3011.pso"));
        std::printf("shader_files cut: PASS\n");
        return 0;
    }
    const char* foreign = lighting::FindForeignShader();
    const bool none = !strcmp(argv[1], "none");
    assert(none ? !foreign : foreign && !strcmp(foreign, argv[1]));
    if (none) {
        assert(!lighting::FindRejectedShader(&device));
        gRefusePixelShaders = true;
        const char* rejected = lighting::FindRejectedShader(&device);
        assert(rejected && !strcmp(rejected, "SM3000.pso"));
    }
    std::printf("shader_files %s: PASS\n", argv[1]);
    return 0;
}
