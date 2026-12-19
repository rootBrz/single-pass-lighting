// BSShaderManager::PrepareGeometry (0x00B579E0) calls the shader property's ClarifyShader once per geometry at
// load and attaches the property it returns. BSShaderPPLightingProperty::ClarifyShader (0x00B68880) returns a
// Lighting30ShaderProperty only for parallax-occlusion and hair geometry, and for alpha or decal geometry with
// bloom; all other lit geometry stays on ShadowLightShader (shader index 1), which draws a pass per group of up
// to three lights plus separate ambient and specular passes. The hook converts that geometry too, built the way
// stock builds one.
#include "lighting/single_pass.hpp"

#include "game/shaders.hpp"
#include "lighting/switch.hpp"
#include "support/log.hpp"

namespace lighting {

namespace {

// Not converted: other property classes and shader indices, GPUs without 3.0 lighting, terrain and object LOD
// (object LOD meshes break on Lighting30: mountains turn black and white), the other stock-only flag, and
// alpha-blended geometry (stock converts those only with bloom).
bool ShouldConvert(void* property, void* geometry, int allow30Shaders) {
    // gOptimize = 0 loads new geometry with stock lighting; loaded geometry keeps its shader, since its vertex
    // buffer is packed for that shader's declaration.
    if (!gOptimize || !geometry || !allow30Shaders)
        return false;
    if (!game::IsPPLightingProperty(property) || !game::Supports30Lighting() ||
        game::ShaderIndex(property) != game::kShadowLightShader)
        return false;
    if (game::IsLod(property) || game::HasStockOnlyFlag(property))
        return false;
    return !game::IsAlphaBlended(geometry);
}

void* __fastcall ClarifyShader(void* property, void*, void* geometry, int forceShader, int allow30Shaders) {
    const uint32_t markBefore = game::KeptOnStockMark(property);
    void* result = game::StockClarifyShader(property, geometry, forceShader, allow30Shaders);
    if (result || !ShouldConvert(property, geometry, allow30Shaders))
        return result;
    void* memory = game::AllocateLighting30Property();
    if (!memory)
        return result;
    // Decals are converted too: left on ShadowLightShader they are lit differently from the converted surface
    // under them, and each decal shows as a block. Stock marks the decals and alpha geometry it keeps; its own
    // Lighting30 path for them (bloom on) returns before that, so undo the mark.
    game::SetKeptOnStockMark(property, markBefore);
    return game::ConstructLighting30Property(memory, property);
}

void __fastcall EnablePackets(void* shader, void*, uint32_t pass) {
    game::EnableBoundPassPackets(shader, pass);
}

void __fastcall InitConstantMaps(void* shader, void*) {
    Log(game::AddEyePositionPacket() ? "Single-pass lighting: eye pass position packet added\n"
                                     : "Single-pass lighting: eye pass constant flags not stock, left alone\n");
    game::StockInitConstantMaps(shader);
}

// Per-pass constants stock leaves unset. The eye environment map pass wants the camera in camera-relative world
// space (stock puts it in the geometry's model space); the actor shadow receivers read pixel c8, which nothing sets.
void __stdcall UpdateTransformedPosition(game::ShaderMatrix matrix, void* geometry) {
    game::StockUpdateTransformedPosition(matrix, geometry);
    const uint32_t pass = game::CurrentPassType();
    if (pass == game::kEyeEnvMapPass)
        game::SetEyeEnvMapPosition();
    else if (pass >= game::kFirstShadowReceiverPass && pass <= game::kLastShadowReceiverPass)
        game::ClearShadowReceiverAlphaSwitch();
}

} // namespace

bool InstallSinglePass() {
    // Stock drew few Lighting30 geometries, so pixel c3 mostly still held the last Lighting30 value. Converted
    // geometry draws between ShadowLightShader and other shaders, which use c3 for a light colour: left in place,
    // its fog weights darken surfaces and its alpha values cut holes, varying with draw order (view angle).
    if (!game::PatchMaterialAlphaUpload()) {
        Log("Skipped single-pass lighting: Lighting30 c3 upload code already changed\n");
        return false;
    }
    // Converted opaque geometry can carry a destination blend that stock reads as a fog mode, whitening or
    // blackening it with fog (MobileHomeASNV: flags 0x1242).
    if (!game::PatchFogModeGate()) {
        Log("Skipped single-pass lighting: Lighting30 fog mode code already changed\n");
        return false;
    }
    // Converted skinned meshes with vertex colours turn black out of specular range (MisterHandy:0); the same
    // declaration mistakes in the shadow passes.
    if (!game::PatchSkinnedColorDeclaration()) {
        Log("Skipped single-pass lighting: Lighting30 skinned vertex colour declaration code already changed\n");
        return false;
    }
    if (!game::PatchShadowCasterColorTest()) {
        Log("Skipped single-pass lighting: Lighting30 shadow caster colour test already changed\n");
        return false;
    }
    // Converted eyes reflected a point light at the HDR sun scale.
    if (!game::HookLight0Setup()) {
        Log("Skipped single-pass lighting: Lighting30 light 0 setup call already changed\n");
        return false;
    }
    // Cloaked actors (Stealth Boy) draw through Lighting30's refraction passes once converted.
    if (!game::HookL30EnablePackets(EnablePackets)) {
        Log("Skipped single-pass lighting: Lighting30 UpdateShaderDirtyFlags entry already changed\n");
        return false;
    }
    if (!game::HookL30InitConstantMaps(InitConstantMaps)) {
        Log("Skipped single-pass lighting: Lighting30 constant map call already changed\n");
        return false;
    }
    if (!game::HookL30UpdateTransformedPosition(UpdateTransformedPosition)) {
        Log("Skipped single-pass lighting: Lighting30 eye position call already changed\n");
        return false;
    }
    if (!game::HookClarifyShader(ClarifyShader)) {
        Log("Skipped single-pass lighting: ClarifyShader entry already changed\n");
        return false;
    }
    Log("Single-pass lighting: BSShaderPPLightingProperty::ClarifyShader hooked\n");
    return true;
}

} // namespace lighting
