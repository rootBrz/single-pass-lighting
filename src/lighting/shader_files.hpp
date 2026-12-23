// Whether Data\Shaders\Loose holds this plugin's shaders, as Shader Loader will load them.
// SPDX-License-Identifier: GPL-3.0-only
#pragma once

namespace lighting {

// The first of the plugin's shader files that is missing or another mod's (another mod later in the load order,
// or overwriting it), or nullptr when every one is the plugin's.
const char* FindForeignShader();

// Creates each of them on the game's IDirect3DDevice9 and returns the first one the driver rejects, or nullptr. Logs
// every rejection.
const char* FindRejectedShader(void* device);

} // namespace lighting
