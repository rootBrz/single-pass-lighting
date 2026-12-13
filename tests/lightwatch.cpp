// Checks lightwatch::Watcher with fake ShadowSceneLight / NiLight / geometry / property objects (32-bit layout).
// Build and run: tests/lightwatch.sh
#include "lighting/lightwatch.hpp"

#include <cassert>
#include <cstdio>

struct Node {
    Node* next;
    void* prev;
    void* item;
};

struct Property {
    alignas(4) uint8_t bytes[0x80] = {};
    explicit Property(uint32_t type) { memcpy(bytes + 0x1C, &type, 4); }
    bool flagged() const { return bytes[0x74] != 0; }
    void clear() { bytes[0x74] = 0; }
};

struct Geometry {
    alignas(4) uint8_t bytes[0xB0] = {};
    explicit Geometry(Property* p) { memcpy(bytes + 0xA8, &p, 4); }
};

struct Light {
    alignas(4) uint8_t ssl[0x120] = {};
    alignas(4) uint8_t niLight[0x40] = {};
    Node geometryNodes[2] = {};
    Light(Geometry* a, Geometry* b) {
        uint8_t* p = niLight;
        memcpy(ssl + 0xF8, &p, 4);
        geometryNodes[0] = {b ? &geometryNodes[1] : nullptr, nullptr, a};
        geometryNodes[1] = {nullptr, nullptr, b};
        Node* head = &geometryNodes[0];
        memcpy(ssl + 0xE0, &head, 4);
    }
    void cull(uint16_t v) { memcpy(ssl + 0x110, &v, 2); }
};

int main() {
    static_assert(sizeof(void*) == 4, "32-bit layout");
    Property wall(1), floor(12), other(13); // type 13 is not a lighting property: never flagged
    Geometry gWall(&wall), gFloor(&floor), gOther(&other);
    Light a(&gWall, &gOther), b(&gFloor, nullptr);
    Node list[2] = {{&list[1], nullptr, a.ssl}, {nullptr, nullptr, b.ssl}};
    auto clearAll = [&] { wall.clear(); floor.clear(); other.clear(); };

    lightwatch::Watcher w;
    assert(w.Scan(reinterpret_cast<uint8_t*>(list)) == 2); // first scan: every light is new
    assert(wall.flagged() && floor.flagged() && !other.flagged());

    clearAll();
    assert(w.Scan(reinterpret_cast<uint8_t*>(list)) == 0); // nothing changed
    assert(!wall.flagged() && !floor.flagged());

    a.ssl[0xEC] = 1; // a becomes a shadow caster: the engine does not flag this itself
    assert(w.Scan(reinterpret_cast<uint8_t*>(list)) == 1);
    assert(wall.flagged() && !floor.flagged());

    clearAll();
    b.niLight[0x30] |= 1; // b's NiLight is culled by the application
    assert(w.Scan(reinterpret_cast<uint8_t*>(list)) == 1);
    assert(!wall.flagged() && floor.flagged());

    clearAll();
    a.cull(0xFF); // frustum culled
    assert(w.Scan(reinterpret_cast<uint8_t*>(list)) == 1 && wall.flagged());

    clearAll();
    a.cull(3); // back from 0xFF: a change
    assert(w.Scan(reinterpret_cast<uint8_t*>(list)) == 1);
    clearAll();
    a.cull(5); // every mask other than 0xFF is active: no change
    assert(w.Scan(reinterpret_cast<uint8_t*>(list)) == 0 && !wall.flagged());

    // Order change and removal: b moves first, a leaves the list; nothing changed for b.
    Node reordered[1] = {{nullptr, nullptr, b.ssl}};
    assert(w.Scan(reinterpret_cast<uint8_t*>(reordered)) == 0);
    assert(w.Scan(reinterpret_cast<uint8_t*>(list)) == 1); // a returns: new again
    assert(w.Scan(nullptr) == 0);

    std::puts("lightwatch: PASS");
    return 0;
}
