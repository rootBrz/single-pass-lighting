// Scene objects by offset: lights, geometry, lighting properties and render passes. Header-only, so tests/ can
// run the lighting rules on fake objects with the same layout.
// Copyright (C) 2026 Single Pass Lighting contributors.
// SPDX-License-Identifier: GPL-3.0-only

#pragma once

#include "game/memory.hpp"

namespace game {

// List node of the scene's, a light's and a property's lists: +0 next, +4 prev, +8 item.
inline const uint8_t* NextNode(const uint8_t* node) { return Read<const uint8_t*>(node, 0); }
template <typename T = const uint8_t*> inline T NodeItem(const uint8_t* node) { return Read<T>(node, 8); }

// ShadowSceneLight: +0xE0 geometry list, +0xEC cast shadow, +0xF8 NiLight*, +0x110 frustum cull mask.
inline const uint8_t* LightGeometryList(const uint8_t* light) { return Read<const uint8_t*>(light, 0xE0); }
inline bool LightCastsShadow(const uint8_t* light) { return light[0xEC] == 1; }
// Lighting30's rebuild gives each active light with +0xEC != 0 a shadow pass (0x00BB59C0).
inline bool LightHasShadowPass(const uint8_t* light) { return light[0xEC] != 0; }
inline const uint8_t* LightNiLight(const uint8_t* light) { return Read<const uint8_t*>(light, 0xF8); }
inline bool LightFrustumCulled(const uint8_t* light) { return Read<uint16_t>(light, 0x110) == 0xFF; }

// NiPointLight: +0x30 flags (bit 0 application culled), +0x8C world position, +0xC4 dimmer, +0xD4 diffuse,
// +0xE0 radius.
inline bool NiLightCulled(const uint8_t* niLight) { return niLight[0x30] & 1; }
inline float NiLightPosition(const uint8_t* niLight, int axis) { return Read<float>(niLight, 0x8C + 4 * axis); }
inline float NiLightDimmer(const uint8_t* niLight) { return Read<float>(niLight, 0xC4); }
inline float NiLightDiffuse(const uint8_t* niLight, int channel) { return Read<float>(niLight, 0xD4 + 4 * channel); }
inline float NiLightRadius(const uint8_t* niLight) { return Read<float>(niLight, 0xE0); }

// Geometry: +0x8 name, +0x20 world NiBound* (centre, radius), +0xA8 shader property, +0xBC skin instance.
inline const char* GeometryName(const uint8_t* geometry) { return Read<const char*>(geometry, 8); }
inline bool GeometryIsSkinned(const uint8_t* geometry) { return Read<const void*>(geometry, 0xBC) != nullptr; }
inline const float* GeometryWorldBound(const uint8_t* geometry) { return Read<const float*>(geometry, 0x20); }
inline uint8_t* GeometryShaderProperty(const uint8_t* geometry) { return Read<uint8_t*>(geometry, 0xA8); }

// Lighting shader property: +0x1C type (1-12 are lighting properties), +0x60 light list, +0x74 refresh flag.
// Lighting30 GetRenderPasses rebuilds a cached pass's light array only while the flag is set.
inline bool IsLightingProperty(const uint8_t* property) { return Read<uint32_t>(property, 0x1C) - 1 <= 11; }
inline const uint8_t* PropertyLightList(const void* property) { return Read<const uint8_t*>(property, 0x60); }
inline void FlagLightRefresh(uint8_t* property) { property[0x74] = 1; }
// +0x38 pass cache key ((render mode << 8) | enabled passes): 0 makes the next GetRenderPasses rebuild the passes.
inline void InvalidatePasses(uint8_t* property) { memset(property + 0x38, 0, 4); }

// Render pass array (NiTArray): +4 data, +0xA size.
inline uint8_t* const* PassArrayData(const uint8_t* passes) { return Read<uint8_t* const*>(passes, 4); }
inline uint16_t PassArraySize(const uint8_t* passes) { return Read<uint16_t>(passes, 0xA); }

// Render pass: +0 geometry, +4 type, +9 light count, +0xC ShadowSceneLight*[] (the default light first).
inline const uint8_t* PassGeometry(const uint8_t* pass) { return Read<const uint8_t*>(pass, 0); }
inline uint16_t PassType(const uint8_t* pass) { return Read<uint16_t>(pass, 4); }
inline uint8_t PassLightCount(const uint8_t* pass) { return pass[9]; }
inline uint8_t** PassLights(const uint8_t* pass) { return Read<uint8_t**>(pass, 0xC); }
inline bool IsMainPass(uint16_t type) { return type >= 0x180 && type < 0x1BD; }
// One per actor shadow on the geometry, after the main pass; its light is the shadow-casting light.
inline bool IsShadowPass(uint16_t type) { return type >= 0x1C4 && type <= 0x1C7; }

} // namespace game
