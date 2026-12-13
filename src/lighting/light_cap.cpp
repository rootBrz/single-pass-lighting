// Lighting30Shader's constructor caps a pass at 5 lights (default light + 4) for every shipped shader package; the
// exe's own default, and the room in its light constants (c20-c60), is 20. The shipped single-pass pixel shaders
// are ps_2_x and read 3 point lights; shaders/lighting30.hlsl rebuilds the ones the game uses as ps_3_0 that
// read up to 19 (installed to Data\Shaders\Loose for Shader Loader). Stock shaders ignore the extra lights.
#include "lighting/light_cap.hpp"

#include "game/shaders.hpp"
#include "lighting/lightorder.hpp"
#include "lighting/shader_files.hpp"
#include "lighting/switch.hpp"
#include "support/log.hpp"

namespace lighting {

namespace {

bool gInstalled;
bool gRaised = true; // the cap set last
uint32_t gShaderLights = lightorder::kShaderLights;

} // namespace

bool InstallLightCap() {
    if (!game::PatchLightCap(kMaxLights)) {
        Log("Skipped light cap: code already changed\n");
        return false;
    }
    gInstalled = true;
    // Without them single-pass lighting goes off once every plugin has loaded (main.cpp).
    if (!FindForeignShader())
        gShaderLights = kMaxLights;
    Log("Single-pass lighting: up to %u lights per pass\n", kMaxLights);
    return true;
}

void SyncLightCap() {
    const bool raised = gOptimize;
    if (!gInstalled || raised == gRaised)
        return;
    gRaised = raised;
    game::SetLightCap(raised ? kMaxLights : game::kStockLightCap);
}

uint32_t ShaderLights() {
    return gShaderLights;
}

} // namespace lighting
