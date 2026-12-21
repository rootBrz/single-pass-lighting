// Debug view, for finding what a wrongly lit surface is drawn with in the running game, without a frame debugger.
// Hooks the D3D9 device's DrawPrimitive, DrawIndexedPrimitive and SetVertexDeclaration (vtable slots 81, 82, 87). A draw counts as
// Lighting30 when the render pass being drawn is a Lighting30 main pass and the bound shaders are 3.0: only this
// plugin's Lighting30 shaders are 3.0 in the stock game.
// - A mode (F10) swaps those draws' pixel shader for shaders/debug_view.hlsl, which shows one of its inputs.
// - A frame log (F11) writes every draw of one frame to the log: Lighting30 ones with their constants, textures
//   alpha state and vertex layout, others with their pass.
// - VATS draws its target actor through FOVATSEffectManager::DrawTargetToTexture (0x00800F30). The limb
//   visibility queries (queryMode 1) log one line per draw (pass, shader, alpha state, samples passed), the first 80
//   of each VATS use. A frame log (F11) inside VATS dumps every draw of the target in full.
#include "lighting/debug_view.hpp"

#ifdef SPL_DEBUG

#include <d3d9.h>
#include <xmmintrin.h>

#include "game/interface.hpp"
#include "game/renderer.hpp"
#include "game/scene.hpp"
#include "game/stock_view.hpp"
#include "lighting/register_audit.hpp"
#include "lighting/switch.hpp"
#include "lighting/vertex_layout.hpp"
#include "shared/SafeWrite/SafeWrite.hpp"
#include "support/log.hpp"

