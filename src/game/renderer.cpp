#include "game/renderer.hpp"

#include "game/addresses.hpp"
#include "game/memory.hpp"

namespace game {

bool FrameAndSceneLights(uint32_t& frame, const uint8_t*& lights) {
    const auto* renderer = ReadAt<const uint8_t*>(addr::kRenderer);
    const auto* scene = ReadAt<const uint8_t*>(addr::kShadowSceneNode);
    if (!renderer || !scene)
        return false;
    frame = Read<uint32_t>(renderer, 0x204);
    lights = Read<const uint8_t*>(scene, 0xB4);
    return true;
}

GraphicsSettings ReadGraphicsSettings() {
    return {ReadAt<uint32_t>(addr::kScreenWidth),     ReadAt<uint32_t>(addr::kScreenHeight),
            ReadAt<uint32_t>(addr::kFrameBufferMode), ReadAt<bool>(addr::kTransparencyMsaa),
            ReadAt<bool>(addr::kHdr),                 ReadAt<bool>(addr::kBloom),
            reinterpret_cast<int(__cdecl*)()>(addr::kShaderPackage)()};
}

void* D3DDevice() {
    const auto* renderer = ReadAt<const uint8_t*>(addr::kRenderer);
    return renderer ? Read<void*>(renderer, 0x288) : nullptr;
}

const uint8_t* CurrentPass() {
    return ReadAt<const uint8_t*>(addr::kCurrentPass);
}

const float* EyePosition() {
    return reinterpret_cast<const float*>(addr::kEyePosition);
}

const float* SceneLightOffset() {
    const auto* scene = ReadAt<const uint8_t*>(addr::kShadowSceneNode);
    return scene ? reinterpret_cast<const float*>(scene + 0x1E4) : nullptr;
}

} // namespace game
