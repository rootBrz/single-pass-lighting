// Loaded NVSE plugins.
// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <cstdint>

// The file name of the DLL that holds address, or false outside any DLL.
bool ModuleNameAt(uintptr_t address, char* name, uint32_t size);

// Whether the DLL (or, outside any DLL, the allocated memory) that holds code keeps target's address or calls or jumps
// to it: a detour that calls on to the function it replaced does. It may keep the address and never use it.
bool RefersTo(uintptr_t code, uintptr_t target);

// The first loaded DLL from an NVSE plugins folder, other than this one, whose image contains text; copies its file
// name. False when none does.
bool FindPluginContaining(const char* text, char* name, uint32_t size);
