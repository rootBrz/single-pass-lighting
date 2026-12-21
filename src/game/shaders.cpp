#include "game/shaders.hpp"

#include "game/addresses.hpp"
#include "game/memory.hpp"
#include "game/scene.hpp"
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
    uintptr_t hook; // what a vtable entry or call leads to; 0 for changed values and code
    PatchKind kind;
    bool essential;
    bool reported;
    uint8_t size;
    uint8_t bytes[31]; // the whole patch as written
};
Patch gPatches[22];
uint32_t gPatchCount;

// Call once the patch is written: its bytes are what FindReplacedPatch compares with.
void Remember(const char* name, uintptr_t at, uint8_t size, uintptr_t hook, PatchKind kind, bool essential) {
    Patch& patch = gPatches[gPatchCount++];
    patch = {name, at, hook, kind, essential, false, size, {}};
    memcpy(patch.bytes, reinterpret_cast<const void*>(at), size);
}

template <size_t N> bool Holds(uintptr_t at, const uint8_t (&bytes)[N]) {
    return memcmp(reinterpret_cast<const void*>(at), bytes, N) == 0;
}

constexpr uint16_t kJnzUpload = 0x1375; // jnz +0x13, to the c3 upload
// eax = alpha property, st0 = 1.0. Stock: mode = (flags >> 5) & 0xF; 0 stores st0 in c3.z, 2 in c3.w.
constexpr uint8_t kStockFogMode[31] = {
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
// mov eax, [ecx+0x8C]; mov esi, [pass table entry]: the field offset is the third byte
constexpr uint8_t kStockMainPassDeclaration[12] = {0x8B, 0x81, 0x8C, 0x00, 0x00, 0x00,
                                                   0x8B, 0x35, 0x04, 0x0F, 0x20, 0x01};
constexpr uint8_t kStockShadowPassDeclaration[12] = {0x8B, 0x81, 0x8C, 0x00, 0x00, 0x00,
                                                     0x8B, 0x35, 0xFC, 0x0F, 0x20, 0x01};
constexpr uint8_t kStockCloakPassDeclaration[12] = {0x8B, 0x81, 0x8C, 0x00, 0x00, 0x00,
                                                    0x8B, 0x35, 0x14, 0x10, 0x20, 0x01};
// mov edx, [ebp+0xB8]; cmp [edx+0x28], 0; push 1; mov ecx, esi; je
constexpr uint8_t kStockCasterColorTest[16] = {0x8B, 0x95, 0xB8, 0x00, 0x00, 0x00, 0x83, 0x7A,
                                               0x28, 0x00, 0x6A, 0x01, 0x8B, 0xCE, 0x74, 0x52};
// mov edx, [ebp+0xB8]; xor bl, bl; cmp [edx+0x28], 0; jz +2; mov bl, 1
constexpr uint8_t kStockSilhouetteColorTest[16] = {0x8B, 0x95, 0xB8, 0x00, 0x00, 0x00, 0x32, 0xDB,
                                                   0x83, 0x7A, 0x28, 0x00, 0x74, 0x02, 0xB3, 0x01};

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
    Remember("ClarifyShader vtable entry", addr::kClarifyShaderEntry, 4, reinterpret_cast<uintptr_t>(hook),
             PatchKind::kEntry, true);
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
    Remember("Lighting30 GetRenderPasses vtable entry", addr::kL30GetRenderPassesEntry, 4,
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
    Remember("light list sort call", addr::kL30SortLightsCall, 5, reinterpret_cast<uintptr_t>(hook), PatchKind::kCall,
             false);
    return true;
}

void StockSortLights(void* property, void* bound) {
    reinterpret_cast<void(__thiscall*)(void*, void*)>(addr::kSortShadowSceneLights)(property, bound);
}

namespace {

constexpr uint8_t kStockPassRow[6] = {0x8D, 0xB0, 0x88, 0xFE, 0xFF, 0xFF}; // lea esi, [eax - 376]

// Called from kPassRowDefault in place of kStockPassRow: esi = the row of the pass object SelectPass binds for pass
// type eax (0x1CD, 0x1CE: type - 377; 0x1CF-0x1DF: type - 378). Only esi is live after it: the next two
// instructions overwrite ecx, eax and the flags. The special passes 0x1D3-0x1DA do not get here.
__attribute__((naked)) void BoundPassRow() {
    asm("leal -0x178(%eax), %esi\n\t"
        "cmpl $0x1CD, %eax\n\t"
        "jb 1f\n\t"
        "cmpl $0x1DF, %eax\n\t"
        "ja 1f\n\t"
        "decl %esi\n\t"
        "cmpl $0x1CE, %eax\n\t"
        "jbe 1f\n\t"
        "decl %esi\n"
        "1:\n\t"
        "ret");
}

} // namespace

bool PatchBoundPassRow() {
    if (!Holds(addr::kPassRowDefault, kStockPassRow))
        return false;
    HookUtils::WriteRelCall(addr::kPassRowDefault, reinterpret_cast<uintptr_t>(&BoundPassRow));
    HookUtils::SafeWrite8(addr::kPassRowDefault + 5, 0x90);
    Remember("Lighting30 pass packet row", addr::kPassRowDefault, 6, reinterpret_cast<uintptr_t>(&BoundPassRow),
             PatchKind::kCall, true);
    return true;
}

namespace {

constexpr uint8_t kStockEyePassPackets[10] = {0xC7, 0x05, 0x54, 0x0B, 0x20, 0x01,  // mov dword [0x01200B54],
                                              0x82, 0x20, 0x03, 0x00};             //   0x32082
constexpr uint32_t kEyePassPackets = 0x32082 | 0x400;                             // + packet 9, c40

} // namespace

bool PatchEyePassPackets() {
    if (!Holds(addr::kEyePassPacketsStore, kStockEyePassPackets))
        return false;
    HookUtils::SafeWrite32(addr::kEyePassPacketsStore + 6, kEyePassPackets);
    Remember("Lighting30 eye pass packets", addr::kEyePassPacketsStore + 6, 4, 0, PatchKind::kValue, true);
    return true;
}

bool HookL30UpdateTransformedPosition(UpdateTransformedPositionFn hook) {
    if (!IsCallTo(addr::kUpdateTransformedPositionCall, addr::kUpdateTransformedPosition))
        return false;
    HookUtils::WriteRelCall(addr::kUpdateTransformedPositionCall, hook);
    Remember("Lighting30 eye position call", addr::kUpdateTransformedPositionCall, 5,
             reinterpret_cast<uintptr_t>(hook), PatchKind::kCall, true);
    return true;
}

void StockUpdateTransformedPosition(ShaderMatrix matrix, void* worldTransform) {
    reinterpret_cast<UpdateTransformedPositionFn>(addr::kUpdateTransformedPosition)(matrix, worldTransform);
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

bool PatchLightCap(uint32_t lights) {
    if (ReadAt<uint32_t>(addr::kLightCapImmediate) != kStockLightCap)
        return false;
    HookUtils::SafeWrite32(addr::kLightCapImmediate, lights);
    HookUtils::SafeWrite32(addr::kLightCap, lights);
    Remember("Lighting30 light cap", addr::kLightCapImmediate, 4, 0, PatchKind::kValue, true);
    return true;
}

bool PatchMaterialAlphaUpload() {
    if (ReadAt<uint16_t>(addr::kMaterialAlphaUploadJump) != kJnzUpload)
        return false;
    HookUtils::SafeWrite8(addr::kMaterialAlphaUploadJump, 0xEB); // jmp: always upload
    Remember("Lighting30 material alpha upload", addr::kMaterialAlphaUploadJump, 2, 0, PatchKind::kValue, true);
    return true;
}

bool PatchFogModeGate() {
    // kStockFogMode, skipped when flags bit 0 (blend) is clear. ecx is free here (0x00BBEC85 reloads cl).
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
    if (!Holds(addr::kMaterialAlphaFogMode, kStockFogMode))
        return false;
    HookUtils::SafeWriteBuf(addr::kMaterialAlphaFogMode, kGated, sizeof(kGated));
    Remember("Lighting30 fog mode gate", addr::kMaterialAlphaFogMode, sizeof(kGated), 0, PatchKind::kValue, true);
    return true;
}

bool PatchSkinnedColorDeclaration() {
    constexpr uint8_t kSkinnedColor = 0x94; // the third byte, the declaration field offset
    if (!Holds(addr::kSkinnedColorPassDeclaration, kStockMainPassDeclaration) ||
        !Holds(addr::kSkinnedColorShadowDeclaration, kStockShadowPassDeclaration) ||
        !Holds(addr::kSkinnedColorCloakDeclaration, kStockCloakPassDeclaration))
        return false;
    constexpr uintptr_t kSites[3] = {addr::kSkinnedColorPassDeclaration, addr::kSkinnedColorShadowDeclaration,
                                     addr::kSkinnedColorCloakDeclaration};
    for (const uintptr_t at : kSites) {
        HookUtils::SafeWriteBuf(at + 2, &kSkinnedColor, 1);
        Remember("Lighting30 skinned vertex colour declaration", at, 6, 0, PatchKind::kValue, true);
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

// Replaces mov edx, [ebp+0xB8]; xor bl, bl; cmp [edx+0x28], 0; jz; mov bl, 1 (ebp the geometry, esi the property): bl
// is 1 when the data has colours or flag 37 is set.
__attribute__((naked)) void SilhouetteColorTest() {
    asm("movl 0xB8(%ebp), %edx\n\t"
        "xorb %bl, %bl\n\t"
        "cmpl $0, 0x28(%edx)\n\t"
        "jne 1f\n\t"
        "testb $0x20, 0x24(%esi)\n\t"
        "jz 2f\n"
        "1:\n\t"
        "movb $1, %bl\n"
        "2:\n\t"
        "ret");
}

} // namespace

// Whether ClarifyShader would have left this Lighting30 geometry on ShadowLightShader, which limits specular per pass
// and fades reflections with fog twice. It puts flag 18 on Lighting30 itself, and flag 11 (parallax) either there or on
// another shader index, which this plugin does not convert.
bool StockDrawsMultiPass(const void* property, void* geometry) {
    const uint32_t flags = Read<uint32_t>(property, 0x20);
    const bool decal = flags & 0x0C000000; // flags 26 and 27
    return !(flags & 0x00040800) && !IsAlphaBlended(geometry) &&
           !(decal && ReadAt<uint8_t>(addr::kStockDrawsDecals30));
}

namespace {

// SetLight's Lighting30 branch: ShadowSceneLight +0xF4 marks a point or spot light. A null light is the default.
// In the main passes c21.w then tells shaders/lighting30.hlsl whether to limit the specular (negative: yes).
void __cdecl SetLight0(uint32_t index, const uint8_t* light, float fade, const void* pass, const void* property)
    asm("SplSetLight0");
__attribute__((used)) void __cdecl SetLight0(uint32_t index, const uint8_t* light, float fade, const void* pass,
                                             const void* property) {
    using SetupFn = void(__cdecl*)(uint32_t, const uint8_t*, float);
    const uintptr_t setup = light && light[0xF4] ? addr::kSetPointLight3x : addr::kSetDirectionalLight3x;
    reinterpret_cast<SetupFn>(setup)(index, light, fade);
    if (Read<uint16_t>(pass, 4) < kFirstEnvMapPass && StockDrawsMultiPass(property, Read<void*>(pass, 0)))
        *reinterpret_cast<float*>(addr::kLight0ColorW) = -1.0f;
}

// Adds the caller's render pass (edi) and shader property (ebp) to the three arguments of the call it replaces.
__attribute__((naked)) void Light0Thunk() {
    asm("pushl %ebp\n\t"
        "pushl %edi\n\t"
        "pushl 20(%esp)\n\t"
        "pushl 20(%esp)\n\t"
        "pushl 20(%esp)\n\t"
        "call SplSetLight0\n\t"
        "addl $20, %esp\n\t"
        "ret");
}

} // namespace

namespace {

constexpr uint32_t kWrapBoth = 3; // NiTexturingProperty::WRAP_S_WRAP_T

// ShadowLightShader binds the glow map and the environment mask without a clamp mode: their stages keep the wrap mode
// they were made with. Runs while the current pass is drawn (Lighting30Shader::SetupGeometryTextures, 0x00BBE650).
void __fastcall SetMapClamp(void* shader, void*, void* stage, void* property) {
    if (StockDrawsMultiPass(property, Read<void*>(ReadAt<const void*>(addr::kCurrentPass), 0)))
        reinterpret_cast<void(__thiscall*)(void*, uint32_t)>(addr::kStageSetClampMode)(stage, kWrapBoth);
    else
        reinterpret_cast<void(__thiscall*)(void*, void*, void*)>(addr::kSetStageClamp)(shader, stage, property);
}

} // namespace

bool HookMapClamp() {
    constexpr uintptr_t kSites[2] = {addr::kGlowMapClampCall, addr::kEnvMaskClampCall};
    for (const uintptr_t at : kSites)
        if (!IsCallTo(at, addr::kSetStageClamp))
            return false;
    for (const uintptr_t at : kSites) {
        HookUtils::WriteRelCall(at, reinterpret_cast<uintptr_t>(&SetMapClamp));
        Remember("Lighting30 glow and mask map clamp call", at, 5, reinterpret_cast<uintptr_t>(&SetMapClamp),
                 PatchKind::kCall, false);
    }
    return true;
}

namespace {

// ShadowLightShader's skinned VATS mask pass (8) turns the alpha test off as it is bound, after the alpha-tested list
// has turned it on: an actor with only alpha-tested meshes (feral ghoul, cazador) is masked without its cut-outs.
void __fastcall SetSkinnedMaskState(void* group, void*, uint32_t state, uint32_t value, int save) {
    constexpr uint32_t kAlphaTestEnable = 15;
    auto set = reinterpret_cast<void(__thiscall*)(void*, uint32_t, uint32_t, int)>(addr::kSetPassRenderState);
    set(group, state, value, save);
    set(group, kAlphaTestEnable, 0, 1);
}

} // namespace

bool HookSkinnedMaskStates() {
    constexpr uintptr_t kSites[2] = {addr::kSkinnedMaskStateCall, addr::kSkinnedMaskColorStateCall};
    for (const uintptr_t at : kSites)
        if (!IsCallTo(at, addr::kSetPassRenderState))
            return false;
    for (const uintptr_t at : kSites) {
        HookUtils::WriteRelCall(at, reinterpret_cast<uintptr_t>(&SetSkinnedMaskState));
        Remember("Lighting30 skinned VATS mask state call", at, 5, reinterpret_cast<uintptr_t>(&SetSkinnedMaskState),
                 PatchKind::kCall, false);
    }
    return true;
}

void MarkEnvMap() {
    void* geometry = Read<void*>(ReadAt<const void*>(addr::kCurrentPass), 0);
    *reinterpret_cast<float*>(addr::kEnvMapDataY) =
        StockDrawsMultiPass(GeometryShaderProperty(static_cast<const uint8_t*>(geometry)), geometry) ? 1.0f : 0.0f;
}

bool HookLight0Setup() {
    if (!IsCallTo(addr::kLight0Call, addr::kSetDirectionalLight3x))
        return false;
    HookUtils::WriteRelCall(addr::kLight0Call, reinterpret_cast<uintptr_t>(&Light0Thunk));
    Remember("Lighting30 light 0 setup call", addr::kLight0Call, 5, reinterpret_cast<uintptr_t>(&Light0Thunk),
             PatchKind::kCall, true);
    return true;
}

bool PatchShadowCasterColorTest() {
    constexpr uint8_t kNops[5] = {0x90, 0x90, 0x90, 0x90, 0x90};
    if (!Holds(addr::kShadowCasterColorTest, kStockCasterColorTest))
        return false;
    HookUtils::WriteRelCall(addr::kShadowCasterColorTest, reinterpret_cast<uintptr_t>(&CasterColorTest));
    HookUtils::SafeWriteBuf(addr::kShadowCasterColorTest + 5, kNops, sizeof(kNops));
    Remember("Lighting30 shadow caster colour test", addr::kShadowCasterColorTest, 10,
             reinterpret_cast<uintptr_t>(&CasterColorTest), PatchKind::kCall, true);
    return true;
}

bool PatchSilhouetteColorTest() {
    constexpr uint8_t kNops[11] = {0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90};
    if (!Holds(addr::kSilhouetteColorTest, kStockSilhouetteColorTest))
        return false;
    HookUtils::WriteRelCall(addr::kSilhouetteColorTest, reinterpret_cast<uintptr_t>(&SilhouetteColorTest));
    HookUtils::SafeWriteBuf(addr::kSilhouetteColorTest + 5, kNops, sizeof(kNops));
    Remember("Lighting30 VATS silhouette colour test", addr::kSilhouetteColorTest, 16,
             reinterpret_cast<uintptr_t>(&SilhouetteColorTest), PatchKind::kCall, true);
    return true;
}

void SetLightCap(uint32_t lights) {
    HookUtils::SafeWrite32(addr::kLightCap, lights);
}

bool ChangedSite(ReplacedPatch& changed) {
    const auto entry = [&](const char* name, uintptr_t at, uintptr_t stock) {
        changed = {name, at, ReadAt<uintptr_t>(at), 0, true};
        return changed.now != stock;
    };
    const auto call = [&](const char* name, uintptr_t at, uintptr_t stock) {
        changed = {name, at, BranchTarget(at), 0, true};
        return !IsCallTo(at, stock);
    };
    const auto code = [&](const char* name, uintptr_t at, const auto& stock) {
        changed = {name, at, BranchTarget(at), 0, true};
        return !Holds(at, stock);
    };
    const auto value = [&](const char* name, uintptr_t at, auto stock) {
        changed = {name, at, 0, 0, true};
        return ReadAt<decltype(stock)>(at) != stock;
    };
    return entry("Lighting30 GetRenderPasses vtable entry", addr::kL30GetRenderPassesEntry,
                 addr::kL30GetRenderPasses) ||
           value("Lighting30 light cap", addr::kLightCapImmediate, kStockLightCap) ||
           value("Lighting30 material alpha upload", addr::kMaterialAlphaUploadJump, kJnzUpload) ||
           code("Lighting30 fog mode code", addr::kMaterialAlphaFogMode, kStockFogMode) ||
           code("Lighting30 skinned vertex colour declaration", addr::kSkinnedColorPassDeclaration,
                kStockMainPassDeclaration) ||
           code("Lighting30 skinned vertex colour declaration", addr::kSkinnedColorShadowDeclaration,
                kStockShadowPassDeclaration) ||
           code("Lighting30 skinned vertex colour declaration", addr::kSkinnedColorCloakDeclaration,
                kStockCloakPassDeclaration) ||
           code("Lighting30 shadow caster colour test", addr::kShadowCasterColorTest, kStockCasterColorTest) ||
           code("Lighting30 VATS silhouette colour test", addr::kSilhouetteColorTest, kStockSilhouetteColorTest) ||
           call("Lighting30 light 0 setup call", addr::kLight0Call, addr::kSetDirectionalLight3x) ||
           call("Lighting30 glow map clamp call", addr::kGlowMapClampCall, addr::kSetStageClamp) ||
           call("Lighting30 mask map clamp call", addr::kEnvMaskClampCall, addr::kSetStageClamp) ||
           call("Lighting30 skinned VATS mask state call", addr::kSkinnedMaskStateCall, addr::kSetPassRenderState) ||
           call("Lighting30 skinned VATS mask state call", addr::kSkinnedMaskColorStateCall,
                addr::kSetPassRenderState) ||
           code("Lighting30 pass packet row", addr::kPassRowDefault, kStockPassRow) ||
           code("Lighting30 eye pass packets", addr::kEyePassPacketsStore, kStockEyePassPackets) ||
           call("Lighting30 eye position call", addr::kUpdateTransformedPositionCall,
                addr::kUpdateTransformedPosition) ||
           entry("ClarifyShader vtable entry", addr::kClarifyShaderEntry, addr::kClarifyShader);
}

bool FindReplacedPatch(ReplacedPatch& replaced) {
    for (uint32_t i = 0; i < gPatchCount; ++i) {
        Patch& patch = gPatches[i];
        if (patch.reported || !memcmp(patch.bytes, reinterpret_cast<const void*>(patch.at), patch.size))
            continue;
        patch.reported = true;
        const uintptr_t now = patch.kind == PatchKind::kEntry  ? ReadAt<uintptr_t>(patch.at)
                              : patch.kind == PatchKind::kCall ? BranchTarget(patch.at)
                                                               : 0;
        replaced = {patch.name, patch.at, now, patch.hook, patch.essential};
        return true;
    }
    return false;
}

} // namespace game
