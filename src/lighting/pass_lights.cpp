// Lighting30ShaderProperty::GetRenderPasses refreshes a cached pass's lights only when the property's refresh flag
// is set. The engine misses some changes to which lights are active, and a pass then keeps an outdated light set:
// neighbouring meshes light differently and lit walls break into blocks. lightwatch.hpp sets the flag for those
// changes, scanning the scene's lights once per frame at the first call (renderer frame counter).
// Each main pass with more lights than its shaders read gets its strongest lights first (lightorder.hpp), so the
// lights a shader drops are the weakest; the eye environment map pass reflects the light stock's sort puts first.
// Each shadow pass gets its own actor's shadow light (shadowlights.hpp).
#include "lighting/pass_lights.hpp"

#include "game/renderer.hpp"
#include "game/scene.hpp"
#include "game/shaders.hpp"
#include "lighting/light_cap.hpp"
#include "lighting/lightorder.hpp"
#include "lighting/lightwatch.hpp"
#include "lighting/shadowlights.hpp"
#include "lighting/switch.hpp"
#include "support/log.hpp"

namespace lighting {

namespace {

lightwatch::Watcher gLightWatcher;
uint32_t gWatchedFrame = ~0u;

void WatchLights() {
    uint32_t frame;
    const uint8_t* lights;
    if (!game::FrameAndSceneLights(frame, lights) || frame == gWatchedFrame)
        return;
    gWatchedFrame = frame;
    gLightWatcher.Scan(lights);
}

void OrderPassLights(const uint8_t* passArray, const uint8_t* lightList) {
    const float* offset = game::SceneLightOffset();
    uint8_t* const* data = game::PassArrayData(passArray);
    const uint16_t size = game::PassArraySize(passArray);
    for (uint16_t i = 0; data && i < size; ++i) {
        const uint8_t* pass = data[i];
        if (!pass)
            continue;
        const uint16_t type = game::PassType(pass);
        const bool eye = type == game::kEyeEnvMapPass && game::PassLightCount(pass) == 1;
        if (!eye && game::PassLightCount(pass) <= ShaderLights(type))
            continue;
        const uint8_t* geometry = game::PassGeometry(pass);
        uint8_t** lights = game::PassLights(pass);
        const float* bound = geometry ? game::GeometryWorldBound(geometry) : nullptr;
        if (!lights || !bound)
            continue;
        if (eye) {
            if (uint8_t* nearest = offset ? lightorder::Nearest(lightList, bound, offset) : nullptr)
                lights[0] = nearest;
        } else if (game::IsMainPass(type)) {
            lightorder::Order(lights, game::PassLightCount(pass), bound);
        }
    }
}

void* __fastcall L30GetRenderPasses(void* property, void*, void* geometry, int enabledPasses, void* count,
                                    int renderMode, void* accumulator, int update) {
    SyncLightCap();
    if (gOptimize)
        WatchLights();
    void* passes =
        game::StockL30GetRenderPasses(property, geometry, enabledPasses, count, renderMode, accumulator, update);
    if (gOptimize && passes) {
        OrderPassLights(static_cast<const uint8_t*>(passes), game::PropertyLightList(property));
        if (!shadowlights::Assign(static_cast<const uint8_t*>(passes), game::PropertyLightList(property)))
            game::InvalidatePasses(static_cast<uint8_t*>(property));
    }
    return passes;
}

} // namespace

bool InstallPassLights() {
    if (!game::HookL30GetRenderPasses(L30GetRenderPasses)) {
        Log("Skipped Lighting30ShaderProperty::GetRenderPasses: entry already changed\n");
        return false;
    }
    Log("Single-pass lighting: Lighting30 pass lights refreshed on light changes\n");
    return true;
}

} // namespace lighting
