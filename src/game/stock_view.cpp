// A Lighting30ShaderProperty is a BSShaderPPLightingProperty with other virtual functions, and the plugin builds one
// from the geometry's own BSShaderPPLightingProperty. Giving it that class's functions, type and shader index, and the
// geometry the other shader, makes the engine light it as stock does.
// Its vertex buffer stays packed for Lighting30: ShadowLightShader's layout is the same, except that it always has a
// vertex colour. lighting/vertex_layout.hpp covers buffers without one.
// SPDX-License-Identifier: GPL-3.0-only
#ifdef SPL_DEBUG

#include "game/stock_view.hpp"

#include <windows.h>

#include "game/addresses.hpp"
#include "game/memory.hpp"
#include "game/scene.hpp"
#include "game/shaders.hpp"
#include "support/log.hpp"

namespace game {

namespace {

constexpr int kVtableSize = 71; // slots of both property classes
constexpr uint32_t kPPLightingType = 8;
constexpr uint32_t kLighting30Type = 12;
constexpr uint32_t kLighting30Shader = 0x1D;

// BSShaderPPLightingProperty's functions with Lighting30ShaderProperty's destructor, which frees the larger object. A
// table of its own, so that switched properties can be told from stock ones.
void* gStockVtable[kVtableSize];

template <typename T> void Write(uint8_t* base, uint32_t offset, T value) { memcpy(base + offset, &value, sizeof(T)); }

void* Shader(uint32_t index) { return reinterpret_cast<void*(__cdecl*)(uint32_t)>(addr::kGetShader)(index); }

// The next use rebuilds every pass: the cached ones have the other shader's pass types.
void DropPasses(uint8_t* property) {
    InvalidatePasses(property);
    for (uint32_t array = 0x3C; array <= 0x54; array += 4) // one per render mode: +0x10 passes in use
        if (auto* passes = Read<uint8_t*>(property, array))
            Write<uint32_t>(passes, 0x10, 0);
    if (void* depthPass = Read<void*>(property, 0x100)) { // freed as the property's destructor does
        reinterpret_cast<void(__thiscall*)(void*)>(addr::kClearRenderPass)(depthPass);
        reinterpret_cast<void(__thiscall*)(void*, void*)>(addr::kPoolFree)(reinterpret_cast<void*>(addr::kShaderPool),
                                                                         depthPass);
        Write<void*>(property, 0x100, nullptr);
    }
}

// shortcut: geometry with flag 19 keeps the environment map scale of 1 Lighting30 gave it at load, save the old value
// in the ClarifyShader hook if such a mesh ever has to be compared.
void SwitchProperty(uint8_t* property, bool stock) {
    DropPasses(property);
    Write(property, 0, stock ? reinterpret_cast<uintptr_t>(gStockVtable) : addr::kLighting30Vtable);
    Write(property, 0x1C, stock ? kPPLightingType : kLighting30Type);
    Write(property, 0x58, stock ? kShadowLightShader : kLighting30Shader);
    // Stock marks the decals it keeps on ShadowLightShader; the conversion undid that.
    const bool decal = Read<uint32_t>(property, 0x20) & 0x0C000000;
    SetKeptOnStockMark(property, stock && decal ? 0x20 : 0);
}

void SwitchGeometry(uint8_t* geometry, bool stock) {
    uint8_t* property = GeometryShaderProperty(geometry);
    if (!property)
        return;
    const auto stockVtable = reinterpret_cast<uintptr_t>(gStockVtable);
    const uintptr_t vtable = Read<uintptr_t>(property, 0);
    if (vtable != stockVtable && vtable != addr::kLighting30Vtable)
        return;
    bool isStock = vtable == stockVtable;
    if (stock != isStock && (isStock || StockDrawsMultiPass(property, geometry))) {
        SwitchProperty(property, stock);
        isStock = stock;
    }
    // Apart from the property, which several geometries can share.
    void* shader = Shader(isStock ? kShadowLightShader : kLighting30Shader);
    if (!shader || Read<void*>(geometry, 0xC0) == shader)
        return;
    Write(geometry, 0xC0, shader);
    // Changing vertex data (+0xE: consistency in bits 12-14, 4 is static; dirty parts in bits 0-11) is packed again
    // for the shader that draws it, but only its dirty parts: mark all but the indices (0x30).
    auto* data = Read<uint8_t*>(geometry, 0xB8);
    if (data && Read<void*>(data, 0x2C)) {
        const uint16_t flags = Read<uint16_t>(data, 0xE);
        if ((flags & 0x7000) != 0x4000)
            Write<uint16_t>(data, 0xE, flags | 0xFCF);
    }
}

// NiObject's casts, null for another class.
uint8_t* Cast(uint8_t* object, int slot) {
    return Read<uint8_t*(__thiscall**)(void*)>(object, 0)[slot](object);
}

template <typename Visit> void Walk(uint8_t* object, Visit visit) {
    if (!object)
        return;
    if (uint8_t* node = Cast(object, 3)) { // IsNiNode; children array at +0x9C
        auto* const* children = PassArrayData(node + 0x9C);
        for (uint16_t i = 0; i < PassArraySize(node + 0x9C); ++i)
            Walk(children[i], visit);
    } else if (uint8_t* geometry = Cast(object, 6)) { // IsGeometry
        visit(geometry);
    }
}

bool ListsGeometry(const uint8_t* light, const uint8_t* geometry) {
    for (const uint8_t* node = LightGeometryList(light); node; node = NextNode(node))
        if (NodeItem(node) == geometry)
            return true;
    return false;
}

void CheckLights(const uint8_t* geometry) {
    const uint8_t* property = GeometryShaderProperty(geometry);
    if (!property || !IsLightingProperty(property))
        return;
    static struct { const void* property; const void* light; } logged[64];
    static int count;
    for (const uint8_t* node = PropertyLightList(property); node && count < 64; node = NextNode(node)) {
        const auto* light = NodeItem(node);
        if (!light)
            continue;
        const bool alive = !IsBadReadPtr(light, 0x250) && Read<uintptr_t>(light, 0) == addr::kSceneLightVtable;
        if (alive && ListsGeometry(light, geometry))
            continue;
        bool known = false;
        for (int i = 0; i < count; ++i)
            known |= logged[i].property == property && logged[i].light == light;
        if (known)
            continue;
        logged[count++] = {property, light};
        const char* name = GeometryName(geometry);
        Log("LIGHT LINK %s: light %X, geometry %X %s, property %X vtable %X references %u flags %X %X, time %u\n",
            alive ? "one-sided" : "freed", reinterpret_cast<uintptr_t>(light), reinterpret_cast<uintptr_t>(geometry),
            name ? name : "", reinterpret_cast<uintptr_t>(property), Read<uint32_t>(property, 0),
            Read<uint32_t>(property, 4), Read<uint32_t>(property, 0x20), Read<uint32_t>(property, 0x24),
            GetTickCount());
    }
}

} // namespace

void ShowStockLighting(bool stock) {
    if (!gStockVtable[0]) {
        memcpy(gStockVtable, reinterpret_cast<const void*>(addr::kPPLightingVtable), sizeof(gStockVtable));
        gStockVtable[0] = ReadAt<void*>(addr::kLighting30Vtable);
    }
    const auto visit = [stock](uint8_t* geometry) { SwitchGeometry(geometry, stock); };
    Walk(ReadAt<uint8_t*>(addr::kShadowSceneNode), visit);
    if (const auto* player = ReadAt<const uint8_t*>(addr::kPlayer))
        Walk(Read<uint8_t*>(player, 0x694), visit); // first-person model
}

void LogBrokenLightLinks() {
    const auto* player = ReadAt<const uint8_t*>(addr::kPlayer);
    if (!player)
        return;
    const auto visit = [](uint8_t* geometry) { CheckLights(geometry); };
    Walk(Read<uint8_t*>(player, 0x694), visit);
    if (const auto* loaded = Read<const uint8_t*>(player, 0x64)) // loaded reference data: +0x14 the root node
        Walk(Read<uint8_t*>(loaded, 0x14), visit);
}

} // namespace game

#endif // SPL_DEBUG
