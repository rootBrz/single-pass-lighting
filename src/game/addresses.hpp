// Fallout NV 1.4.0.525 addresses. Only game/*.cpp include this.
// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <cstdint>

namespace addr {

// Globals
constexpr uintptr_t kRenderer = 0x011F9508;          // NiDX9Renderer*, frame counter at +0x204
constexpr uintptr_t kShadowSceneNode = 0x011F91C8;   // ShadowSceneNode*, light list head at +0xB4
constexpr uintptr_t kLighting30Capable = 0x011F94A6; // bool: the GPU supports 3.0 lighting
constexpr uintptr_t kLightCap = 0x011AE60C;          // lights per Lighting30 pass, read per draw (0x00BBC21B)
constexpr uintptr_t kCurrentPass = 0x011F91E0;       // render pass being drawn, set by BSBatchRenderer::RenderPassImmediately (0x00B994F0)
constexpr uintptr_t kEyePosition = 0x011FA2A0;       // camera world position (float x, y, z)

// Functions
constexpr uintptr_t kGameAllocate = 0x00AA13E0;        // void* __cdecl (size)
constexpr uintptr_t kLighting30Construct = 0x00BB4540; // __thiscall (BSShaderPPLightingProperty*)
constexpr uintptr_t kGetGeometryProperty = 0x00A59D30; // NiProperty* __thiscall NiAVObject (type)
constexpr uintptr_t kCreateMessageMenu = 0x00703E80;   // bool __cdecl Interface::CreateMessageMenu(text, ...)
constexpr uintptr_t kShowCornerMessage = 0x007052F0;   // bool __cdecl Interface::ShowMessage (text, emotion, icon, sound, seconds, to front)

// BSShaderPPLightingProperty::ClarifyShader, vtable slot 44
constexpr uintptr_t kPPLightingVtable = 0x010AE0D0;
constexpr uintptr_t kClarifyShaderEntry = 0x010AE180;
constexpr uintptr_t kClarifyShader = 0x00B68880;

// Lighting30ShaderProperty::GetRenderPasses, vtable slot 40
constexpr uintptr_t kL30GetRenderPassesEntry = 0x010B99B0;
constexpr uintptr_t kL30GetRenderPasses = 0x00BB4740;

// Lighting30Shader::PresetStages (0x00C072C0) fills the per-pass tables below; row i belongs to the pass object at
// 0x01200EC0 + 4i (pass type i + 376 up to 0x1CC). The first table holds the vertex constant packets (bit n + 1 for
// packet n of the 17 at 0x01201080; packet 4 is BoneMatrix3, c52), the second (0x01200868) the pixel packets at
// 0x012010C4 (bit 6 is the refraction power, pixel c6). PresetStages ends by calling InitShaderConstantMaps
// (0x00C06F80), which builds each pass object's constant map from the first table: a packet missing from a pass's
// row then is missing from its map, whatever the row says later.
// PresetStages' only store to the eye environment map pass's row (0x1C3, row 75 at 0x01200B54):
// mov dword [0x01200B54], 0x32082.
constexpr uintptr_t kEyePassPacketsStore = 0x00C099AC;
// Lighting30Shader::UpdateShaderDirtyFlags (0x00BBE120, thiscall, pass type read into eax): before each draw it
// enables the packets of one row of both tables, esi. Its switch sets esi for the special passes (0x1D3-0x1DA:
// type - 378); every other type reaches lea esi, [eax - 376] here, followed by xor ecx, ecx and lea eax, [ecx + 1].
constexpr uintptr_t kPassRowDefault = 0x00BBE213;

// Lighting30Shader::SetupGeometryConstants (0x00BBEF90) calls UpdateTransformedPosition (__stdcall, a 4x4 matrix by
// value and the geometry) for every pass but the texture effect ones; it fills the c40 packet's data with the camera
// in the geometry's model space.
constexpr uintptr_t kUpdateTransformedPositionCall = 0x00BBF106;
constexpr uintptr_t kUpdateTransformedPosition = 0x00BBB890;
constexpr uintptr_t kCurrentPassType = 0x011F91E4; // uint32, the pass being set up
constexpr uintptr_t kCameraPosition = 0x011FA2A0;  // float[3], world
constexpr uintptr_t kRenderOrigin = 0x011F474C;    // float[3], subtracted from every world position
constexpr uintptr_t kEyePositionData = 0x01201370; // float[4], the c40 packet's data

// SortShadowSceneLights, called from Lighting30 GetRenderPasses: thiscall (property, NiBound*), ret 4
constexpr uintptr_t kL30SortLightsCall = 0x00BB4F0E;
constexpr uintptr_t kSortShadowSceneLights = 0x00B70390;

// Lighting30Shader's constructor: mov dword ptr [kLightCap], 5
constexpr uintptr_t kLightCapImmediate = 0x00BBC97A;

// Lighting30Shader::SetupGeometryConstants_MaterialAlpha (0x00BBE9C0): jnz that uploads pixel c3 only while a
// geometry fades and on the draw after
constexpr uintptr_t kMaterialAlphaUploadJump = 0x00BBEC9F;

// Same function: the 31 bytes that pick pixel c3's fog mode (z darken, w brighten) from the alpha property's
// destination blend (flags bits 5-8: ONE darkens, SRCCOLOR brightens), up to the fcomp at 0x00BBEC7F
constexpr uintptr_t kMaterialAlphaFogMode = 0x00BBEC60;

// Lighting30Shader::SelectPass, case 0x189: mov eax, [ecx+0x8C], the skinned declaration without vertex colour,
// for a pass whose vertex shader (SKIN VC) reads the colour. Its twins 0x18D and 0x198 load +0x94, skinned with colour.
constexpr uintptr_t kSkinnedColorPassDeclaration = 0x00C0ADCC;
// The same for case 0x1C7, the shadow receiver pass of skinned vertex-coloured geometry (0x1C5 without skinning loads
// +0x84, colour).
constexpr uintptr_t kSkinnedColorShadowDeclaration = 0x00C0B4B9;
// The same for case 0x1CF, the refraction (Stealth Boy cloak) pass GetRenderPasses picks for skinned geometry with
// vertex colours (0x1CE without).
constexpr uintptr_t kSkinnedColorCloakDeclaration = 0x00C0B5BE;
// Lighting30ShaderProperty::GetRenderPasses, depth map (shadow caster) passes: mov edx, [geometry+0xB8]; cmp
// [edx+0x28], 0 picks 0x1C9/0x1CB (colour declaration) by colour data alone.
constexpr uintptr_t kShadowCasterColorTest = 0x00BB47E3;
// The same for the VATS silhouette passes (render mode 8): mov edx, [ebp+0xB8]; xor bl, bl; cmp [edx+0x28], 0; jz;
// mov bl, 1 picks 0x1D4/0x1D6 (colour declaration) by colour data alone.
constexpr uintptr_t kSilhouetteColorTest = 0x00BB4910;
// Lighting30Shader::SetupGeometryConstants_Lights: call SetDirectionalLight3x for the pass's light 0, whatever the
// light is. BSShaderLightingProperty::SetLight (0x00B71360) sends Lighting30 point and spot lights (ShadowSceneLight
// +0xF4) to SetPointLight3x instead.
constexpr uintptr_t kLight0Call = 0x00BBC109;
constexpr uintptr_t kSetDirectionalLight3x = 0x00B70DE0;
constexpr uintptr_t kSetPointLight3x = 0x00B71130;

} // namespace addr
