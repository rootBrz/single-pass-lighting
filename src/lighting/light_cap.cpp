// Lighting30Shader's constructor caps a pass at 5 lights (default light + 4) for every shipped shader package; the
// exe's own default, and the room in its light constants (c20-c60), is 20. The shipped single-pass pixel shaders
// are ps_2_x and read 3 point lights; shaders/lighting30.hlsl rebuilds four of them as ps_3_0 that
// read up to 19, 17 with specular (installed to Data\Shaders\Loose for Shader Loader). The other passes' shaders ignore the
// extra lights, so pass_lights.cpp orders their strongest first.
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

// Only the passes whose pixel shader is a rebuilt one read more: SM3000/10 19 point lights, SM3001/11 17. The others keep a
// shipped shader that reads 3 (SM3002/03/04/06/08/09 are only converted to ps_3_0; SM3012-SM3023 are not replaced).
// Possible gain: rebuilding those too (parallax, FaceGen, then SM3012-SM3023 once known)
// would keep every light on those meshes, and remove the main-pass ordering and lightorder's score; the eye pass
// still needs stock's first light. Check first that their passes' vertex shaders are vs_3_0 (Direct3D refuses
// vs_2_x with ps_3_0) and that their light constants are uploaded past c28. No runtime patch can do it: the light
// count is fixed in the shader's bytecode, and extra additive passes would add ambient, default light and fog twice.
// Pass -> pixel shader from Lighting30Shader::PresetStages (pass 0x17F + n is row n, rows 0x00C07D0F-0x00C08A11).
uint32_t ShaderLights(uint16_t passType) {
    switch (passType) {
    case 0x17F: case 0x180: case 0x188: case 0x189: // SM3000
    case 0x186: case 0x187: case 0x18C: case 0x18D: // SM3010
        return gShaderLights;
    case 0x18E: case 0x18F: case 0x197: case 0x198: // SM3001
    case 0x195: case 0x196: case 0x19B: case 0x19C: // SM3011
        return gShaderLights < kSpecularLights ? gShaderLights : kSpecularLights;
    default:
        return lightorder::kShaderLights;
    }
}

} // namespace lighting
