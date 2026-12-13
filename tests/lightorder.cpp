// Checks lightorder::Order with fake ShadowSceneLight / NiPointLight objects (32-bit layout).
// Build and run: tests/lightorder.sh
#include "lighting/lightorder.hpp"

#include <cassert>
#include <cstdio>
#include <cstdlib>

struct FakeLight {
    alignas(4) uint8_t ssl[0x100] = {};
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
    assert(lights[1] == strong.ssl && lights[2] == mid.ssl && lights[3] == pip.ssl && lights[4] == weak.ssl);
    // far (out of range) and none (radius 0) both score 0; stable order keeps far first.
    assert(lights[5] == far.ssl && lights[6] == none.ssl);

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
    puts("lightorder: PASS");
    return 0;
}
