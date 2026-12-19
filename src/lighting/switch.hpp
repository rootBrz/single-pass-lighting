// The A/B switch: gOptimize = 1 converts geometry and keeps its lights current, 0 leaves new geometry on stock
// lighting (the Lighting30 fixes stay installed, main.cpp). Geometry already loaded keeps its
// shader: its vertex buffer is packed for it.
// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <cstdint>

// Exported, and its address logged, so a profiler can flip it in the running game and compare both in one session.
// The light cap follows it (light_cap.hpp).
extern "C" __declspec(dllexport) volatile uint8_t gOptimize;
// Set when a compatibility check turns single-pass lighting off (main.cpp); the debug view's F8 then leaves gOptimize
// alone.
extern bool gOptimizeLocked;
