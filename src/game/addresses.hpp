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
// Lighting30ShaderProperty::GetRenderPasses, depth map (shadow caster) passes: mov edx, [geometry+0xB8]; cmp
// [edx+0x28], 0 picks 0x1C9/0x1CB (colour declaration) by colour data alone.
constexpr uintptr_t kShadowCasterColorTest = 0x00BB47E3;

} // namespace addr
