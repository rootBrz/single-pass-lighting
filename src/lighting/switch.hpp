// The A/B switch: gOptimize = 1 runs the plugin's lighting, 0 the stock code. Geometry already loaded keeps its
// shader: its vertex buffer is packed for it.
// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <cstdint>

// Exported, and its address logged, so a profiler can flip it in the running game and compare both in one session.
// The light cap follows it (light_cap.hpp).
extern "C" __declspec(dllexport) volatile uint8_t gOptimize;
