// Debug view, only in a debug build (./build.sh debug, SPL_DEBUG), and there only with
// Data\NVSE\Plugins\SinglePassLighting.debug present. F10 cycles what Lighting30 draws show (the pass, the object,
// a texture, vertex colour, ambient, lighting without textures, fog); F11 logs every draw of the next frame with its
// pass, distance, shaders, constants, textures and vertex layout; F8 switches loaded geometry between single-pass and
// stock lighting; F4 turns the register audit on and off (register_audit.hpp).
// SPDX-License-Identifier: GPL-3.0-only
#pragma once

namespace lighting {

#ifdef SPL_DEBUG
void InitDebugView(); // at load: checks for the debug file
void DebugViewFrame(); // once a frame (NVSE MainGameLoop): installs the device hooks, reads the keys
#else
inline void InitDebugView() {}
inline void DebugViewFrame() {}
#endif

} // namespace lighting
