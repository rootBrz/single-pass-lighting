// On each refresh Lighting30 GetRenderPasses also runs SortShadowSceneLights (0x00B70390): an O(n^2) sort of the
// property's light list calling ShadowSceneLight::GetLuminanceToBound in its inner loop (3.7% of the main thread
// in the Thorn while 1.4 refreshed every call). Its order only decides which lights a pass drops; a list that fits
// in a pass (default light + 19) loses none, so its sort is skipped. Passes whose shader reads fewer lights are
// ordered by pass_lights.cpp instead.
#include "lighting/sort_skip.hpp"

#include "game/scene.hpp"
#include "game/shaders.hpp"
#include "lighting/light_cap.hpp"
#include "lighting/switch.hpp"
#include "support/log.hpp"

namespace lighting {

namespace {

void __fastcall SortLights(void* property, void*, void* bound) {
    if (gOptimize) {
        uint32_t count = 0;
        for (const uint8_t* node = game::PropertyLightList(property); node && count < kMaxLights;
             node = game::NextNode(node))
            ++count;
        if (count < kMaxLights)
            return;
    }
    game::StockSortLights(property, bound);
}

} // namespace

bool InstallSortSkip() {
    if (!game::HookL30SortLights(SortLights)) {
        Log("Skipped light list sort call: code already changed\n");
        return false;
    }
    Log("Single-pass lighting: light list sort skipped when all lights fit a pass\n");
    return true;
}

} // namespace lighting
