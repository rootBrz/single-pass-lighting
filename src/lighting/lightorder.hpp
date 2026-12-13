// Light order for Lighting30 passes, shared by the plugin and tests/lightorder.cpp.
// Copyright (C) 2026 Single Pass Lighting contributors.
// SPDX-License-Identifier: GPL-3.0-only
//
// Every shipped Lighting30 pixel shader reads the default light and at most 3 point lights (constants
// c20-c28); the rebuilt ones (shaders/lighting30.hlsl) read 19, the most a pass holds (DAT_011AE60C = 20).
// GetRenderPasses puts all of a property's active lights into its one main pass in list order, so a mesh with
// more lights keeps whichever come first and drops the rest; stock ShadowLightShader draws extra passes
// instead. Ordering the lights after the default light by their estimated contribution to the geometry keeps
// each mesh's strongest ones, so a dropped light is one that barely reaches the mesh.

#pragma once

#include "game/scene.hpp"

#include <cmath>

namespace lightorder {

constexpr uint32_t kShaderLights = 4; // default light + the 3 point lights a stock shader reads

// Diffuse luminance x dimmer x falloff at the bound's nearest point; 0 if out of range. Bound: centre, radius.
inline float Score(const uint8_t* shadowSceneLight, const float* bound) {
    const uint8_t* light = game::LightNiLight(shadowSceneLight);
    if (!light)
        return 0.0f;
    const float radius = game::NiLightRadius(light);
    if (!(radius > 0.0f))
        return 0.0f;
    const float dx = game::NiLightPosition(light, 0) - bound[0];
    const float dy = game::NiLightPosition(light, 1) - bound[1];
    const float dz = game::NiLightPosition(light, 2) - bound[2];
    float d = std::sqrt(dx * dx + dy * dy + dz * dz) - bound[3];
    if (d < 0.0f)
        d = 0.0f;
    const float falloff = 1.0f - (d / radius) * (d / radius);
    if (falloff <= 0.0f)
        return 0.0f;
    const float luminance = 0.3f * game::NiLightDiffuse(light, 0) + 0.59f * game::NiLightDiffuse(light, 1) +
                            0.11f * game::NiLightDiffuse(light, 2);
    return game::NiLightDimmer(light) * luminance * falloff;
}

// Stable sort of lights[1..count-1] by descending score; lights[0] (the default light) stays first.
inline void Order(uint8_t** lights, uint32_t count, const float* bound) {
    if (count <= kShaderLights || count > 255)
        return;
    float score[255];
    for (uint32_t i = 1; i < count; ++i)
        score[i] = lights[i] ? Score(lights[i], bound) : -1.0f;
    for (uint32_t i = 2; i < count; ++i) {
        uint8_t* light = lights[i];
        const float s = score[i];
        uint32_t j = i;
        for (; j > 1 && score[j - 1] < s; --j) {
            lights[j] = lights[j - 1];
            score[j] = score[j - 1];
        }
        lights[j] = light;
        score[j] = s;
    }
}

} // namespace lightorder
