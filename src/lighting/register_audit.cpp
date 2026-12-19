#include "lighting/register_audit.hpp"

#ifdef SPL_DEBUG

#include <d3d9.h>
#include <string.h>

#include "lighting/shader_reads.hpp"
#include "shared/SafeWrite/SafeWrite.hpp"
#include "support/log.hpp"

namespace lighting {

namespace {

using SetConstantsFn = HRESULT(__stdcall*)(IDirect3DDevice9*, UINT, const float*, UINT);

constexpr uint16_t kNoPass = 0xFFFF;
constexpr uint32_t kFileSize = 256;

SetConstantsFn gSetVertex, gSetPixel;
volatile bool gOn;

// Per register file (0 vertex, 1 pixel): the pass whose draw the register was last written for (0: never written),
// and whether it was written since the last draw.
uint16_t gOwner[2][kFileSize];
bool gPending[2][kFileSize];
float gValue[2][kFileSize][4]; // what each register holds now

struct CachedShader {
    const void* shader;
    ShaderReads reads;
    bool valid;
};
CachedShader gShaders[1024];

template <typename Shader> const CachedShader* Parsed(Shader* shader) {
    constexpr uint32_t size = sizeof(gShaders) / sizeof(gShaders[0]);
    uint32_t slot = (reinterpret_cast<uintptr_t>(shader) >> 4) % size;
    for (uint32_t probe = 0; probe < size; ++probe, slot = (slot + 1) % size) {
        if (gShaders[slot].shader == shader)
            return &gShaders[slot];
        if (!gShaders[slot].shader) {
            UINT bytes = 0;
            if (FAILED(shader->GetFunction(nullptr, &bytes)) || bytes < 8)
                return nullptr;
            void* code = HeapAlloc(GetProcessHeap(), 0, bytes);
            if (!code)
                return nullptr;
            gShaders[slot].valid = SUCCEEDED(shader->GetFunction(code, &bytes)) &&
                                   ParseShaderReads(static_cast<const uint32_t*>(code), bytes / 4, gShaders[slot].reads);
            HeapFree(GetProcessHeap(), 0, code);
            gShaders[slot].shader = shader;
            return &gShaders[slot];
        }
    }
    return nullptr; // shortcut: a full table stops auditing new shaders; the game makes fewer than 1024
}

struct Finding {
    uint16_t pass, owner;
    uint32_t hash;
    uint16_t reg;
    uint8_t file;
};
Finding gSeen[8192];
uint32_t gSeenCount;
const char* gGeometry = ""; // the draw being checked, for the log

// "-1.234", wsprintf has no %f.
void Number(char* out, float v) {
    const bool negative = v < 0;
    const float magnitude = negative ? -v : v;
    const uint32_t milli = magnitude < 4e6f ? static_cast<uint32_t>(magnitude * 1000 + 0.5f) : 0xFFFFFFFFu;
    wsprintfA(out, "%s%u.%03u", negative ? "-" : "", milli / 1000, milli % 1000);
}

void Report(uint8_t file, uint16_t pass, uint32_t hash, uint32_t reg, bool indexed) {
    const uint16_t owner = gOwner[file][reg];
    for (uint32_t i = 0; i < gSeenCount; ++i)
        if (gSeen[i].pass == pass && gSeen[i].hash == hash && gSeen[i].reg == reg && gSeen[i].file == file)
            return;
    if (gSeenCount < sizeof(gSeen) / sizeof(gSeen[0]))
        gSeen[gSeenCount++] = {pass, owner, hash, static_cast<uint16_t>(reg), file};
    char v[4][16];
    for (int i = 0; i < 4; ++i)
        Number(v[i], gValue[file][reg][i]);
    if (owner)
        Log("AUDIT pass %X %s shader %08X reads c%u%s: last written for pass %X, holds (%s %s %s %s), '%s'\n", pass,
            file ? "ps" : "vs", hash, reg, indexed ? "[a0] (base)" : "", owner, v[0], v[1], v[2], v[3], gGeometry);
    else
        Log("AUDIT pass %X %s shader %08X reads c%u%s: never written, holds (%s %s %s %s), '%s'\n", pass,
            file ? "ps" : "vs", hash, reg, indexed ? "[a0] (base)" : "", v[0], v[1], v[2], v[3], gGeometry);
}

// Lighting30's pixel shaders (3.0) read point light k from c23 + 2k (colour) and c24 + 2k (position, radius) only
// inside "if k < c20.y": a slot at or past the count is never used, whatever it holds.
bool UnusedLightSlot(uint8_t file, bool lighting30, uint32_t reg) {
    constexpr uint32_t kFirstLight = 23, kLastLight = 60;
    if (file != 1 || !lighting30 || reg < kFirstLight || reg > kLastLight)
        return false;
    return (reg - kFirstLight) / 2 >= static_cast<uint32_t>(gValue[1][20][1] + 0.5f);
}

void Check(uint8_t file, uint16_t pass, bool lighting30, const CachedShader* shader) {
    if (!shader || !shader->valid)
        return;
    const ShaderReads& reads = shader->reads;
    for (uint32_t reg = 0; reg < kFileSize; ++reg)
        if (reads.read[reg] && !gPending[file][reg] && gOwner[file][reg] != pass &&
            !UnusedLightSlot(file, lighting30, reg))
            Report(file, pass, reads.hash, reg, false);
    for (uint32_t i = 0; i < reads.indexedCount; ++i) {
        const uint32_t reg = reads.indexed[i];
        if (!gPending[file][reg] && gOwner[file][reg] != pass)
            Report(file, pass, reads.hash, reg, true);
    }
}

// Once per pass and shader pair: which shaders a pass draws with.
void LogBinding(uint16_t pass, const CachedShader* vs, const CachedShader* ps) {
    const uint32_t vsHash = vs && vs->valid ? vs->reads.hash : 0, psHash = ps && ps->valid ? ps->reads.hash : 0;
    for (uint32_t i = 0; i < gSeenCount; ++i)
        if (gSeen[i].file == 2 && gSeen[i].pass == pass && gSeen[i].hash == vsHash && gSeen[i].owner == (psHash & 0xFFFF) &&
            gSeen[i].reg == (psHash >> 16))
            return;
    if (gSeenCount < sizeof(gSeen) / sizeof(gSeen[0]))
        gSeen[gSeenCount++] = {pass, static_cast<uint16_t>(psHash & 0xFFFF), vsHash, static_cast<uint16_t>(psHash >> 16), 2};
    Log("AUDIT bind pass %X vs %08X ps %08X, first '%s'\n", pass, vsHash, psHash, gGeometry);
}

// The register ranges written for a pass's draws, once per pass and set of ranges.
void LogUploads(uint16_t pass) {
    char text[512];
    int length = 0;
    uint32_t hash = 2166136261u;
    for (uint8_t file = 0; file < 2; ++file) {
        length += wsprintfA(text + length, "%s", file ? " ps" : " vs");
        for (uint32_t reg = 0; reg < kFileSize && length < 460; ++reg) {
            if (!gPending[file][reg])
                continue;
            uint32_t end = reg;
            while (end + 1 < kFileSize && gPending[file][end + 1])
                ++end;
            length += wsprintfA(text + length, end == reg ? " c%u" : " c%u-%u", reg, end);
            hash = (hash ^ (reg << 8 | end | file << 24)) * 16777619u;
            reg = end;
        }
    }
    for (uint32_t i = 0; i < gSeenCount; ++i)
        if (gSeen[i].file == 3 && gSeen[i].pass == pass && gSeen[i].hash == hash)
            return;
    if (gSeenCount < sizeof(gSeen) / sizeof(gSeen[0]))
        gSeen[gSeenCount++] = {pass, 0, hash, 0, 3};
    Log("AUDIT uploads pass %X:%s\n", pass, text);
}

HRESULT __stdcall SetVertexConstants(IDirect3DDevice9* device, UINT start, const float* data, UINT count) {
    for (UINT i = start; i < start + count && i < kFileSize; ++i) {
        gPending[0][i] = true;
        memcpy(gValue[0][i], data + 4 * (i - start), sizeof(gValue[0][i]));
    }
    return gSetVertex(device, start, data, count);
}

HRESULT __stdcall SetPixelConstants(IDirect3DDevice9* device, UINT start, const float* data, UINT count) {
    for (UINT i = start; i < start + count && i < kFileSize; ++i) {
        gPending[1][i] = true;
        memcpy(gValue[1][i], data + 4 * (i - start), sizeof(gValue[1][i]));
    }
    return gSetPixel(device, start, data, count);
}

} // namespace

void AuditInstall(void** vtable) {
    gSetVertex = reinterpret_cast<SetConstantsFn>(vtable[94]);
    gSetPixel = reinterpret_cast<SetConstantsFn>(vtable[109]);
    HookUtils::SafeWrite32(reinterpret_cast<uintptr_t>(&vtable[94]), reinterpret_cast<uint32_t>(&SetVertexConstants));
    HookUtils::SafeWrite32(reinterpret_cast<uintptr_t>(&vtable[109]), reinterpret_cast<uint32_t>(&SetPixelConstants));
}

bool AuditOn() { return gOn; }

bool AuditToggle() {
    gOn = !gOn;
    Log("Debug view: register audit %s\n", gOn ? "on" : "off");
    return gOn;
}

void AuditDraw(uint16_t passType, const char* geometry, bool lighting30, IDirect3DVertexShader9* vs,
               IDirect3DPixelShader9* ps) {
    const uint16_t pass = passType ? passType : kNoPass;
    gGeometry = geometry ? geometry : "";
    LogBinding(pass, vs ? Parsed(vs) : nullptr, ps ? Parsed(ps) : nullptr);
    if (vs)
        Check(0, pass, lighting30, Parsed(vs));
    if (ps)
        Check(1, pass, lighting30, Parsed(ps));
    LogUploads(pass);
    for (uint8_t file = 0; file < 2; ++file)
        for (uint32_t reg = 0; reg < kFileSize; ++reg)
            if (gPending[file][reg]) {
                gPending[file][reg] = false;
                gOwner[file][reg] = pass;
            }
}

} // namespace lighting

#endif