namespace lighting {

namespace {

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wc23-extensions"
alignas(4) constexpr unsigned char kDebugShader[] = {
#embed "shaders/debug_view.pso"
};
#pragma clang diagnostic pop

// Weights of debug_view.hlsl's inputs: c201 (pass colour, base map, normal map, vertex colour), c202 (ambient,
// ambient + default light, fog amount).
struct Mode {
    const char* name;
    float a[4];
    float b[4];
};
constexpr Mode kModes[] = {
    {"off", {}, {}},
    {"pass colour (F11 logs which pass has which colour)", {1, 0, 0, 0}, {}},
    {"object colour (F11 logs each object's colour)", {1, 0, 0, 0}, {}},
    {"base map (texture 0)", {0, 1, 0, 0}, {}},
    {"normal map (texture 1)", {0, 0, 1, 0}, {}},
    {"vertex colour", {0, 0, 0, 1}, {}},
    {"ambient (pixel c0)", {}, {1, 0, 0, 0}},
    {"ambient + default light on the vertex normal, no textures", {}, {0, 1, 0, 0}},
    {"fog amount (white: full fog)", {}, {0, 0, 1, 0}},
};
constexpr int kModeCount = sizeof(kModes) / sizeof(kModes[0]);

struct PassColor {
    const char* name;
    float rgb[4];
};
constexpr PassColor kPassColors[] = {
    {"red", {1, 0, 0, 1}},     {"green", {0, 1, 0, 1}},       {"blue", {0, 0, 1, 1}},  {"yellow", {1, 1, 0, 1}},
    {"magenta", {1, 0, 1, 1}}, {"cyan", {0, 1, 1, 1}},        {"orange", {1, 0.5f, 0, 1}},
    {"purple", {0.5f, 0, 1, 1}}, {"white", {1, 1, 1, 1}},     {"pink", {1, 0.5f, 0.5f, 1}},
    {"lime", {0.5f, 1, 0, 1}}, {"grey", {0.5f, 0.5f, 0.5f, 1}},
};
constexpr int kObjectColorMode = 2;

// A colour per geometry, from its address: 0xRRGGBB, each channel at least 0x40 so none is near black.
uint32_t ObjectColor(const uint8_t* geometry) {
    const uint32_t hash = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(geometry) >> 4) * 2654435761u;
    return (hash >> 8 & 0xBFBFBF) + 0x404040;
}

const PassColor& ColorOf(uint16_t type) {
    return kPassColors[(type - 0x180) % (sizeof(kPassColors) / sizeof(kPassColors[0]))];
}

using DrawPrimitiveFn = HRESULT(__stdcall*)(IDirect3DDevice9*, D3DPRIMITIVETYPE, UINT, UINT);
using SetDeclarationFn = HRESULT(__stdcall*)(IDirect3DDevice9*, IDirect3DVertexDeclaration9*);
using DrawIndexedFn = HRESULT(__stdcall*)(IDirect3DDevice9*, D3DPRIMITIVETYPE, INT, UINT, UINT, UINT, UINT);

bool gEnabled;
bool gInstalled;
DrawPrimitiveFn gDrawPrimitive;
DrawIndexedFn gDrawIndexed;
SetDeclarationFn gSetDeclaration;
void* gDeclarationCaller; // the game code that set the bound vertex declaration, while a frame log runs
IDirect3DPixelShader9* gDebugShader;
IDirect3DQuery9* gCentreQuery; // occlusion query of the frame log's screen centre test
volatile int gMode;
bool gStockView;     // F8: loaded geometry shows stock lighting
bool gStockViewUsed; // since the first F8
volatile int gVatsDraws;      // DrawTargetToTexture calls this frame
volatile bool gInVatsTarget;  // inside one, with a frame log running
volatile bool gInVatsQuery;   // inside a limb query draw whose draws are being logged
enum class Dump { kIdle, kArmed, kDumping };
volatile Dump gDump;

// Shader version tokens, cached per shader: GetFunction copies the whole bytecode.
struct CachedVersion {
    const void* shader;
    DWORD version;
};
CachedVersion gVersions[2048];

template <typename Shader> DWORD Version(Shader* shader) {
    if (!shader)
        return 0;
    constexpr uint32_t size = sizeof(gVersions) / sizeof(gVersions[0]);
    uint32_t slot = (reinterpret_cast<uintptr_t>(shader) >> 4) % size;
    for (uint32_t probe = 0; probe < size; ++probe, slot = (slot + 1) % size) {
        if (gVersions[slot].shader == shader)
            return gVersions[slot].version;
        if (!gVersions[slot].shader)
            break;
    }
    DWORD version = 0;
    UINT bytes = 0;
    if (SUCCEEDED(shader->GetFunction(nullptr, &bytes)) && bytes >= 4) {
        void* code = HeapAlloc(GetProcessHeap(), 0, bytes);
        if (code && SUCCEEDED(shader->GetFunction(code, &bytes)))
            version = *static_cast<const DWORD*>(code);
        HeapFree(GetProcessHeap(), 0, code);
    }
    if (!gVersions[slot].shader) // shortcut: a full table stops caching; 2048 shaders is past what the game makes
        gVersions[slot] = {shader, version};
    return version;
}

constexpr DWORD kPs30 = 0xFFFF0300;
constexpr DWORD kVs30 = 0xFFFE0300;

// wsprintf has no %f.
void FormatFloat(char* out, float value) {
    if (value != value) {
        lstrcpyA(out, "nan");
        return;
    }
    const bool negative = value < 0;
    const float magnitude = negative ? -value : value;
    if (magnitude >= 1e6f) {
        wsprintfA(out, "%s%u", negative ? "-" : "", magnitude < 4e9f ? static_cast<uint32_t>(magnitude) : 0xFFFFFFFFu);
        return;
    }
    const uint32_t milli = static_cast<uint32_t>(magnitude * 1000 + 0.5f);
    wsprintfA(out, "%s%u.%03u", negative ? "-" : "", milli / 1000, milli % 1000);
}

void LogVector(const char* label, const float* v) {
    char x[24], y[24], z[24], w[24];
    FormatFloat(x, v[0]);
    FormatFloat(y, v[1]);
    FormatFloat(z, v[2]);
    FormatFloat(w, v[3]);
    Log(" %s=(%s %s %s %s)", label, x, y, z, w);
}

void LogFormat(D3DFORMAT format) {
    const DWORD f = format;
    if (f > 0xFFFF)
        Log(" fmt=%c%c%c%c", f & 0xFF, f >> 8 & 0xFF, f >> 16 & 0xFF, f >> 24);
    else
        Log(" fmt=%u", f);
}

// The first block of each of the last four mip levels of a DXT texture, as its two RGB565 colour endpoints: a
// texture whose small mips are black shows 0000/0000.
void LogSmallMips(IDirect3DTexture9* texture, D3DFORMAT format) {
    const DWORD f = format;
    const UINT colorOffset = f == MAKEFOURCC('D', 'X', 'T', '1') ? 0 : 8; // DXT3/5 put 8 bytes of alpha first
    if (f != MAKEFOURCC('D', 'X', 'T', '1') && f != MAKEFOURCC('D', 'X', 'T', '3') && f != MAKEFOURCC('D', 'X', 'T', '5'))
        return;
    const UINT levels = texture->GetLevelCount();
    Log(" mips");
    for (UINT level = levels > 4 ? levels - 4 : 0; level < levels; ++level) {
        D3DLOCKED_RECT locked;
        if (FAILED(texture->LockRect(level, &locked, nullptr, D3DLOCK_READONLY))) {
            Log(" %u:?", level);
            continue;
        }
        const uint16_t* color = reinterpret_cast<const uint16_t*>(static_cast<const uint8_t*>(locked.pBits) + colorOffset);
        Log(" %u:%04X/%04X", level, color[0], color[1]);
        texture->UnlockRect(level);
    }
}

void LogTexture(IDirect3DDevice9* device, DWORD stage) {
    IDirect3DBaseTexture9* texture = nullptr;
    if (FAILED(device->GetTexture(stage, &texture)) || !texture) {
        Log(" t%u=none", stage);
        return;
    }
    Log(" t%u=%X", stage, reinterpret_cast<uintptr_t>(texture));
    if (texture->GetType() == D3DRTYPE_TEXTURE) {
        D3DSURFACE_DESC desc;
        if (SUCCEEDED(static_cast<IDirect3DTexture9*>(texture)->GetLevelDesc(0, &desc))) {
            LogFormat(desc.Format);
            Log(" %ux%u", desc.Width, desc.Height);
            LogSmallMips(static_cast<IDirect3DTexture9*>(texture), desc.Format);
        }
    } else {
        Log(" type=%u", texture->GetType());
    }
    DWORD maxMip = 0, mipFilter = 0, bias = 0, addressU = 0, addressV = 0, minFilter = 0, anisotropy = 0;
    device->GetSamplerState(stage, D3DSAMP_MINFILTER, &minFilter);
    device->GetSamplerState(stage, D3DSAMP_MAXANISOTROPY, &anisotropy);
    device->GetSamplerState(stage, D3DSAMP_ADDRESSU, &addressU);
    device->GetSamplerState(stage, D3DSAMP_ADDRESSV, &addressV);
    device->GetSamplerState(stage, D3DSAMP_MAXMIPLEVEL, &maxMip);
    device->GetSamplerState(stage, D3DSAMP_MIPFILTER, &mipFilter);
    device->GetSamplerState(stage, D3DSAMP_MIPMAPLODBIAS, &bias);
    float biasValue;
    memcpy(&biasValue, &bias, 4);
    char biasText[24];
    FormatFloat(biasText, biasValue);
    Log(" levels=%u lod=%u maxmip=%u minfilter=%u aniso=%u mipfilter=%u bias=%s address=%u,%u",
        texture->GetLevelCount(), texture->GetLOD(), maxMip, minFilter, anisotropy, mipFilter, biasText, addressU,
        addressV);
    texture->Release();
}

// The vertex declaration (stream:offset type usage.index per element), the bound streams, and the raw dwords of
// the draw's first vertex in stream 0.
// Dark vertex colours: how many of the geometry's source colours (data +0x28, NiColorA, data +8 count) and of the
// vertex buffer's colours (stream 0 at colourOffset, FLOAT4 or D3DCOLOR) have red + green + blue below 0.3.
void LogDarkColors(const uint8_t* geometry, IDirect3DVertexBuffer9* buffer, UINT stride, int colourOffset,
                   BYTE colourType) {
    const uint8_t* property = *reinterpret_cast<const uint8_t* const*>(geometry + 0xA8);
    const uint8_t* data = *reinterpret_cast<const uint8_t* const*>(geometry + 0xB8);
    Log(" vcflag=%u", property ? (property[0x24] & 0x20) != 0 : 9);
    if (data) {
        const float* source = *reinterpret_cast<const float* const*>(data + 0x28);
        const UINT count = *reinterpret_cast<const uint16_t*>(data + 8);
        UINT dark = 0;
        for (UINT i = 0; source && i < count; ++i)
            dark += source[i * 4] + source[i * 4 + 1] + source[i * 4 + 2] < 0.3f;
        Log(" source=%s dark %u/%u", source ? "yes" : "freed", dark, count);
    }
    D3DVERTEXBUFFER_DESC desc;
    void* bytes = nullptr;
    if (colourOffset < 0 || FAILED(buffer->GetDesc(&desc)) ||
        FAILED(buffer->Lock(0, 0, &bytes, D3DLOCK_READONLY)) || !bytes)
        return;
    UINT dark = 0;
    const UINT count = desc.Size / stride;
    for (UINT i = 0; i < count; ++i) {
        const uint8_t* vertex = static_cast<const uint8_t*>(bytes) + i * stride + colourOffset;
        if (colourType == D3DDECLTYPE_FLOAT4) {
            const float* c = reinterpret_cast<const float*>(vertex);
            dark += c[0] + c[1] + c[2] < 0.3f;
        } else {
            dark += vertex[0] + vertex[1] + vertex[2] < 77;
        }
    }
    buffer->Unlock();
    Log(" buffer dark %u/%u", dark, count);
}

void LogVertices(IDirect3DDevice9* device, UINT firstVertex, const uint8_t* geometry) {
    int colourOffset = -1;
    BYTE colourType = 0;
    IDirect3DVertexDeclaration9* decl = nullptr;
    if (SUCCEEDED(device->GetVertexDeclaration(&decl)) && decl) {
        D3DVERTEXELEMENT9 elements[MAXD3DDECLLENGTH + 1];
        UINT count = MAXD3DDECLLENGTH + 1;
        Log(" decl=%X set by %X", reinterpret_cast<uintptr_t>(decl), reinterpret_cast<uintptr_t>(gDeclarationCaller));
        if (SUCCEEDED(decl->GetDeclaration(elements, &count)))
            for (UINT i = 0; i < count && elements[i].Stream != 0xFF; ++i) {
                Log(" %u:%u t%u u%u.%u", elements[i].Stream, elements[i].Offset, elements[i].Type, elements[i].Usage,
                    elements[i].UsageIndex);
                if (elements[i].Stream == 0 && elements[i].Usage == D3DDECLUSAGE_COLOR && !elements[i].UsageIndex) {
                    colourOffset = elements[i].Offset;
                    colourType = elements[i].Type;
                }
            }
        decl->Release();
    } else {
        Log(" decl=none");
    }
    for (UINT stream = 0; stream < 2; ++stream) {
        IDirect3DVertexBuffer9* buffer = nullptr;
        UINT offset = 0, stride = 0;
        if (FAILED(device->GetStreamSource(stream, &buffer, &offset, &stride)) || !buffer)
            continue;
        Log(" s%u=%X+%u/%u", stream, reinterpret_cast<uintptr_t>(buffer), offset, stride);
        void* data = nullptr;
        if (stream == 0 && stride && stride <= 128 &&
            SUCCEEDED(buffer->Lock(offset + firstVertex * stride, stride, &data, D3DLOCK_READONLY)) && data) {
            Log(" v%u:", firstVertex);
            for (UINT i = 0; i + 4 <= stride; i += 4)
                Log(" %X", *reinterpret_cast<const uint32_t*>(static_cast<const uint8_t*>(data) + i));
            buffer->Unlock();
        }
        if (stream == 0 && stride && geometry)
            LogDarkColors(geometry, buffer, stride, colourOffset, colourType);
        buffer->Release();
    }
}

uint32_t DistanceToEye(const uint8_t* geometry) {
    const float* bound = game::GeometryWorldBound(geometry);
    if (!bound)
        return 0;
    const float* eye = game::EyePosition();
    const float dx = bound[0] - eye[0], dy = bound[1] - eye[1], dz = bound[2] - eye[2];
    return static_cast<uint32_t>(_mm_cvtss_f32(_mm_sqrt_ss(_mm_set_ss(dx * dx + dy * dy + dz * dz))));
}

// Refraction draws (Stealth Boy): Lighting30 0x1CC-0x1D0 and ShadowLightShader 0x1E2-0x1E4 get everything the two
// paths could differ in: vertex constants (bone matrices), pixel constants, four textures, render states, target.
// Passes whose frame log entry carries the full constant dump: refraction, and the eye environment map (Lighting30
// 0x1C3, ShadowLightShader 0x24B).
bool IsRefractionPass(uint32_t type) {
    return (type >= 0x1CC && type <= 0x1D0) || (type >= 0x1E2 && type <= 0x1E4) || type == 0x1C3 || type == 0x24B;
}

// Bytecode of a bound shader, once per shader per frame log, to disassemble offline.
template <typename Shader> void LogShaderCode(Shader* shader, const char* kind) {
    static const void* seen[32];
    static size_t count;
    for (size_t i = 0; i < count; ++i)
        if (seen[i] == shader)
            return;
    if (!shader || count == sizeof(seen) / sizeof(seen[0]))
        return;
    seen[count++] = shader;
    UINT size = 0;
    if (FAILED(shader->GetFunction(nullptr, &size)) || !size || size > 16384)
        return;
    static uint8_t code[16384];
    if (FAILED(shader->GetFunction(code, &size)))
        return;
    Log("\n  %s %X:", kind, reinterpret_cast<uintptr_t>(shader));
    for (UINT i = 0; i < size; ++i)
        Log("%02X", code[i]);
}

void LogRefraction(IDirect3DDevice9* device, IDirect3DPixelShader9* ps, IDirect3DVertexShader9* vs) {
    LogShaderCode(ps, "ps");
    LogShaderCode(vs, "vs");
    float v[128][4];
    if (SUCCEEDED(device->GetVertexShaderConstantF(0, &v[0][0], 128))) {
        Log("\n  vc:");
        for (int i = 0; i < 128; ++i) {
            char label[8];
            wsprintfA(label, "%d", i);
            LogVector(label, v[i]);
        }
    }
    float p[32][4];
    if (SUCCEEDED(device->GetPixelShaderConstantF(0, &p[0][0], 32))) {
        Log("\n  pc:");
        for (int i = 0; i < 32; ++i) {
            char label[8];
            wsprintfA(label, "%d", i);
            LogVector(label, p[i]);
        }
    }
    Log("\n ");
    LogTexture(device, 2);
    LogTexture(device, 3);
    static const D3DRENDERSTATETYPE states[] = {D3DRS_ZENABLE, D3DRS_ZWRITEENABLE, D3DRS_ZFUNC, D3DRS_CULLMODE,
                                                D3DRS_ALPHABLENDENABLE, D3DRS_SRCBLEND, D3DRS_DESTBLEND,
                                                D3DRS_BLENDOP, D3DRS_ALPHATESTENABLE, D3DRS_ALPHAREF, D3DRS_ALPHAFUNC,
                                                D3DRS_COLORWRITEENABLE, D3DRS_STENCILENABLE, D3DRS_FOGENABLE};
    static const char* const names[] = {"z", "zw", "zf", "cull", "ab", "src", "dst", "op", "at", "ref", "af", "cw", "st", "fog"};
    for (size_t i = 0; i < sizeof(states) / sizeof(states[0]); ++i) {
        DWORD value = 0;
        device->GetRenderState(states[i], &value);
        Log(" %s=%u", names[i], value);
    }
    IDirect3DSurface9* target = nullptr;
    if (SUCCEEDED(device->GetRenderTarget(0, &target)) && target) {
        D3DSURFACE_DESC desc;
        if (SUCCEEDED(target->GetDesc(&desc)))
            Log(" rt=%X %ux%u fmt=%u", reinterpret_cast<uintptr_t>(target), desc.Width, desc.Height, desc.Format);
        target->Release();
    }
}

void LogDraw(IDirect3DDevice9* device, const uint8_t* pass, IDirect3DPixelShader9* ps, IDirect3DVertexShader9* vs,
             bool lighting30, UINT firstVertex) {
    const uint8_t* geometry = pass ? game::PassGeometry(pass) : nullptr;
    const char* name = geometry ? game::GeometryName(geometry) : nullptr;
    Log("%s pass=%X geom=%X '%s' dist=%u skinned=%u ps=%X v%X vs=%X v%X", lighting30 ? "L30" : "draw",
        pass ? game::PassType(pass) : 0, reinterpret_cast<uintptr_t>(geometry), name ? name : "",
        geometry ? DistanceToEye(geometry) : 0, geometry ? game::GeometryIsSkinned(geometry) : 0,
        reinterpret_cast<uintptr_t>(ps), Version(ps) & 0xFFFF, reinterpret_cast<uintptr_t>(vs), Version(vs) & 0xFFFF);
    if (!lighting30) {
        if (geometry) { // textures and vertex layout of geometry on stock shaders too, to compare
            float c[28][4];
            if (SUCCEEDED(device->GetPixelShaderConstantF(0, &c[0][0], 28))) {
                Log("\n ");
                LogVector("c1", c[1]);
                LogVector("c2", c[2]); // emittance (SLS2042)
                LogVector("c3", c[3]);
                LogVector("c4", c[4]);
                LogVector("c5", c[5]);
                LogVector("c27", c[27]);
            }
            Log("\n ");
            LogTexture(device, 0);
            LogTexture(device, 1);
            LogTexture(device, 3); // glow map (SLS2042)
            DWORD blend = 0, src = 0, dst = 0;
            device->GetRenderState(D3DRS_ALPHABLENDENABLE, &blend);
            device->GetRenderState(D3DRS_SRCBLEND, &src);
            device->GetRenderState(D3DRS_DESTBLEND, &dst);
            Log(" blend=%u src=%u dst=%u\n ", blend, src, dst);
            LogVertices(device, firstVertex, geometry);
            if (IsRefractionPass(game::PassType(pass)))
                LogRefraction(device, ps, vs);
        }
        Log("\n");
        return;
    }
    Log(" colour=%s object=%06X lights=%u\n ", ColorOf(game::PassType(pass)).name, ObjectColor(geometry),
        game::PassLightCount(pass));
    float c[25][4];
    if (SUCCEEDED(device->GetPixelShaderConstantF(0, &c[0][0], 25))) {
        LogVector("c0", c[0]);
        LogVector("c1", c[1]);
        LogVector("c2", c[2]);
        LogVector("c3", c[3]);
        LogVector("c4", c[4]); // glow colour (SM3011)
        LogVector("c20", c[20]);
        LogVector("c21", c[21]);
        LogVector("c22", c[22]);
        LogVector("c23", c[23]);
        LogVector("c24", c[24]);
    }
    float fog[2][4];
    if (SUCCEEDED(device->GetVertexShaderConstantF(44, &fog[0][0], 2))) {
        LogVector("vc44", fog[0]);
        LogVector("vc45", fog[1]);
    }
    Log("\n ");
    LogTexture(device, 0);
    LogTexture(device, 1);
    LogTexture(device, 6); // glow map (SM3011)
    DWORD alphaTest = 0, alphaRef = 0, alphaFunc = 0, blend = 0, src = 0, dst = 0;
    device->GetRenderState(D3DRS_ALPHATESTENABLE, &alphaTest);
    device->GetRenderState(D3DRS_ALPHAREF, &alphaRef);
    device->GetRenderState(D3DRS_ALPHAFUNC, &alphaFunc);
    device->GetRenderState(D3DRS_ALPHABLENDENABLE, &blend);
    device->GetRenderState(D3DRS_SRCBLEND, &src);
    device->GetRenderState(D3DRS_DESTBLEND, &dst);
    Log(" alphatest=%u ref=%u func=%u blend=%u src=%u dst=%u\n ", alphaTest, alphaRef, alphaFunc, blend, src, dst);
    LogVertices(device, firstVertex, geometry);
    Log("\n");
}

// Draws once more, clipped to the screen centre pixel with colour, depth and stencil writes off, and returns how
// many samples pass alpha and depth test there: which draws cover the crosshair (a later one may still hide it).
template <typename DrawCall> DWORD CentreSamples(IDirect3DDevice9* device, DrawCall draw) {
    if (!gCentreQuery && FAILED(device->CreateQuery(D3DQUERYTYPE_OCCLUSION, &gCentreQuery)))
        return 0;
    D3DVIEWPORT9 viewport;
    device->GetViewport(&viewport);
    RECT scissor, centre;
    centre.left = viewport.X + viewport.Width / 2;
    centre.top = viewport.Y + viewport.Height / 2;
    centre.right = centre.left + 1;
    centre.bottom = centre.top + 1;
    DWORD scissorOn, colorWrite, zWrite, stencil;
    device->GetScissorRect(&scissor);
    device->GetRenderState(D3DRS_SCISSORTESTENABLE, &scissorOn);
    device->GetRenderState(D3DRS_COLORWRITEENABLE, &colorWrite);
    device->GetRenderState(D3DRS_ZWRITEENABLE, &zWrite);
    device->GetRenderState(D3DRS_STENCILENABLE, &stencil);
    device->SetScissorRect(&centre);
    device->SetRenderState(D3DRS_SCISSORTESTENABLE, TRUE);
    device->SetRenderState(D3DRS_COLORWRITEENABLE, 0);
    device->SetRenderState(D3DRS_ZWRITEENABLE, FALSE);
    device->SetRenderState(D3DRS_STENCILENABLE, FALSE);
    gCentreQuery->Issue(D3DISSUE_BEGIN);
    draw();
    gCentreQuery->Issue(D3DISSUE_END);
    device->SetScissorRect(&scissor);
    device->SetRenderState(D3DRS_SCISSORTESTENABLE, scissorOn);
    device->SetRenderState(D3DRS_COLORWRITEENABLE, colorWrite);
    device->SetRenderState(D3DRS_ZWRITEENABLE, zWrite);
    device->SetRenderState(D3DRS_STENCILENABLE, stencil);
    DWORD samples = 0;
    while (gCentreQuery->GetData(&samples, sizeof(samples), D3DGETDATA_FLUSH) == S_FALSE) {
    }
    return samples;
}

// One line per draw inside a VATS limb query: what was drawn, how it was set up, and how many samples it passed.
void LogQueryDraw(IDirect3DDevice9* device, const uint8_t* pass, IDirect3DPixelShader9* ps,
                  IDirect3DVertexShader9* vs, DWORD samples) {
    const uint8_t* geometry = pass ? game::PassGeometry(pass) : nullptr;
    const char* name = geometry ? game::GeometryName(geometry) : nullptr;
    float c[4][4] = {};
    device->GetPixelShaderConstantF(0, &c[0][0], 4);
    DWORD s[10] = {};
    static const D3DRENDERSTATETYPE states[] = {D3DRS_ALPHATESTENABLE, D3DRS_ALPHAREF, D3DRS_ALPHAFUNC,
                                                D3DRS_COLORWRITEENABLE, D3DRS_ZENABLE, D3DRS_ZWRITEENABLE,
                                                D3DRS_ZFUNC, D3DRS_CULLMODE, D3DRS_ALPHABLENDENABLE,
                                                D3DRS_STENCILENABLE};
    for (int i = 0; i < 10; ++i)
        device->GetRenderState(states[i], &s[i]);
    Log("VQ pass=%X '%s' skinned=%u ps=%X v%X vs=%X v%X samples=%u at=%u ref=%u af=%u cw=%X z=%u zw=%u zf=%u cull=%u "
        "ab=%u st=%u", pass ? game::PassType(pass) : 0, name ? name : "",
        geometry ? game::GeometryIsSkinned(geometry) : 0, reinterpret_cast<uintptr_t>(ps), Version(ps) & 0xFFFF,
        reinterpret_cast<uintptr_t>(vs), Version(vs) & 0xFFFF, samples, s[0], s[1], s[2], s[3], s[4], s[5], s[6], s[7],
        s[8], s[9]);
    LogVector("c3", c[3]);
    Log("\n");
}

template <typename DrawCall> HRESULT Draw(IDirect3DDevice9* device, UINT firstVertex, DrawCall draw) {
    IDirect3DPixelShader9* ps = nullptr;
    IDirect3DVertexShader9* vs = nullptr;
    device->GetPixelShader(&ps);
    device->GetVertexShader(&vs);
    const uint8_t* pass = game::CurrentPass();
    const bool lighting30 = pass && game::IsMainPass(game::PassType(pass)) && Version(ps) == kPs30 &&
                            Version(vs) == kVs30;
    if (AuditOn()) {
        const uint8_t* geometry = pass ? game::PassGeometry(pass) : nullptr;
        AuditDraw(pass ? game::PassType(pass) : 0, geometry ? game::GeometryName(geometry) : nullptr,
                  Version(ps) == kPs30, vs, ps);
    }
    if (gDump == Dump::kDumping) {
        if (const DWORD samples = pass ? CentreSamples(device, draw) : 0)
            Log("CENTRE %u samples: ", samples);
        LogDraw(device, pass, ps, vs, lighting30, firstVertex);
        if (gInVatsTarget) {
            LogRefraction(device, ps, vs);
            Log("\n");
        }
    }
    const bool queryLog = gInVatsQuery && (gCentreQuery || SUCCEEDED(device->CreateQuery(D3DQUERYTYPE_OCCLUSION, &gCentreQuery)));
    if (queryLog)
        gCentreQuery->Issue(D3DISSUE_BEGIN); // around the real draw: an extra draw would change the game's own count
    HRESULT result;
    if (gMode && lighting30) {
        const Mode& mode = kModes[gMode];
        if (gMode == kObjectColorMode) {
            const uint32_t rgb = ObjectColor(game::PassGeometry(pass));
            const float color[4] = {(rgb >> 16) / 255.0f, (rgb >> 8 & 0xFF) / 255.0f, (rgb & 0xFF) / 255.0f, 1};
            device->SetPixelShaderConstantF(200, color, 1);
        } else {
            device->SetPixelShaderConstantF(200, ColorOf(game::PassType(pass)).rgb, 1);
        }
        device->SetPixelShaderConstantF(201, mode.a, 1);
        device->SetPixelShaderConstantF(202, mode.b, 1);
        device->SetPixelShader(gDebugShader);
        result = draw();
        device->SetPixelShader(ps); // the game tracks the bound shader and skips setting it again
    } else {
        result = draw();
    }
    if (queryLog) {
        gCentreQuery->Issue(D3DISSUE_END);
        DWORD samples = 0;
        while (gCentreQuery->GetData(&samples, sizeof(samples), D3DGETDATA_FLUSH) == S_FALSE) {
        }
        LogQueryDraw(device, pass, ps, vs, samples);
    }
    if (ps)
        ps->Release();
    if (vs)
        vs->Release();
    return result;
}

// While one exists, geometry F8 shows with ShadowLightShader and packed without vertex colours draws with a layout
// without them. By layout and stride, not by the pass: that can be left over from a freed geometry.
class MatchingLayout {
public:
    explicit MatchingLayout(IDirect3DDevice9* device) : device_(device) {
        if (!gStockViewUsed)
            return;
        IDirect3DVertexBuffer9* buffer = nullptr;
        UINT offset = 0, stride = 0;
        device->GetStreamSource(0, &buffer, &offset, &stride);
        if (buffer)
            buffer->Release();
        if (FAILED(device->GetVertexDeclaration(&old_)) || !old_)
            return;
        if (IDirect3DVertexDeclaration9* layout = Find(old_, stride)) {
            gSetDeclaration(device, layout);
            replaced_ = true;
        }
    }
    ~MatchingLayout() {
        if (replaced_)
            gSetDeclaration(device_, old_); // the game skips setting a declaration it set last
        if (old_)
            old_->Release();
    }
    MatchingLayout(const MatchingLayout&) = delete;
    MatchingLayout& operator=(const MatchingLayout&) = delete;

private:
    IDirect3DVertexDeclaration9* Find(IDirect3DVertexDeclaration9* declaration, UINT stride) {
        struct Entry {
            IDirect3DVertexDeclaration9* from; // referenced, so its address is not reused
            UINT stride;
            IDirect3DVertexDeclaration9* to; // null: draws as it is
        };
        // shortcut: 512 pairs of layout and stride, later ones draw as they are; grow it if the log says it is full.
        static Entry entries[512];
        static int count;
        for (int i = 0; i < count; ++i)
            if (entries[i].from == declaration && entries[i].stride == stride)
                return entries[i].to;
        if (count == 512)
            return nullptr;
        Entry& entry = entries[count++];
        entry = {declaration, stride, nullptr};
        declaration->AddRef();
        D3DVERTEXELEMENT9 elements[MAXD3DDECLLENGTH + 1];
        UINT size = MAXD3DDECLLENGTH + 1;
        if (SUCCEEDED(declaration->GetDeclaration(elements, &size)) && DropMissingColor(elements, stride))
            device_->CreateVertexDeclaration(elements, &entry.to);
        if (count == 512)
            Log("Debug view: vertex layout table full\n");
        return entry.to;
    }

