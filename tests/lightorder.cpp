// Checks lightorder::Order with fake ShadowSceneLight / NiPointLight objects (32-bit layout).
// Build and run: tests/lightorder.sh
#include "lighting/lightorder.hpp"

#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <initializer_list>

struct Node {
    Node* next;
    void* prev;
    void* item;
};

struct FakeLight {
    alignas(4) uint8_t ssl[0x120] = {};
    alignas(4) uint8_t light[0x100] = {};
    FakeLight(float x, float dimmer, float radius) { Set(x, dimmer, radius); }
    void Set(float x, float dimmer, float radius) {
        uint8_t* p = light;
        memcpy(ssl + 0xF8, &p, 4);
        const float v[] = {x, 0, 0};
        memcpy(light + 0x8C, v, 12);
        memcpy(light + 0xC4, &dimmer, 4);
        const float diffuse[] = {1, 1, 1};
        memcpy(light + 0xD4, diffuse, 12);
        memcpy(light + 0xE0, &radius, 4);
    }
};

int main() {
    static_assert(sizeof(void*) == 4, "32-bit layout");
    const float bound[] = {0, 0, 0, 10};
    FakeLight def(0, 1, 100), far(500, 1, 100), weak(20, 0.1f, 100), strong(20, 2, 100), mid(60, 1, 100),
        pip(5, 0.55f, 990), none(0, 0, 0);
    uint8_t* lights[] = {def.ssl, far.ssl, weak.ssl, none.ssl, mid.ssl, pip.ssl, strong.ssl};
    lightorder::Order(lights, 7, bound);
    assert(lights[0] == def.ssl); // default light stays first
    // Dimmer does not rank: weak and strong tie and keep their input order. pip reaches the bound; mid is further.
    assert(lights[1] == pip.ssl && lights[2] == weak.ssl && lights[3] == strong.ssl && lights[4] == mid.ssl);
    // far (out of range) and none (radius 0) both score 0; stable order keeps far first.
    assert(lights[5] == far.ssl && lights[6] == none.ssl);

    // A flickering light (dimmer changing each frame) keeps its rank; a switched-off one (dimmer 0) scores 0.
    FakeLight flick(20, 1, 100);
    const float on = lightorder::Score(flick.ssl, bound);
    for (float dimmer : {0.3f, 0.6f, 1.0f, 1.7f}) {
        flick.Set(20, dimmer, 100);
        assert(lightorder::Score(flick.ssl, bound) == on);
    }
    flick.Set(20, 0, 100);
    assert(lightorder::Score(flick.ssl, bound) == 0.0f);

    uint8_t* few[] = {def.ssl, far.ssl, strong.ssl};
    lightorder::Order(few, 3, bound); // fits the shader: unchanged
    assert(few[1] == far.ssl && few[2] == strong.ssl);

    // Random lists: a permutation of the input, default light first, scores descending.
    srand(1);
    static FakeLight* pool[64];
    for (auto& l : pool)
        l = new FakeLight(float(rand() % 400), float(rand() % 100) / 50, float(rand() % 300));
    for (int t = 0; t < 10000; ++t) {
        uint8_t* list[40];
        const uint32_t n = 1 + rand() % 40;
        for (uint32_t i = 0; i < n; ++i)
            list[i] = pool[rand() % 64]->ssl;
        uint8_t* before[40];
        memcpy(before, list, sizeof(list));
        lightorder::Order(list, n, bound);
        assert(list[0] == before[0]);
        for (uint32_t i = 0; i < n; ++i) {
            int a = 0, b = 0;
            for (uint32_t j = 0; j < n; ++j)
                a += before[j] == before[i], b += list[j] == before[i];
            assert(a == b);
        }
        if (n > lightorder::kShaderLights)
            for (uint32_t i = 2; i < n; ++i)
                assert(lightorder::Score(list[i - 1], bound) >= lightorder::Score(list[i], bound));
    }
    // Nearest: the lowest gap in light radii, brightness ignored; culled lights skipped, an empty item ends the
    // list, null if none is active. The offset moves every light.
    FakeLight bright(70, 50, 100), lamp(30, 0.1f, 100), culled(10, 5, 100), hidden(10, 5, 100), after(0, 1, 100);
    const uint16_t frustumCulled = 0xFF;
    memcpy(culled.ssl + 0x110, &frustumCulled, 2);
    hidden.light[0x30] = 1;
    // Gaps: bright (70 - 10) / 100 = 0.6, lamp (30 - 10) / 100 = 0.2, far 4.9.
    Node chain[6] = {{&chain[1], nullptr, bright.ssl}, {&chain[2], nullptr, lamp.ssl},
                     {&chain[3], nullptr, culled.ssl}, {&chain[4], nullptr, hidden.ssl},
                     {&chain[5], nullptr, nullptr},    {nullptr, nullptr, after.ssl}};
    const auto* head = reinterpret_cast<const uint8_t*>(chain);
    const float zero[] = {0, 0, 0}, shift[] = {-60, 0, 0};
    assert(lightorder::Nearest(head, bound, zero) == lamp.ssl);
    assert(lightorder::Nearest(head, bound, shift) == bright.ssl); // bright at 10, lamp at -30
    Node off[2] = {{&off[1], nullptr, culled.ssl}, {nullptr, nullptr, far.ssl}};
    assert(lightorder::Nearest(reinterpret_cast<const uint8_t*>(off), bound, zero) == far.ssl);
    assert(!lightorder::Nearest(reinterpret_cast<const uint8_t*>(chain + 2), bound, zero));
    assert(!lightorder::Nearest(nullptr, bound, zero));
    puts("lightorder: PASS");
    return 0;
}
