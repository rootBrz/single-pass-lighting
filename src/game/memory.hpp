// Reads of game objects at byte offsets, shared by the plugin and its tests.
// Copyright (C) 2026 Single Pass Lighting contributors.
// SPDX-License-Identifier: GPL-3.0-only

#pragma once

#include <cstdint>
#include <cstring>

namespace game {

// memcpy, so a field need not be aligned for T.
template <typename T> inline T Read(const void* base, uint32_t offset) {
    T value;
    memcpy(&value, static_cast<const uint8_t*>(base) + offset, sizeof(T));
    return value;
}

// A global at a fixed address.
template <typename T> inline T ReadAt(uintptr_t address) {
    return Read<T>(reinterpret_cast<const void*>(address), 0);
}

} // namespace game
