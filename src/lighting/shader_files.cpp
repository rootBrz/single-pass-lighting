// shaders/build.sh marks each shader it builds with a comment token holding kMark right after the
// version token (tools/shaders/mark.py, which says when its number changes); Direct3D skips comments. Shader Loader loads whichever file
// Data\Shaders\Loose ends up with, and this reads the same files (through Mod Organizer's virtual folder too).
// A set mixing this plugin's shaders with another mod's pairs vs_3_0 with ps_2_x, which Direct3D refuses to draw,
// and stock shadow receivers put actor shadows on the wrong side under LOD Flicker Fix.
#include "lighting/shader_files.hpp"

#include <d3d9.h>

#include <cstdint>
#include <cstring>

#include "support/log.hpp"

namespace lighting {

namespace {

// Everything shaders/build.sh puts in Loose: rebuilt, converted, and the shadow receivers.
constexpr const char* kFiles[] = {
    "SM3000.pso", "SM3001.pso", "SM3003.pso", "SM3011.pso", "SM3002.pso", "SM3004.pso", "SM3006.pso",
    "SM3008.pso", "SM3009.pso", "SM3010.pso", "SM3037.pso", "SM3000.vso", "SM3002.vso", "SM3003.vso",
    "SM3005.vso", "SM3012.vso", "SM3013.vso", "SM3014.vso", "SM3015.vso", "SM3024.pso", "SM3025.pso",
    "SM3025.vso", "SM3026.vso", "SM3027.vso", "SM3028.vso", "SM3029.pso",
};
constexpr char kMark[] = "SinglePassLighting2";

bool IsOurs(const char* name) {
    char path[64];
    wsprintfA(path, "Data\\Shaders\\Loose\\%s", name);
    HANDLE file = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    if (file == INVALID_HANDLE_VALUE)
        return false;
    uint8_t head[8 + sizeof(kMark)] = {};
    DWORD read = 0;
    const bool ok = ReadFile(file, head, sizeof(head), &read, nullptr) && read == sizeof(head);
    CloseHandle(file);
    uint16_t comment;
    memcpy(&comment, head + 4, 2);
    return ok && comment == 0xFFFE && memcmp(head + 8, kMark, sizeof(kMark) - 1) == 0;
}

} // namespace

const char* FindForeignShader() {
    static bool checked;
    static const char* foreign;
    if (!checked) {
        checked = true;
        for (const char* name : kFiles)
            if (!IsOurs(name)) {
                foreign = name;
                break;
            }
    }
    return foreign;
}

const char* FindRejectedShader(void* d3dDevice) {
    auto* device = static_cast<IDirect3DDevice9*>(d3dDevice);
    const char* rejected = nullptr;
    for (const char* name : kFiles) {
        static DWORD code[8192]; // the largest shader is about 2000
        char path[64];
        wsprintfA(path, "Data\\Shaders\\Loose\\%s", name);
        HANDLE file = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
        DWORD read = 0;
        if (file != INVALID_HANDLE_VALUE) {
            ReadFile(file, code, sizeof(code), &read, nullptr);
            CloseHandle(file);
        }
        HRESULT result = E_FAIL; // a cut-off file: Direct3D would read past its end
        if (read >= 8 && read % 4 == 0 && code[read / 4 - 1] == 0x0000FFFF) {
            IUnknown* shader = nullptr;
            result = code[0] >> 16 == 0xFFFF
                         ? device->CreatePixelShader(code, reinterpret_cast<IDirect3DPixelShader9**>(&shader))
                         : device->CreateVertexShader(code, reinterpret_cast<IDirect3DVertexShader9**>(&shader));
            if (shader)
                shader->Release();
        }
        if (FAILED(result)) {
            Log("Shader %s rejected: 0x%08X\n", name, static_cast<unsigned>(result));
            if (!rejected)
                rejected = name;
        }
    }
    return rejected;
}

} // namespace lighting
