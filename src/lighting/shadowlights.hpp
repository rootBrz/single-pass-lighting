// Lighting30 GetRenderPasses refreshes a cached pass's lights in place (0x00BB504F) and gives every shadow pass
// (0x1C4-0x1C7) the property's first active light, where its rebuild (0x00BB59B3) gives the k-th shadow pass the
// k-th active light casting a shadow. Its cache key holds no lights, so a change in their number keeps the old
// passes too. With several actor shadows on a surface, each pass drew the first actor's shadow, and an actor
// arriving or leaving added or dropped none. Header-only, so tests/ can run it on fake objects.
// Copyright (C) 2026 Single Pass Lighting contributors.
// SPDX-License-Identifier: GPL-3.0-only

#pragma once

#include "game/scene.hpp"

namespace shadowlights {

// The next light of a property's list that the rebuild gives a shadow pass, walking as
// GetFirstActiveLight/GetNextActiveLight (0x00B70590/0x00B70680) do: active means not frustum-culled and its
// NiLight not culled, and an empty item ends the list.
inline uint8_t* NextShadowLight(const uint8_t*& node) {
    while (node) {
        uint8_t* light = game::NodeItem<uint8_t*>(node);
        node = game::NextNode(node);
        if (!light) {
            node = nullptr;
            return nullptr;
        }
        const uint8_t* niLight = game::LightNiLight(light);
        const bool active = !game::LightFrustumCulled(light) && !(niLight && game::NiLightCulled(niLight));
        if (active && game::LightHasShadowPass(light))
            return light;
    }
    return nullptr;
}

// Gives the shadow passes the lights the rebuild would, in order. Returns false when the number of shadow passes
// differs from the number of lights casting one: the passes need a rebuild. Geometry without shadow passes is left
// alone, as stock leaves it.
inline bool Assign(const uint8_t* passArray, const uint8_t* lightList) {
    uint8_t* const* data = game::PassArrayData(passArray);
    const uint16_t size = game::PassArraySize(passArray);
    const uint8_t* node = lightList;
    bool any = false;
    for (uint16_t i = 0; data && i < size; ++i) {
        const uint8_t* pass = data[i];
        if (!pass || !game::IsShadowPass(game::PassType(pass)) || game::PassLightCount(pass) != 1)
            continue;
        uint8_t** lights = game::PassLights(pass);
        if (!lights)
            continue;
        any = true;
        uint8_t* light = NextShadowLight(node);
        if (!light)
            return false;
        lights[0] = light;
    }
    return !any || !NextShadowLight(node);
}

} // namespace shadowlights
