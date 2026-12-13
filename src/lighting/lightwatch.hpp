// Marks lighting properties for a light-list refresh when one of their lights changes whether it is active.
// Shared by the plugin and tests/lightwatch.cpp.
// Copyright (C) 2026 Single Pass Lighting contributors.
// SPDX-License-Identifier: GPL-3.0-only
//
// Lighting30ShaderProperty::GetRenderPasses (0x00BB4740) rebuilds a cached pass's light array only when the
// property's +0x74 flag is set. It takes the property's active non-shadow lights
// (BSShaderLightingProperty::GetFirstActiveNonShadowLight, 0x00B70600): ShadowSceneLight +0x110 (frustum cull)
// != 0xFF, NiLight (+0xF8) +0x30 bit 0 clear, and +0xEC (cast shadow) != 1. The engine sets the flag when a light
// is attached or removed (0x00B71560, 0x00B717A0) and when +0x110 flips to or from 0xFF (0x00B9E970), but not
// when +0xEC or the NiLight bit changes (ShadowSceneLight::SetCastShadow, 0x00B9DCB0, does not). A pass then
// keeps an outdated light set until something else sets the flag.
// Scan, run once per frame, compares each light's three inputs with the previous scan and, for a light whose
// inputs changed or that is new, sets the flag on every property it lights, the way 0x00B9E970 does: the
// ShadowSceneLight's geometry list (+0xE0; node +0 next, +8 geometry), geometry +0xA8 property, property types
// (+0x1C) 1-12.

#pragma once

#include "game/scene.hpp"

namespace lightwatch {

constexpr uint32_t kMaxTracked = 256; // lights followed per scan; later ones are marked on every scan

// The three inputs of "active" as bits: culled, no NiLight / NiLight culled, cast shadow.
inline uint8_t Inputs(const uint8_t* light) {
    const uint8_t* niLight = game::LightNiLight(light);
    const uint8_t niLightState = !niLight ? 2 : game::NiLightCulled(niLight) ? 4 : 0;
    return uint8_t((game::LightFrustumCulled(light) ? 1 : 0) | niLightState | (game::LightCastsShadow(light) ? 8 : 0));
}

// Sets the refresh flag (+0x74) on every lighting property the light reaches.
inline void MarkProperties(const uint8_t* light) {
    for (const uint8_t* node = game::LightGeometryList(light); node; node = game::NextNode(node)) {
        const uint8_t* geometry = game::NodeItem(node);
        uint8_t* property = geometry ? game::GeometryShaderProperty(geometry) : nullptr;
        if (property && game::IsLightingProperty(property))
            game::FlagLightRefresh(property);
    }
}

struct Entry {
    const uint8_t* light;
    uint8_t inputs;
};

class Watcher {
public:
    // lights: the scene's light list head (node +0 next, +8 ShadowSceneLight*). Returns the lights marked.
    uint32_t Scan(const uint8_t* lights) {
        Entry* previous = entries_[current_];
        Entry* now = entries_[current_ ^ 1];
        uint32_t count = 0, marked = 0;
        for (const uint8_t* node = lights; node; node = game::NextNode(node)) {
            const uint8_t* light = game::NodeItem(node);
            if (!light)
                continue;
            const uint8_t inputs = Inputs(light);
            // Lists keep their order, so the light is usually at the same index as in the previous scan.
            const Entry* old = count < count_ && previous[count].light == light ? &previous[count] : Find(previous, light);
            if (!old || old->inputs != inputs) {
                MarkProperties(light);
                ++marked;
            }
            if (count < kMaxTracked)
                now[count++] = {light, inputs};
        }
        count_ = count;
        current_ ^= 1;
        return marked;
    }

private:
    const Entry* Find(const Entry* entries, const uint8_t* light) const {
        for (uint32_t i = 0; i < count_; ++i)
            if (entries[i].light == light)
                return &entries[i];
        return nullptr;
    }

    Entry entries_[2][kMaxTracked];
    uint32_t count_ = 0;
    uint32_t current_ = 0;
};

} // namespace lightwatch
