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

// Lighting30's per-draw packet enable. A packet is uploaded only if it is both in the bound pass object's constant map,
// built once from that object's row, and enabled by the row UpdateShaderDirtyFlags picks for the pass type. From 0x1CD
// on, SelectPass (0x00C0ABD0) binds an earlier pass's object (0x1CD, 0x1CE: the one before; 0x1CF-0x1E1: two before),
// but the enable row stays the type's own for 0x1CD-0x1D2 and 0x1DB-0x1DF: Stealth Boy refraction uploaded the wrong
// registers or none (dark smears, missing body parts). EnableBoundPassPackets enables the bound object's row instead,
// for the call only: a row is also another pass's map and enable row.
using EnablePacketsFn = void(__fastcall*)(void* shader, void*, uint32_t pass);
bool HookL30EnablePackets(EnablePacketsFn hook);
void EnableBoundPassPackets(void* shader, uint32_t pass);

// PresetStages' call of InitShaderConstantMaps. The eye environment map pass, 0x1C3, has a pass object of its own;
// its vertex shader (the same as ShadowLightShader's SLS2052) reads the eye position in c40, which its row lacks.
// AddEyePositionPacket adds it to the row before the maps are built; UpdateTransformedPosition's hook supplies the
// value. False unless the row is stock (or ours).
using InitConstantMapsFn = void(__fastcall*)(void* shader, void*);
bool HookL30InitConstantMaps(InitConstantMapsFn hook);
void StockInitConstantMaps(void* shader);
bool AddEyePositionPacket();

// Lighting30Shader::SetupGeometryConstants' call of UpdateTransformedPosition (a 4x4 matrix by value, the geometry).
struct ShaderMatrix {
    float m[16];
};
using UpdateTransformedPositionFn = void(__stdcall*)(ShaderMatrix matrix, void* geometry);
bool HookL30UpdateTransformedPosition(UpdateTransformedPositionFn hook);
void StockUpdateTransformedPosition(ShaderMatrix matrix, void* geometry);
uint32_t CurrentPassType();
// The eye environment map pass's c40, as ShadowLightShader gives its environment map passes (0x244-0x24B): the camera
// minus the render origin, in the same camera-relative world space as the pass's world matrix (c8-c10) and eye
// centre (c39).
constexpr uint32_t kEyeEnvMapPass = 0x1C3;
void SetEyeEnvMapPosition();
// Actor shadow receivers, 0x1C4-0x1C7 (SM3029.pso): pixel c8.w > 0 takes the output alpha from the base texture, else
// from the shadow alone, as ShadowLightShader's receiver (SLS2156.pso) does. Nothing in Lighting30 uploads pixel c8,
// so the pass read whatever the previous shader left. Sets it to 0.
constexpr uint32_t kFirstShadowReceiverPass = 0x1C4, kLastShadowReceiverPass = 0x1C7;
void ClearShadowReceiverAlphaSwitch();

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

// Lighting30 sets its pass's light 0 up as the directional light, with the HDR sun scale, whatever the light is. The
// eye environment map pass (0x1C3) takes the property's first light, often a point light, and its reflection came out
// that scale brighter than ShadowLightShader's (SetLight1x2x skips the scale for point lights). Picks the setup by
// light type, as the engine's SetLight does.
bool HookLight0Setup();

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
