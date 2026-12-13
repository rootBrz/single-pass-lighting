// Checks shadowlights::Assign with fake ShadowSceneLight / NiLight / pass objects (32-bit layout).
// Build and run: tests/shadowlights.sh
#include "lighting/shadowlights.hpp"

#include <cassert>
#include <cstdio>

struct Node {
    Node* next;
    void* prev;
    void* item;
};

struct Light {
    alignas(4) uint8_t ssl[0x120] = {};
    alignas(4) uint8_t niLight[0x40] = {};
    explicit Light(uint8_t castsShadow) {
        uint8_t* p = niLight;
        memcpy(ssl + 0xF8, &p, 4);
        ssl[0xEC] = castsShadow;
    }
    void cull(uint16_t v) { memcpy(ssl + 0x110, &v, 2); }
};

struct Pass {
    alignas(4) uint8_t bytes[0x10] = {};
    uint8_t* lights[1] = {};
    Pass(uint16_t type, uint8_t count) {
        memcpy(bytes + 4, &type, 2);
        bytes[9] = count;
        uint8_t** p = lights;
        memcpy(bytes + 0xC, &p, 4);
    }
};

struct PassArray {
    alignas(4) uint8_t bytes[0x10] = {};
    uint8_t* data[4] = {};
    PassArray(Pass* const* passes, uint16_t n) {
        for (uint16_t i = 0; i < n; ++i)
            data[i] = passes[i]->bytes;
        uint8_t** p = data;
        memcpy(bytes + 4, &p, 4);
        memcpy(bytes + 0xA, &n, 2);
    }
};

int main() {
    static_assert(sizeof(void*) == 4, "32-bit layout");
    Light lamp(0), actorA(1), actorB(1), culled(1);
    culled.cull(0xFF);
    // List order: lamp (no shadow), A, culled shadow light, B.
    Node list[4] = {{&list[1], nullptr, lamp.ssl}, {&list[2], nullptr, actorA.ssl},
                    {&list[3], nullptr, culled.ssl}, {nullptr, nullptr, actorB.ssl}};
    const uint8_t* head = reinterpret_cast<const uint8_t*>(list);

    // The refresh left both shadow passes with A; each gets its own light, in list order. The main pass is untouched.
    Pass main(0x180, 1), s1(0x1C4, 1), s2(0x1C6, 1);
    main.lights[0] = lamp.ssl;
    s1.lights[0] = s2.lights[0] = actorA.ssl;
    Pass* two[] = {&main, &s1, &s2};
    PassArray passes(two, 3);
    assert(shadowlights::Assign(passes.bytes, head));
    assert(s1.lights[0] == actorA.ssl && s2.lights[0] == actorB.ssl && main.lights[0] == lamp.ssl);

    // B leaves (its NiLight culled): two passes, one light, so a rebuild is needed.
    actorB.niLight[0x30] = 1;
    assert(!shadowlights::Assign(passes.bytes, head));
    actorB.niLight[0x30] = 0;

    // A third shadow light arrives: more lights than passes, rebuild.
    culled.cull(0);
    assert(!shadowlights::Assign(passes.bytes, head));

    // Geometry without shadow passes is left alone even when shadow lights exist.
    Pass* none[] = {&main};
    PassArray mainOnly(none, 1);
    assert(shadowlights::Assign(mainOnly.bytes, head));

    // An empty item ends the list, as the engine's iterator does.
    Node cut[3] = {{&cut[1], nullptr, actorA.ssl}, {&cut[2], nullptr, nullptr}, {nullptr, nullptr, actorB.ssl}};
    Pass* one[] = {&s1};
    PassArray single(one, 1);
    assert(shadowlights::Assign(single.bytes, reinterpret_cast<const uint8_t*>(cut)));

    puts("shadowlights: PASS");
    return 0;
}
