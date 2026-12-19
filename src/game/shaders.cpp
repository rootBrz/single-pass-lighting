#include "game/shaders.hpp"

#include <d3d9.h>

#include "game/addresses.hpp"
#include "game/memory.hpp"
#include "game/renderer.hpp"
#include "shared/SafeWrite/SafeWrite.hpp"

namespace game {

namespace {

constexpr uint32_t kLighting30Size = 0x108;

// The target of a call or jump at, or 0.
uintptr_t BranchTarget(uintptr_t at) {
    const uint8_t opcode = ReadAt<uint8_t>(at);
    return opcode == 0xE8 || opcode == 0xE9 ? at + 5 + ReadAt<int32_t>(at + 1) : 0;
}

bool IsCallTo(uintptr_t at, uintptr_t target) {
    return ReadAt<uint8_t>(at) == 0xE8 && BranchTarget(at) == target;
}

enum class PatchKind : uint8_t { kEntry, kCall, kValue };
struct Patch {
    const char* name;
    uintptr_t at;
    uintptr_t expected;
    PatchKind kind;
    bool essential;
};
Patch gPatches[16];
uint32_t gPatchCount;

void Remember(const char* name, uintptr_t at, uintptr_t expected, PatchKind kind, bool essential) {
    gPatches[gPatchCount++] = {name, at, expected, kind, essential};
}

} // namespace

bool IsPPLightingProperty(const void* property) {
    return Read<uintptr_t>(property, 0) == addr::kPPLightingVtable;
}

uint32_t ShaderIndex(const void* property) {
    return Read<uint32_t>(property, 0x58);
}

bool IsLod(const void* property) {
    return Read<uint8_t>(property, 0x24) & 0x6;
}

bool HasStockOnlyFlag(const void* property) {
    return Read<uint32_t>(property, 0x20) & 0x4000;
}

uint32_t KeptOnStockMark(const void* property) {
    return Read<uint32_t>(property, 0x20) & 0x20;
}

void SetKeptOnStockMark(void* property, uint32_t mark) {
    const uint32_t flags = (Read<uint32_t>(property, 0x20) & ~0x20u) | (mark & 0x20);
    memcpy(static_cast<uint8_t*>(property) + 0x20, &flags, 4);
}

// NiAlphaProperty is property type 0; its flags at +0x18, bit 0 = blend.
bool IsAlphaBlended(void* geometry) {
    auto getProperty = reinterpret_cast<const uint8_t*(__thiscall*)(void*, int)>(addr::kGetGeometryProperty);
    const uint8_t* alpha = getProperty(geometry, 0);
    return alpha && (Read<uint16_t>(alpha, 0x18) & 1);
}

bool Supports30Lighting() {
    return ReadAt<uint8_t>(addr::kLighting30Capable);
}

void* AllocateLighting30Property() {
    return reinterpret_cast<void*(__cdecl*)(uint32_t)>(addr::kGameAllocate)(kLighting30Size);
}

void* ConstructLighting30Property(void* memory, void* ppLightingProperty) {
    return reinterpret_cast<void*(__thiscall*)(void*, void*)>(addr::kLighting30Construct)(memory, ppLightingProperty);
}

bool HookClarifyShader(ClarifyShaderFn hook) {
    if (ReadAt<uintptr_t>(addr::kClarifyShaderEntry) != addr::kClarifyShader)
        return false;
    HookUtils::SafeWrite32(addr::kClarifyShaderEntry, reinterpret_cast<uintptr_t>(hook));
    Remember("ClarifyShader vtable entry", addr::kClarifyShaderEntry, reinterpret_cast<uintptr_t>(hook),
             PatchKind::kEntry, false);
    return true;
}

void* StockClarifyShader(void* property, void* geometry, int forceShader, int allow30Shaders) {
    return reinterpret_cast<void*(__thiscall*)(void*, void*, int, int)>(addr::kClarifyShader)(
        property, geometry, forceShader, allow30Shaders);
}

bool HookL30GetRenderPasses(GetRenderPassesFn hook) {
    if (ReadAt<uintptr_t>(addr::kL30GetRenderPassesEntry) != addr::kL30GetRenderPasses)
        return false;
    HookUtils::SafeWrite32(addr::kL30GetRenderPassesEntry, reinterpret_cast<uintptr_t>(hook));
    Remember("Lighting30 GetRenderPasses vtable entry", addr::kL30GetRenderPassesEntry,
             reinterpret_cast<uintptr_t>(hook), PatchKind::kEntry, true);
    return true;
}

void* StockL30GetRenderPasses(void* property, void* geometry, int enabledPasses, void* count, int renderMode,
                              void* accumulator, int update) {
    return reinterpret_cast<void*(__thiscall*)(void*, void*, int, void*, int, void*, int)>(addr::kL30GetRenderPasses)(
        property, geometry, enabledPasses, count, renderMode, accumulator, update);
}

bool HookL30SortLights(SortLightsFn hook) {
    if (!IsCallTo(addr::kL30SortLightsCall, addr::kSortShadowSceneLights))
        return false;
    HookUtils::WriteRelCall(addr::kL30SortLightsCall, hook);
    Remember("light list sort call", addr::kL30SortLightsCall, reinterpret_cast<uintptr_t>(hook), PatchKind::kCall, false);
    return true;
}

void StockSortLights(void* property, void* bound) {
    reinterpret_cast<void(__thiscall*)(void*, void*)>(addr::kSortShadowSceneLights)(property, bound);
}

bool HookL30EnablePackets(EnablePacketsFn hook) {
    if (ReadAt<uintptr_t>(addr::kL30EnablePacketsEntry) != addr::kL30EnablePackets)
        return false;
    HookUtils::SafeWrite32(addr::kL30EnablePacketsEntry, reinterpret_cast<uintptr_t>(hook));
    Remember("Lighting30 UpdateShaderDirtyFlags vtable entry", addr::kL30EnablePacketsEntry,
             reinterpret_cast<uintptr_t>(hook), PatchKind::kEntry, true);
    return true;
}

void EnableBoundPassPackets(void* shader, uint32_t pass) {
    const auto stock = reinterpret_cast<void(__thiscall*)(void*, uint32_t)>(addr::kL30EnablePackets);
    if (pass < 0x1CD || pass > 0x1DF) // 0x1E0 and 0x1E1 return before the rows
        return stock(shader, pass);
    const uint32_t enabled = pass >= 0x1D3 && pass <= 0x1DA ? pass - 378 : pass - 376;
    const uint32_t bound = pass <= 0x1CE ? pass - 377 : pass - 378;
    if (enabled == bound)
        return stock(shader, pass);
    auto* a = reinterpret_cast<uint32_t*>(addr::kPassPacketsA);
    auto* b = reinterpret_cast<uint32_t*>(addr::kPassPacketsB);
    const uint32_t savedA = a[enabled], savedB = b[enabled];
    a[enabled] = a[bound];
    b[enabled] = b[bound];
    stock(shader, pass);
    a[enabled] = savedA;
    b[enabled] = savedB;
}

bool HookL30InitConstantMaps(InitConstantMapsFn hook) {
    if (!IsCallTo(addr::kInitConstantMapsCall, addr::kInitConstantMaps))
        return false;
    HookUtils::WriteRelCall(addr::kInitConstantMapsCall, hook);
    Remember("Lighting30 constant map call", addr::kInitConstantMapsCall, reinterpret_cast<uintptr_t>(hook),
             PatchKind::kCall, true);
    return true;
}

void StockInitConstantMaps(void* shader) {
    reinterpret_cast<void(__thiscall*)(void*)>(addr::kInitConstantMaps)(shader);
}

bool AddEyePositionPacket() {
    constexpr uint32_t stock = 0x32082, eyePosition = 0x400; // packet 9, c40
    uint32_t& row = reinterpret_cast<uint32_t*>(addr::kPassPacketsA)[kEyeEnvMapPass - 376];
    if (row != stock && row != (stock | eyePosition))
        return false;
    row = stock | eyePosition;
    return true;
}

bool HookL30UpdateTransformedPosition(UpdateTransformedPositionFn hook) {
    if (!IsCallTo(addr::kUpdateTransformedPositionCall, addr::kUpdateTransformedPosition))
        return false;
    HookUtils::WriteRelCall(addr::kUpdateTransformedPositionCall, hook);
    Remember("Lighting30 eye position call", addr::kUpdateTransformedPositionCall, reinterpret_cast<uintptr_t>(hook),
             PatchKind::kCall, true);
    return true;
}

void StockUpdateTransformedPosition(ShaderMatrix matrix, void* geometry) {
    reinterpret_cast<UpdateTransformedPositionFn>(addr::kUpdateTransformedPosition)(matrix, geometry);
}

uint32_t CurrentPassType() {
    return ReadAt<uint32_t>(addr::kCurrentPassType);
}

void SetEyeEnvMapPosition() {
    const auto* camera = reinterpret_cast<const float*>(addr::kCameraPosition);
    const auto* origin = reinterpret_cast<const float*>(addr::kRenderOrigin);
    auto* data = reinterpret_cast<float*>(addr::kEyePositionData);
    for (int i = 0; i < 3; ++i)
        data[i] = camera[i] - origin[i];
    data[3] = 1.0f;
}

void ClearShadowReceiverAlphaSwitch() {
    if (auto* device = static_cast<IDirect3DDevice9*>(D3DDevice())) {
        static const float zero[4] = {};
        device->SetPixelShaderConstantF(8, zero, 1);
    }
}

bool PatchLightCap(uint32_t lights) {
    if (ReadAt<uint32_t>(addr::kLightCapImmediate) != kStockLightCap)
        return false;
    HookUtils::SafeWrite32(addr::kLightCapImmediate, lights);
    HookUtils::SafeWrite32(addr::kLightCap, lights);
    Remember("Lighting30 light cap", addr::kLightCapImmediate, lights, PatchKind::kValue, true);
    return true;
}

bool PatchMaterialAlphaUpload() {
    constexpr uint16_t kJnzUpload = 0x1375; // jnz +0x13, to the upload
    if (ReadAt<uint16_t>(addr::kMaterialAlphaUploadJump) != kJnzUpload)
        return false;
    HookUtils::SafeWrite8(addr::kMaterialAlphaUploadJump, 0xEB); // jmp: always upload
    Remember("Lighting30 material alpha upload", addr::kMaterialAlphaUploadJump,
             ReadAt<uintptr_t>(addr::kMaterialAlphaUploadJump), PatchKind::kValue, true);
    return true;
}

bool PatchFogModeGate() {
    // eax = alpha property, st0 = 1.0. Stock: mode = (flags >> 5) & 0xF; 0 stores st0 in c3.z, 2 in c3.w.
    constexpr uint8_t kStock[31] = {
        0x0F, 0xB7, 0x40, 0x18,             // movzx eax, word [eax+0x18]
        0xC1, 0xE8, 0x05,                   // shr eax, 5
        0x83, 0xE0, 0x0F,                   // and eax, 0xF
        0x75, 0x08,                         // jnz cmp
        0xD9, 0x15, 0x68, 0x1B, 0x20, 0x01, // fst [0x01201B68]
        0xEB, 0x0B,                         // jmp end
        0x83, 0xF8, 0x02,                   // cmp eax, 2
        0x75, 0x06,                         // jnz end
        0xD9, 0x15, 0x6C, 0x1B, 0x20, 0x01, // fst [0x01201B6C]
    };
    // The same, skipped when flags bit 0 (blend) is clear. ecx is free here (0x00BBEC85 reloads cl).
    constexpr uint8_t kGated[31] = {
        0x0F, 0xB7, 0x40, 0x18,       // movzx eax, word [eax+0x18]
        0xA8, 0x01,                   // test al, 1
        0x74, 0x17,                   // jz end
        0xC1, 0xE8, 0x05,             // shr eax, 5
        0x83, 0xE0, 0x0F,             // and eax, 0xF
        0xB9, 0x68, 0x1B, 0x20, 0x01, // mov ecx, 0x01201B68
        0x75, 0x02,                   // jnz cmp
        0xD9, 0x11,                   // fst [ecx]
        0x3C, 0x02,                   // cmp al, 2
        0x75, 0x04,                   // jnz end
        0xD9, 0x51, 0x04,             // fst [ecx+4]
        0x90,                         // nop
    };
    if (memcmp(reinterpret_cast<const void*>(addr::kMaterialAlphaFogMode), kStock, sizeof(kStock)) != 0)
        return false;
    HookUtils::SafeWriteBuf(addr::kMaterialAlphaFogMode, kGated, sizeof(kGated));
    Remember("Lighting30 fog mode gate", addr::kMaterialAlphaFogMode, ReadAt<uintptr_t>(addr::kMaterialAlphaFogMode),
             PatchKind::kValue, true);
    return true;
}

bool PatchSkinnedColorDeclaration() {
    // mov eax, [ecx+0x8C]; mov esi, [pass table entry]: the field offset is the third byte
    constexpr uint8_t kMainPass[12] = {0x8B, 0x81, 0x8C, 0x00, 0x00, 0x00, 0x8B, 0x35, 0x04, 0x0F, 0x20, 0x01};
    constexpr uint8_t kShadowPass[12] = {0x8B, 0x81, 0x8C, 0x00, 0x00, 0x00, 0x8B, 0x35, 0xFC, 0x0F, 0x20, 0x01};
    constexpr uint8_t kSkinnedColor = 0x94;
    if (memcmp(reinterpret_cast<const void*>(addr::kSkinnedColorPassDeclaration), kMainPass, sizeof(kMainPass)) != 0 ||
        memcmp(reinterpret_cast<const void*>(addr::kSkinnedColorShadowDeclaration), kShadowPass,
               sizeof(kShadowPass)) != 0)
        return false;
    constexpr uintptr_t kSites[2] = {addr::kSkinnedColorPassDeclaration, addr::kSkinnedColorShadowDeclaration};
    for (const uintptr_t at : kSites) {
        HookUtils::SafeWriteBuf(at + 2, &kSkinnedColor, 1);
        Remember("Lighting30 skinned vertex colour declaration", at, ReadAt<uintptr_t>(at), PatchKind::kValue, true);
    }
    return true;
}

namespace {

// Replaces mov edx, [ebp+0xB8]; cmp [edx+0x28], 0 (ebp the geometry, esi the property): ZF clear when the data has
// colours or flag 37 is set, which the following je reads.
__attribute__((naked)) void CasterColorTest() {
    asm("movl 0xB8(%ebp), %edx\n\t"
        "cmpl $0, 0x28(%edx)\n\t"
        "jne 1f\n\t"
        "testb $0x20, 0x24(%esi)\n"
        "1:\n\t"
        "ret");
}

// SetLight's Lighting30 branch: ShadowSceneLight +0xF4 marks a point or spot light. A null light is the default.
void __cdecl SetLight0(uint32_t index, const uint8_t* light, float fade) {
    using SetupFn = void(__cdecl*)(uint32_t, const uint8_t*, float);
    const uintptr_t setup = light && light[0xF4] ? addr::kSetPointLight3x : addr::kSetDirectionalLight3x;
    reinterpret_cast<SetupFn>(setup)(index, light, fade);
}

} // namespace

bool HookLight0Setup() {
    if (!IsCallTo(addr::kLight0Call, addr::kSetDirectionalLight3x))
        return false;
    HookUtils::WriteRelCall(addr::kLight0Call, &SetLight0);
    Remember("Lighting30 light 0 setup call", addr::kLight0Call, reinterpret_cast<uintptr_t>(&SetLight0),
             PatchKind::kCall, true);
    return true;
}

bool PatchShadowCasterColorTest() {
    // mov edx, [ebp+0xB8]; cmp [edx+0x28], 0; push 1; mov ecx, esi; je
    constexpr uint8_t kStock[16] = {0x8B, 0x95, 0xB8, 0x00, 0x00, 0x00, 0x83, 0x7A,
                                    0x28, 0x00, 0x6A, 0x01, 0x8B, 0xCE, 0x74, 0x52};
    constexpr uint8_t kNops[5] = {0x90, 0x90, 0x90, 0x90, 0x90};
    if (memcmp(reinterpret_cast<const void*>(addr::kShadowCasterColorTest), kStock, sizeof(kStock)) != 0)
        return false;
    HookUtils::WriteRelCall(addr::kShadowCasterColorTest, reinterpret_cast<uintptr_t>(&CasterColorTest));
    HookUtils::SafeWriteBuf(addr::kShadowCasterColorTest + 5, kNops, sizeof(kNops));
    Remember("Lighting30 shadow caster colour test", addr::kShadowCasterColorTest,
             reinterpret_cast<uintptr_t>(&CasterColorTest), PatchKind::kCall, true);
    return true;
}

void SetLightCap(uint32_t lights) {
    HookUtils::SafeWrite32(addr::kLightCap, lights);
}

bool FindReplacedPatch(ReplacedPatch& replaced) {
    bool found = false;
    for (uint32_t i = 0; i < gPatchCount; ++i) {
        const Patch& patch = gPatches[i];
        const uintptr_t now =
            patch.kind == PatchKind::kCall ? BranchTarget(patch.at) : ReadAt<uintptr_t>(patch.at);
        if (now == patch.expected || (found && !patch.essential))
            continue;
        replaced = {patch.name, patch.at, now, patch.kind != PatchKind::kValue, patch.essential};
        found = true;
        if (patch.essential)
            break;
    }
    return found;
}

} // namespace game
