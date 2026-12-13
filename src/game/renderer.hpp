// The renderer's frame counter and the scene's light list.
// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <cstdint>

namespace game {

// The renderer's frame counter and the head of ShadowSceneNode's light list (node +0 next, +8 ShadowSceneLight*);
// false before the renderer and the scene exist.
bool FrameAndSceneLights(uint32_t& frame, const uint8_t*& lights);

} // namespace game
