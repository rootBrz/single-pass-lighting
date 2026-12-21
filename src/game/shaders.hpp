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

// Whether stock would draw this Lighting30 geometry with ShadowLightShader: the plugin converted it.
bool StockDrawsMultiPass(const void* property, void* geometry);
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
// registers or none (dark smears, missing body parts). PatchBoundPassRow makes it pick the bound object's row instead.
bool PatchBoundPassRow();

// The eye environment map pass, 0x1C3, has a pass object of its own; its vertex shader (the same as
// ShadowLightShader's SLS2052) reads the eye position in c40, which its row lacks. PatchEyePassPackets adds it to the
// row PresetStages stores, so the constant map built from it has c40; UpdateTransformedPosition's hook supplies the
// value. Installed before the renderer runs PresetStages.
bool PatchEyePassPackets();

// Lighting30Shader::SetupGeometryConstants' call of UpdateTransformedPosition (a 4x4 matrix by value, the
// geometry's world transform, at geometry + 0x68).
struct ShaderMatrix {
    float m[16];
};
using UpdateTransformedPositionFn = void(__stdcall*)(ShaderMatrix matrix, void* worldTransform);
bool HookL30UpdateTransformedPosition(UpdateTransformedPositionFn hook);
void StockUpdateTransformedPosition(ShaderMatrix matrix, void* worldTransform);
uint32_t CurrentPassType();
// The eye environment map pass's c40, as ShadowLightShader gives its environment map passes (0x244-0x24B): the camera
// minus the render origin, in the same camera-relative world space as the pass's world matrix (c8-c10) and eye
// centre (c39).
constexpr uint32_t kEyeEnvMapPass = 0x1C3;
void SetEyeEnvMapPosition();
// The other environment map passes, 0x1BD-0x1C2. ShadowLightShader scales the normal map's tilt by 0.1 (its
// vertex shaders do) and fades the reflection with fog twice, in the shader and by the fog pass it blends over
// everything; Lighting30 halves the tilt and fades once. MarkEnvMap sets pixel c11.y, which tells SM3024/SM3025.pso
// (tools/shaders/env_map.py) whether the geometry of the pass being drawn must reflect as ShadowLightShader does.
constexpr uint32_t kFirstEnvMapPass = 0x1BD; // the main lit passes are 0x17F-0x1BC
void MarkEnvMap();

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
// The same for the shadow receiver pass 0x1C7 and the cloak pass 0x1CF (skinned, vertex colours; a cloaked Mister
// Handy read its UV from the colour).
bool PatchSkinnedColorDeclaration();

// The shadow caster passes pick their vertex colour declaration by colour data alone, but GetShaderDecl packs the
// buffer with colour when the data has colours or flag 37 (+0x24 0x20) is set: with the flag and no colours the
// caster binds a declaration without colour over a buffer with it. Makes the caster test both, as GetShaderDecl.
bool PatchShadowCasterColorTest();
// The same for the VATS silhouette passes 0x1D3-0x1D6: a skinned, alpha-tested helmet with the flag and no colours
// sampled its alpha at the colour bytes of the buffer, and VATS saw the head as occluded.
bool PatchSilhouetteColorTest();

// Lighting30 sets its pass's light 0 up as the directional light, with the HDR sun scale, whatever the light is. The
// eye environment map pass (0x1C3) takes the property's first light, often a point light, and its reflection came out
// that scale brighter than ShadowLightShader's (SetLight1x2x skips the scale for point lights). Picks the setup by
// light type, as the engine's SetLight does.
bool HookLight0Setup();

// Lighting30 clamps the glow map and environment mask by the property's clamp mode; ShadowLightShader always wraps
// them. Wraps them on the geometry it would have drawn.
bool HookMapClamp();

// Turns the alpha test off in Lighting30's skinned VATS mask passes, as ShadowLightShader's does.
bool HookSkinnedMaskStates();

// --- Patch check ---
// A patch site that holds something else than it should. now: the code it leads to (a vtable entry's or a call's
// target), 0 if none. hook: the function this plugin's patch leads to, 0 if
// it leads to none. essential: single-pass lighting is wrong or does nothing without it; the others cost speed or a
// small visual fix when lost.
struct ReplacedPatch {
    const char* name;
    uintptr_t at;
    uintptr_t now;
    uintptr_t hook;
    bool essential;
};
// Whether a site a patch above needs (all but the sort call's) is no longer stock, and the first such site: checked
// before writing any, so a site another plugin took first leaves every one stock.
bool ChangedSite(ReplacedPatch& changed);
// The next patch made above that another plugin has since changed, comparing all its bytes; each is found once. False
// when there is no new one.
bool FindReplacedPatch(ReplacedPatch& replaced);

} // namespace game
