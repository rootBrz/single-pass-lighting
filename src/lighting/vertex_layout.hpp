// Vertex layouts for geometry the debug view's F8 shows with ShadowLightShader. Header-only, for tests/.
// Copyright (C) 2026 Single Pass Lighting contributors.
// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <d3d9.h>

namespace lighting {

inline UINT ElementSize(BYTE type) {
    switch (type) {
    case D3DDECLTYPE_FLOAT1: return 4;
    case D3DDECLTYPE_FLOAT2: return 8;
    case D3DDECLTYPE_FLOAT3: return 12;
    case D3DDECLTYPE_FLOAT4: return 16;
    case D3DDECLTYPE_SHORT4:
    case D3DDECLTYPE_SHORT4N:
    case D3DDECLTYPE_USHORT4N:
    case D3DDECLTYPE_FLOAT16_4: return 8;
    default: return 4;
    }
}

// Takes the vertex colour out of a layout for a buffer packed without one, stride bytes a vertex: the entries after it
// move up. False, changing nothing, unless the layout is exactly one colour larger than the buffer's vertices. The
// shader then reads no colour, as stock's buffers hold zeros for it.
inline bool DropMissingColor(D3DVERTEXELEMENT9* elements, UINT stride) {
    D3DVERTEXELEMENT9* color = nullptr;
    D3DVERTEXELEMENT9* end = elements;
    UINT size = 0;
    for (; end->Stream != 0xFF; ++end) {
        if (end->Stream != 0)
            return false;
        if (end->Usage == D3DDECLUSAGE_COLOR && !color)
            color = end;
        const UINT last = end->Offset + ElementSize(end->Type);
        size = last > size ? last : size;
    }
    if (!color || size != stride + ElementSize(color->Type))
        return false;
    const WORD offset = color->Offset;
    const WORD gap = static_cast<WORD>(ElementSize(color->Type));
    for (D3DVERTEXELEMENT9* e = color; e != end; ++e)
        *e = e[1];
    for (D3DVERTEXELEMENT9* e = elements; e->Stream != 0xFF; ++e)
        if (e->Offset > offset)
            e->Offset -= gap;
    return true;
}

} // namespace lighting
