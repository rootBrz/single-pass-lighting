// Lighting30 (single-pass) object pixel shaders with up to 19 point lights (17 with specular), rebuilt from the shipped
// SM3000/SM3001/SM3010/SM3011 bytecode (ps_2_x). Those read at most 3 point lights: ps_2_x has 32 constants
// and no relative addressing, so they pick each light through compare chains. Built as ps_3_0 with a loop:
//   SM3000: no defines            diffuse
//   SM3001: SPECULAR              + Blinn specular, as ShadowLightShader draws it (LightSpecular)
//   SM3010: GLOW                  + glow map
//   SM3011: SPECULAR GLOW         + glow map
// Constants (Lighting30Shader::SetupGeometryConstants_Lights and friends):
//   c0 ambient, c1 eye (object space), c3 (alpha scale/test, alpha ref, fog mode, fog mode),
//   c4 glow colour, c20 (default light on, point light count, specular power, default light specular scale),
//   c21 default light colour (w negative: limit the specular, SetLight0 in src/game/shaders.cpp), c22 default light direction (object space; w scales the specular mask),
//   c23 + 2k point light k colour, c24 + 2k point light k position (object space) and radius.
// Main passes always carry the default light (c20.x = 1), so point light k is light index k + 1.
// Copyright (C) 2026 Single Pass Lighting contributors.
// SPDX-License-Identifier: GPL-3.0-only

// Direct3D 9 promises 512 instruction slots for ps_3_0 and leaves more to the driver (tools/shaders/limits.py checks it):
// 17 lights are the most that fit with specular. ShaderLights in src/lighting/light_cap.cpp holds the same numbers.
#if defined(SPECULAR)
#define MAX_POINT_LIGHTS 17
#else
#define MAX_POINT_LIGHTS 19
#endif

// NAN_DEBUG (debug builds only): every normalize of a zero vector and every pow(0, y <= 0) that a GPU may turn into a
// NaN is flagged, and the pixel draws pure white, as a driver that lets NaN through to the screen would show it.
// A driver that turns NaN into black (or fixes 0 * inf) hides it. The maths is otherwise unchanged.
#ifdef NAN_DEBUG
static float gBad = 0;
float3 Norm(float3 v) {
    gBad += dot(v, v) < 1e-30;
    return normalize(v);
}
float Pw(float x, float y) {
    gBad += (x <= 0 && y <= 0);
    return pow(x, y);
}
#else
#define Norm normalize
#define Pw pow
#endif

float4 Ambient : register(c0);
float4 EyePosition : register(c1);
float4 AlphaFog : register(c3);
float4 GlowColor : register(c4);
float4 Toggles : register(c20);
float4 DefaultLightColor : register(c21);
float4 DefaultLightDir : register(c22);
float4 PointLights[2 * MAX_POINT_LIGHTS] : register(c23);

sampler2D BaseMap : register(s0);
sampler2D NormalMap : register(s1);
sampler2D GlowMap : register(s6);

// The vertex colour is centroid and main clamps it: ps_2_x clamps colour inputs to 0-1, ps_3_0 does not. With
// multisampling a triangle seen almost edge-on otherwise extrapolates it far out of range at its edge: a white pixel,
// which bloom spreads into a flash.
struct Input {
    float4 uv : TEXCOORD0;
    float4 color : COLOR0_centroid;
    float3 tangent : TEXCOORD3_centroid;
    float3 binormal : TEXCOORD4_centroid;
    float3 normal : TEXCOORD5_centroid;
    float3 position : TEXCOORD6_centroid;
    float4 fog : TEXCOORD7_centroid;
};

#if defined(SPECULAR)
// One light's specular. On converted geometry (c21.w negative) as ShadowLightShader draws it: faded where the surface
// turns away from the light, and limited (LimitSpecular); without that a strong specular mask under an HDR light
// sparkled white and edges lit from behind shone. Blended geometry and decals, which stock draws with Lighting30
// itself, keep the shipped SM3001/SM3011's specular, which has neither.
float3 LightSpecular(float3 color, float3 dir, float3 viewDir, float3 n, float mask) {
    float facing = dot(n, dir);
    float strength = mask * Pw(saturate(dot(Norm(viewDir + dir), n)), Toggles.z);
    float faded = saturate(facing > 0.2 ? strength : strength * saturate(facing + 0.5));
    return (DefaultLightColor.w < 0 ? faded : strength) * color;
}

// ShadowLightShader clamps the specular of each pass: the default light alone, then the point lights in threes, the
// rest together (SLS2017, SLS2047, SLS2055, SLS2053, SLS2051). The default light with exactly two point lights and no
// glow map takes one pass that does not clamp (SLS2034).
float3 LimitSpecular(float3 specular) {
#if defined(GLOW)
    bool limited = DefaultLightColor.w < 0;
#else
    bool limited = DefaultLightColor.w < 0 && Toggles.y != 2;
#endif
    return limited ? saturate(specular) : specular;
}
#endif

