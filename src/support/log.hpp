// logs\SinglePassLighting.log in the game folder, rewritten at each start.
// SPDX-License-Identifier: GPL-3.0-only
#pragma once

void OpenLog();

// wsprintf format: %s, %d, %u, %X and widths; no floats. Lines need their own "\n".
void Log(const char* format, ...);
