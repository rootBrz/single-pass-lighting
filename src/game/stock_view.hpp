// Debug view, F8: shows loaded single-pass geometry with stock's ShadowLightShader and back, without reloading it.
// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#ifdef SPL_DEBUG

namespace game {

// Switches every geometry in the world scene and the first-person model. Only between frames: a frame's queued render
// passes belong to one shader. Geometry loaded later is converted as usual, so call again to include it.
void ShowStockLighting(bool stock);

// Logs, once each, lights that a property on the player's models lists but that are freed or do not list the geometry
// back: such a light is not taken off the property when it goes, and removing the geometry then crashes (0x00B9FD05).
void LogBrokenLightLinks();

} // namespace game

#endif // SPL_DEBUG