float4 main(Input input) : COLOR0 {
    input.color = saturate(input.color);
    float4 base = tex2D(BaseMap, input.uv.xy);
    if (AlphaFog.x < 1 && base.a - AlphaFog.y < 0)
        discard;
    float4 normalMap = tex2D(NormalMap, input.uv.xy);
    float3 n = Norm(2 * (normalMap.xyz - 0.5));
    float3x3 toTangent = float3x3(Norm(input.tangent), Norm(input.binormal), Norm(input.normal));
    float3 view = mul(toTangent, EyePosition.xyz - input.position);
#ifdef NAN_DEBUG
    gBad += dot(view, view) < 1e-30;
#endif
    float3 viewDir = view * rsqrt(dot(view, view));
    float3 defaultDir = mul(toTangent, DefaultLightDir.xyz);
    bool defaultOn = Toggles.x > 0;

    float3 diffuse = defaultOn ? max(dot(n, defaultDir), 0) * DefaultLightColor.rgb : 0;
#if defined(SPECULAR)
    float3 specular = defaultOn ? LimitSpecular(LightSpecular(DefaultLightColor.rgb * Toggles.w, defaultDir, viewDir,
                                                              n, normalMap.a)) : 0;
#endif

    // Three lights at a time, a component each, which takes far fewer instruction slots than one by one. Unrolled, a
    // branch per three: fxc compiles a dynamically indexed constant array into a compare chain over all of it (it
    // never uses aL addressing in pixel shaders), and flattens a break.
    [unroll] for (int i = 0; i < MAX_POINT_LIGHTS; i += 3) [branch] if (i < Toggles.y) {
        float3 color[3];
        float3 distance2 = 1, radius = 1; // object space
        float3 length2 = 1, facing = 0, viewing = 0; // tangent space, whose axes need not be perpendicular
        [unroll] for (int k = 0; k < 3; ++k) {
            color[k] = 0;
            if (i + k < MAX_POINT_LIGHTS) {
                float4 light = PointLights[2 * (i + k) + 1];
                float3 toLight = light.xyz - input.position;
                float3 dir = mul(toTangent, toLight);
                distance2[k] = dot(toLight, toLight);
                radius[k] = light.w;
                length2[k] = dot(dir, dir);
                facing[k] = dot(n, dir);
                viewing[k] = dot(viewDir, dir);
                color[k] = PointLights[2 * (i + k)].rgb;
            }
        }
#ifdef NAN_DEBUG
        gBad += any(length2 < 1e-30);
#endif
        float3 scale = rsqrt(length2);
        facing *= scale;
        float3 inverse = 1 / radius;
        float3 attenuation = saturate(1 - distance2 * inverse * inverse) * (float3(i, i + 1, i + 2) < Toggles.y);
        float3 lambert = saturate(facing) * attenuation;
        diffuse += lambert.x * color[0] + lambert.y * color[1] + lambert.z * color[2];
#if defined(SPECULAR)
        // LightSpecular for three lights. For unit vectors |view + light|^2 is 2 + 2 dot(view, light).
        float3 half2 = 2 + 2 * viewing * scale;
        float3 highlight = saturate((dot(n, viewDir) + facing) * rsqrt(half2));
#ifdef NAN_DEBUG
        gBad += any(half2 < 1e-30) + (any(highlight <= 0) && Toggles.z <= 0);
#endif
        float3 strength = normalMap.a * exp2(Toggles.z * log2(highlight));
        float3 faded = saturate(facing > 0.2 ? strength : strength * saturate(facing + 0.5));
        strength = (DefaultLightColor.w < 0 ? faded : strength) * attenuation;
        specular += LimitSpecular(strength.x * color[0] + strength.y * color[1] + strength.z * color[2]);
#endif
    }

    float3 lit = diffuse + Ambient.rgb;
#if defined(GLOW)
    // The glow map's colour, as ShadowLightShader (SLS2042: emittance x glow.rgb); the shipped SM3010/SM3011 read
    // only red, which turns a red glow grey. Unclamped in both: with HDR the render target is floating point.
    lit += GlowColor.rgb * tex2D(GlowMap, input.uv.xy).rgb;
#endif
#if defined(SPECULAR)
    float3 result = lit * base.rgb * input.color.rgb + specular * DefaultLightDir.w;
#else
    float3 result = lit * base.rgb * input.color.rgb;
#endif
    float3 fogged = lerp(result, input.fog.rgb, input.fog.w);
    float3 darkened = result * (1 - input.fog.w);
    float3 brightened = lerp(result, 1, input.fog.w);
    float4 color = float4(lerp(lerp(fogged, darkened, AlphaFog.z), brightened, AlphaFog.w), base.a * AlphaFog.x);
#ifdef NAN_DEBUG
    if (gBad > 0)
#ifdef OVERBRIGHT_DEBUG
        return float4(0, 1, 1, 1); // cyan: told apart from white when both markers are on
#else
        return float4(1, 1, 1, 1);
#endif
#endif
#ifdef OVERBRIGHT_DEBUG
    // Debug builds only: paints what could draw white on any GPU. Magenta: the specular of all lights together is
    // above 1 (each group of lights is clamped). Yellow: the lit colour is above 2. Red: the fog weight is outside 0-1.
#if defined(SPECULAR)
    float3 specularOut = specular * DefaultLightDir.w;
#else
    float3 specularOut = 0;
#endif
    if (input.fog.w < 0 || input.fog.w > 1)
        return float4(1, 0, 0, 1);
    if (max(specularOut.r, max(specularOut.g, specularOut.b)) > 1)
        return float4(1, 0, 1, 1);
    if (max(result.r, max(result.g, result.b)) > 2)
        return float4(1, 1, 0, 1);
#endif
    return color;
}
