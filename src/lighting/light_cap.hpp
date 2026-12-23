// Up to 20 lights per Lighting30 pass instead of 5.
// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <cstdint>

namespace lighting {

constexpr uint32_t kMaxLights = 20; // the default light + 19 point lights
constexpr uint32_t kSpecularLights = 18; // + 17, all the specular shaders fit (shaders/lighting30.hlsl)

bool InstallLightCap();
// Sets the cap to 20 while gOptimize is on and to stock 5 while off, so every way of flipping the switch turns
// the cap with it. Called before each Lighting30 pass list is used.
void SyncLightCap();
// The default light + the point lights the pixel shader of a pass of this type reads.
uint32_t ShaderLights(uint16_t passType);

} // namespace lighting
