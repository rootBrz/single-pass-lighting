// Checks DropMissingColor on ShadowLightShader's skinned layout.
#include "lighting/vertex_layout.hpp"

#include <cstdio>
#include <cstring>

namespace {
#define ELEMENT(offset, type, usage) {0, offset, D3DDECLTYPE_##type, 0, D3DDECLUSAGE_##usage, 0}
const D3DVERTEXELEMENT9 kColor[] = {
    ELEMENT(0, FLOAT3, POSITION), ELEMENT(12, FLOAT3, BLENDWEIGHT), ELEMENT(24, D3DCOLOR, BLENDINDICES),
    ELEMENT(28, FLOAT3, NORMAL), ELEMENT(40, FLOAT4, COLOR), ELEMENT(56, FLOAT2, TEXCOORD),
    ELEMENT(64, FLOAT3, TANGENT), ELEMENT(76, FLOAT3, BINORMAL), D3DDECL_END()};
const D3DVERTEXELEMENT9 kNoColor[] = {
    ELEMENT(0, FLOAT3, POSITION), ELEMENT(12, FLOAT3, BLENDWEIGHT), ELEMENT(24, D3DCOLOR, BLENDINDICES),
    ELEMENT(28, FLOAT3, NORMAL), ELEMENT(40, FLOAT2, TEXCOORD), ELEMENT(48, FLOAT3, TANGENT),
    ELEMENT(60, FLOAT3, BINORMAL), D3DDECL_END()};

int failures;
void Check(const char* what, bool ok) {
    if (!ok) {
        ++failures;
        printf("FAIL %s\n", what);
    }
}
} // namespace

int main() {
    D3DVERTEXELEMENT9 e[16];
    memcpy(e, kColor, sizeof(kColor));
    Check("drops the colour", lighting::DropMissingColor(e, 72) && !memcmp(e, kNoColor, sizeof(kNoColor)));
    Check("a layout without colour stays", !lighting::DropMissingColor(e, 72));
    memcpy(e, kColor, sizeof(kColor));
    Check("a buffer with colour stays", !lighting::DropMissingColor(e, 88));
    Check("another stride stays", !lighting::DropMissingColor(e, 40));
    Check("nothing changed", !memcmp(e, kColor, sizeof(kColor)));
    puts(failures ? "vertex_layout: FAILED" : "vertex_layout: ok");
    return failures;
}
