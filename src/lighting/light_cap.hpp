// Up to 20 lights per Lighting30 pass instead of 5.
// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <cstdint>

namespace lighting {

constexpr uint32_t kMaxLights = 20; // the default light + 19 point lights

bool InstallLightCap();
// Sets the cap to 20 while gOptimize is on and to stock 5 while off, so every way of flipping the switch turns
// the cap with it. Called before each Lighting30 pass list is used.
void SyncLightCap();
uint32_t ShaderLights();         // the default light + the point lights the installed shaders read

} // namespace lighting
