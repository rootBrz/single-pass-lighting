// Shader properties: reads, calls into the engine and the hooks on BSShaderPPLightingProperty and
// Lighting30ShaderProperty. Each Hook* first checks the entry or call it replaces and returns false, changing
// nothing, when another plugin already changed it.
// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <cstdint>

namespace game {

// --- BSShaderPPLightingProperty ---
constexpr uint32_t kShadowLightShader = 1; // shader index (+0x58) of the multi-pass ShadowLightShader

bool IsPPLightingProperty(const void* property);
uint32_t ShaderIndex(const void* property);
bool IsLod(const void* property);          // +0x24 bits 1-2: terrain LOD (stock forces ShadowLightShader), object LOD
bool HasStockOnlyFlag(const void* property); // +0x20 0x4000: the other flag stock forces ShadowLightShader for
// +0x20 0x20: stock's mark for decals and alpha geometry it keeps on ShadowLightShader.
uint32_t KeptOnStockMark(const void* property);
void SetKeptOnStockMark(void* property, uint32_t mark);

bool IsAlphaBlended(void* geometry); // its NiAlphaProperty blends
bool Supports30Lighting();           // the GPU runs Lighting30

// A Lighting30ShaderProperty the way stock builds one: 0x108 bytes from the game heap, then constructed from the
// BSShaderPPLightingProperty.
void* AllocateLighting30Property(); // null when out of memory
void* ConstructLighting30Property(void* memory, void* ppLightingProperty);

// --- Hooks ---
// BSShaderPPLightingProperty::ClarifyShader: picks the property a geometry draws with, once at load.
using ClarifyShaderFn = void*(__fastcall*)(void* property, void*, void* geometry, int forceShader, int allow30Shaders);
bool HookClarifyShader(ClarifyShaderFn hook);
void* StockClarifyShader(void* property, void* geometry, int forceShader, int allow30Shaders);

// Lighting30ShaderProperty::GetRenderPasses: returns the property's pass array, rebuilt or refreshed as needed.
using GetRenderPassesFn = void*(__fastcall*)(void* property, void*, void* geometry, int enabledPasses, void* count,
                                             int renderMode, void* accumulator, int update);
bool HookL30GetRenderPasses(GetRenderPassesFn hook);
void* StockL30GetRenderPasses(void* property, void* geometry, int enabledPasses, void* count, int renderMode,
                              void* accumulator, int update);

// SortShadowSceneLights as called on each Lighting30 refresh: sorts the property's light list by luminance at the
// bound.
using SortLightsFn = void(__fastcall*)(void* property, void*, void* bound);
bool HookL30SortLights(SortLightsFn hook);
void StockSortLights(void* property, void* bound);

// Lights per Lighting30 pass. PatchLightCap replaces the constructor's stock 5; SetLightCap changes it at run time.
constexpr uint32_t kStockLightCap = 5;
bool PatchLightCap(uint32_t lights);
void SetLightCap(uint32_t lights);

// Pixel c3 (alpha scale, alpha test reference, fog darken and brighten weights): stock uploads it only while a
// geometry fades and on the draw after, and leaves whatever the last shader wrote there otherwise. Uploads it on
// every Lighting30 draw.
bool PatchMaterialAlphaUpload();

// Pixel c3's fog mode: stock takes it from the alpha property's destination blend even when blending is off. Stock
// put only blended geometry on Lighting30; converted opaque geometry with a leftover SRCCOLOR or ONE there turns
// white or black with fog. Takes the mode only from blended geometry.
bool PatchFogModeGate();

// Pass 0x189 (skinned, vertex colours, out of specular range) binds the skinned declaration without vertex colour
// (Lighting30Shader::SelectPass loads +0x8C) over a vertex buffer packed with it: UV reads the colour and colour
// reads 0, so the mesh draws black (Mister Handy at a distance). Stock never drew such geometry on Lighting30.
// Binds the skinned vertex colour declaration (+0x94), as its twins 0x18D and 0x198 do.
// The same for the shadow receiver pass 0x1C7 (skinned, vertex colours).
bool PatchSkinnedColorDeclaration();

// The shadow caster passes pick their vertex colour declaration by colour data alone, but GetShaderDecl packs the
// buffer with colour when the data has colours or flag 37 (+0x24 0x20) is set: with the flag and no colours the
// caster binds a declaration without colour over a buffer with it. Makes the caster test both, as GetShaderDecl.
bool PatchShadowCasterColorTest();

// --- Patch check ---
// A patch made above that another plugin has since replaced. now: what is there instead, a vtable entry's or a
// call's target (code is true; 0 if the call is gone), or the patched value. essential: converted geometry needs it
// (the Lighting30 GetRenderPasses entry, the light cap, the c3 upload, the fog mode gate, the skinned colour
// declarations, the shadow caster colour test); the others only cost conversion or speed when lost.
struct ReplacedPatch {
    const char* name;
    uintptr_t at;
    uintptr_t now;
    bool code;
    bool essential;
};
// False when every patch made is intact; otherwise the first essential one replaced, or else the first replaced.
bool FindReplacedPatch(ReplacedPatch& replaced);

} // namespace game
