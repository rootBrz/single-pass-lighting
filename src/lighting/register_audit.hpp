// Register audit, only in a debug build. While on (F4), every draw checks each constant register the bound vertex and
// pixel shader read: one nothing uploaded for this draw and that was never written, or last written for a draw of
// another pass, is logged once per pass, shader and register ("AUDIT ..."). Stock runs the same check, so a line that
// only single-pass lighting produces is a pass that reads constants nothing uploads for it.
// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#ifdef SPL_DEBUG

#include <cstdint>

struct IDirect3DDevice9;
struct IDirect3DPixelShader9;
struct IDirect3DVertexShader9;

namespace lighting {

void AuditInstall(void** deviceVtable); // hooks the constant setters (vtable slots 94, 109)
bool AuditToggle();                     // returns whether the audit is now on
bool AuditOn();
// Called before each draw with the pass type and geometry name being drawn; lighting30: its shaders are the 3.0
// Lighting30 ones.
void AuditDraw(uint16_t passType, const char* geometry, bool lighting30, IDirect3DVertexShader9* vs,
               IDirect3DPixelShader9* ps);

} // namespace lighting

#endif
