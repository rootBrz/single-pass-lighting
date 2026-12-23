// The renderer: frame counter, scene lights, D3D device, the pass being drawn and the camera.
// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <cstdint>

namespace game {

// The renderer's frame counter and the head of ShadowSceneNode's light list (node +0 next, +8 ShadowSceneLight*);
// false before the renderer and the scene exist.
bool FrameAndSceneLights(uint32_t& frame, const uint8_t*& lights);

// What the game chose at startup, after checking the ini settings against the card.
struct GraphicsSettings {
    uint32_t width, height;
    uint32_t samples; // MSAA; below 2 is off
    bool transparencyMsaa, hdr, bloom;
    int shaderPackage;
};
GraphicsSettings ReadGraphicsSettings();

void* D3DDevice();               // the renderer's IDirect3DDevice9, null before the renderer exists
const uint8_t* CurrentPass();    // the render pass being drawn (scene.hpp), or the last one drawn
const float* EyePosition();      // camera world position: x, y, z
// ShadowSceneNode +0x1E4: added to a light's position where stock ranks lights (0x00B9DBE0); null before the scene.
const float* SceneLightOffset();

} // namespace game