    IDirect3DDevice9* device_;
    IDirect3DVertexDeclaration9* old_ = nullptr;
    bool replaced_ = false;
};

HRESULT __stdcall DrawPrimitive(IDirect3DDevice9* device, D3DPRIMITIVETYPE type, UINT start, UINT count) {
    const MatchingLayout layout(device);
    if (!gMode && gDump != Dump::kDumping && !gInVatsQuery && !AuditOn())
        return gDrawPrimitive(device, type, start, count);
    return Draw(device, start, [&] { return gDrawPrimitive(device, type, start, count); });
}

HRESULT __stdcall DrawIndexed(IDirect3DDevice9* device, D3DPRIMITIVETYPE type, INT baseVertex, UINT minIndex,
                              UINT vertices, UINT start, UINT count) {
    const MatchingLayout layout(device);
    if (!gMode && gDump != Dump::kDumping && !gInVatsQuery && !AuditOn())
        return gDrawIndexed(device, type, baseVertex, minIndex, vertices, start, count);
    return Draw(device, baseVertex + minIndex,
                [&] { return gDrawIndexed(device, type, baseVertex, minIndex, vertices, start, count); });
}

HRESULT __stdcall SetDeclaration(IDirect3DDevice9* device, IDirect3DVertexDeclaration9* declaration) {
    if (gDump == Dump::kDumping)
        gDeclarationCaller = __builtin_return_address(0);
    return gSetDeclaration(device, declaration);
}

// DrawTargetToTexture(this, target, queryType, queryMode, drawMode, clearMode, stopRenderTarget), thiscall.
constexpr uintptr_t kVatsDrawTarget = 0x00800F30;
constexpr uintptr_t kVatsDrawCalls[] = {0x008741AF, 0x00874A61, 0x00874A82, 0x00874B0B, 0x00874B36};

void __fastcall VatsDrawTarget(void* self, void*, void* target, int queryType, int queryMode, int drawMode,
                               int clearMode, int stop) {
    ++gVatsDraws;
    // The limb visibility queries (queryMode 1) pick which body parts VATS lets you target. Each one isolates one part,
    // so a frame holds one part: log every query draw, compactly, for the first 80 of each VATS use (a gap of 5 s
    // starts a new one, 4 at most).
    static int sessions, budget;
    static DWORD last;
    bool querying = false;
    if (queryMode) {
        const DWORD now = GetTickCount();
        if (now - last > 5000 && sessions < 4) {
            ++sessions;
            budget = 80;
            Log("VATS limb queries, use %d\n", sessions);
        }
        last = now;
        if (budget > 0) {
            --budget;
            querying = true;
            Log("VQ begin type=%d mode=%d draw=%d clear=%d from %X\n", queryType, queryMode, drawMode, clearMode,
                reinterpret_cast<uintptr_t>(__builtin_return_address(0)));
        }
    }
    gInVatsQuery = querying;
    gInVatsTarget = gDump == Dump::kDumping;
    reinterpret_cast<void(__thiscall*)(void*, void*, int, int, int, int, int)>(kVatsDrawTarget)(
        self, target, queryType, queryMode, drawMode, clearMode, stop);
    gInVatsQuery = gInVatsTarget = false;
    if (querying)
        Log("VQ end\n");
}

void InstallVatsHook() {
    for (uintptr_t call : kVatsDrawCalls) {
        const auto* code = reinterpret_cast<const uint8_t*>(call);
        const uintptr_t target = call + 5 + *reinterpret_cast<const int32_t*>(code + 1);
        if (code[0] != 0xE8 || target != kVatsDrawTarget) {
            Log("Debug view: VATS draw call %X not as expected\n", call);
            continue;
        }
        HookUtils::WriteRelCall(call, &VatsDrawTarget);
    }
}

// False until the renderer has a device.
bool Install() {
    auto* device = static_cast<IDirect3DDevice9*>(game::D3DDevice());
    if (!device)
        return false;
    gInstalled = true;
    IDirect3DPixelShader9* probe = nullptr;
    if (FAILED(device->GetPixelShader(&probe))) { // a pure device keeps no state to read back
        Log("Debug view: the device cannot read back its state: debug view off\n");
        gEnabled = false;
        return false;
    }
    if (probe)
        probe->Release();
    if (FAILED(device->CreatePixelShader(reinterpret_cast<const DWORD*>(kDebugShader), &gDebugShader))) {
        Log("Debug view: creating the debug pixel shader failed: debug view off\n");
        gEnabled = false;
        return false;
    }
    void** vtable = *reinterpret_cast<void***>(device);
    gDrawPrimitive = reinterpret_cast<DrawPrimitiveFn>(vtable[81]);
    gDrawIndexed = reinterpret_cast<DrawIndexedFn>(vtable[82]);
    gSetDeclaration = reinterpret_cast<SetDeclarationFn>(vtable[87]);
    HookUtils::SafeWrite32(reinterpret_cast<uintptr_t>(&vtable[81]), reinterpret_cast<uint32_t>(&DrawPrimitive));
    HookUtils::SafeWrite32(reinterpret_cast<uintptr_t>(&vtable[82]), reinterpret_cast<uint32_t>(&DrawIndexed));
    HookUtils::SafeWrite32(reinterpret_cast<uintptr_t>(&vtable[87]), reinterpret_cast<uint32_t>(&SetDeclaration));
    AuditInstall(vtable);
    InstallVatsHook();
    Log("Debug view: device %X hooked. F4 audits registers, F10 cycles the view of Lighting30 draws, F11 logs the next frame, VATS limb queries log themselves\n",
        reinterpret_cast<uintptr_t>(device));
    return true;
}

bool Pressed(int key, bool& wasDown) {
    const bool down = GetAsyncKeyState(key) & 0x8000;
    const bool pressed = down && !wasDown;
    wasDown = down;
    return pressed;
}

} // namespace

void InitDebugView() {
    gEnabled = GetFileAttributesA("Data\\NVSE\\Plugins\\SinglePassLighting.debug") != INVALID_FILE_ATTRIBUTES;
    if (gEnabled)
        Log("Debug view on (Data\\NVSE\\Plugins\\SinglePassLighting.debug)\n");
}

void DebugViewFrame() {
    if (!gEnabled || (!gInstalled && !Install()))
        return;
    // A frame log spans one MainGameLoop to the next: one frame's draws.
    const int vatsDraws = gVatsDraws;
    gVatsDraws = 0;

    if (gDump == Dump::kDumping) {
        gDump = Dump::kIdle;
        Log("Frame log end, %d VATS target draws in the frame before it\n", vatsDraws);
        game::ShowCornerMessage("Single Pass Lighting: frame logged");
    } else if (gDump == Dump::kArmed) {
        const float* eye = game::EyePosition();
        Log("Frame log start, view mode %d,", gMode);
        LogVector("eye", eye); // the 4th value is past the position
        Log("\n");
        gDump = Dump::kDumping;
    }
    static bool f4, f8, f10, f11;

    game::LogBrokenLightLinks();
    static int sinceSwitch;
    if (Pressed(VK_F8, f8)) {
        if (gOptimize) {
            gStockViewUsed = true;
            gStockView = !gStockView;
            sinceSwitch = 0;
            Log("Debug view: %s lighting shown\n", gStockView ? "stock" : "single-pass");
        }
        game::ShowCornerMessage(!gOptimize   ? "Single Pass Lighting: turned off, F8 has nothing to switch"
                                : gStockView ? "Single Pass Lighting: showing stock lighting"
                                             : "Single Pass Lighting: showing single-pass lighting");
    }
    // Again twice a second or so for geometry attached since.
    if (gStockViewUsed && sinceSwitch++ % 30 == 0)
        game::ShowStockLighting(gStockView);
    if (Pressed(VK_F4, f4))
        game::ShowCornerMessage(AuditToggle() ? "Single Pass Lighting: register audit on (see the log)"
                                              : "Single Pass Lighting: register audit off");
    if (Pressed(VK_F10, f10)) {
        gMode = (gMode + 1) % kModeCount;
        char text[160];
        wsprintfA(text, "Single Pass Lighting view: %s", kModes[gMode].name);
        Log("Debug view mode %d: %s\n", gMode, kModes[gMode].name);
        game::ShowCornerMessage(text);
    }
    if (Pressed(VK_F11, f11) && gDump == Dump::kIdle)
        gDump = Dump::kArmed;
}

} // namespace lighting

#endif // SPL_DEBUG
