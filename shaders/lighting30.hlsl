// Lighting30 (single-pass) object pixel shaders with up to 19 point lights, rebuilt from the shipped
// SM3000/SM3001/SM3003/SM3010/SM3011 bytecode (ps_2_x). Those read at most 3 point lights: ps_2_x has 32 constants
// and no relative addressing, so they pick each light through compare chains. Built as ps_3_0 with a loop:
//   SM3000: no defines            diffuse
//   SM3001: SPECULAR              + Blinn specular
//   SM3010: GLOW                  + glow map
//   SM3011: SPECULAR GLOW         + glow map
//   SM3003: HAIR                  tinted hair specular, layer map, lookup texture
// Constants (Lighting30Shader::SetupGeometryConstants_Lights and friends):
//   c0 ambient, c1 eye (object space), c2 hair tint, c3 (alpha scale/test, alpha ref, fog mode, fog mode),
//   c4 glow colour, c20 (default light on, point light count, specular power, default light specular scale),
//   c21 default light colour, c22 default light direction (object space; w scales the specular mask),
//   c23 + 2k point light k colour, c24 + 2k point light k position (object space) and radius.
// Main passes always carry the default light (c20.x = 1), so point light k is light index k + 1.
// Copyright (C) 2026 Single Pass Lighting contributors.
// SPDX-License-Identifier: GPL-3.0-only

#define MAX_POINT_LIGHTS 19

float4 Ambient : register(c0);
float4 EyePosition : register(c1);
float4 HairTint : register(c2);
float4 AlphaFog : register(c3);
float4 GlowColor : register(c4);
float4 Toggles : register(c20);
float4 DefaultLightColor : register(c21);
float4 DefaultLightDir : register(c22);
float4 PointLights[2 * MAX_POINT_LIGHTS] : register(c23);

sampler2D BaseMap : register(s0);
sampler2D NormalMap : register(s1);
sampler2D HairLookup : register(s4);
sampler2D LayerMap : register(s5);
sampler2D GlowMap : register(s6);

struct Input {
    float4 uv : TEXCOORD0;
    float4 color : COLOR0;
    float3 tangent : TEXCOORD3_centroid;
    float3 binormal : TEXCOORD4_centroid;
    float3 normal : TEXCOORD5_centroid;
    float3 position : TEXCOORD6_centroid;
    float4 fog : TEXCOORD7_centroid;
};

float4 main(Input input) : COLOR0 {
    float4 base = tex2D(BaseMap, input.uv.xy);
    if (AlphaFog.x < 1 && base.a - AlphaFog.y < 0)
        discard;
    float4 normalMap = tex2D(NormalMap, input.uv.xy);
    float3 n = normalize(2 * (normalMap.xyz - 0.5));
    float3x3 toTangent = float3x3(normalize(input.tangent), normalize(input.binormal), normalize(input.normal));
    float3 view = mul(toTangent, EyePosition.xyz - input.position);
    float3 viewDir = view * rsqrt(dot(view, view));
    float3 defaultDir = mul(toTangent, DefaultLightDir.xyz);
    float specularMask = normalMap.a * DefaultLightDir.w;
    bool defaultOn = Toggles.x > 0;

    float3 diffuse = defaultOn ? max(dot(n, defaultDir), 0) * DefaultLightColor.rgb : 0;
#if defined(HAIR)
    float3 hairNormal = normalize(n * 0.5 + float3(0, 0, 1));
    float3 shifted = normalize(hairNormal + float3(-0.05, 0, 0));
    float3 halfDefault = normalize(viewDir + defaultDir);
    float4 lookupShifted = tex2D(HairLookup, float2(dot(shifted, defaultDir), dot(shifted, halfDefault)));
    float4 lookup = tex2D(HairLookup, float2(dot(hairNormal, defaultDir), dot(hairNormal, halfDefault)));
    float4 layer = tex2D(LayerMap, input.uv.xy);
    float3 tint = 2 * (input.color.y * (HairTint.rgb - 0.5) + 0.5);
    float3 specular = defaultOn ? (tint * lookupShifted.w + lookup.w * 0.7) * DefaultLightColor.rgb *
                                      max(defaultDir.z, 0) * Toggles.w : 0;
#elif defined(SPECULAR)
    float3 specular = defaultOn ? pow(saturate(dot(normalize(viewDir + defaultDir), n)), Toggles.z) *
                                      DefaultLightColor.rgb * Toggles.w : 0;
#endif

    // Unrolled, each light in its own branch: fxc compiles a dynamically indexed constant array into a compare
    // chain over all of it (it never uses aL addressing in pixel shaders), and flattens a break.
    [unroll] for (int i = 0; i < MAX_POINT_LIGHTS; ++i) [branch] if (i < Toggles.y) {
        float3 color = PointLights[2 * i].rgb;
        float4 light = PointLights[2 * i + 1];
        float3 toLight = light.xyz - input.position;
        float distance = sqrt(dot(toLight, toLight));
        // Out of range the attenuation below is 0, so the term adds nothing: skip its normalize and pow.
        // Most of a large mesh lies outside most of its lights, and neighbouring pixels skip together.
        [branch] if (distance < light.w) {
            float attenuation = saturate(distance / light.w);
            attenuation = 1 - attenuation * attenuation;
            float3 dir = normalize(mul(toTangent, toLight));
            diffuse += color * max(saturate(dot(n, dir)) * attenuation, 0);
#if defined(HAIR)
            float hair = pow(1 - saturate(abs(dot(hairNormal, dir) - dot(hairNormal, normalize(viewDir + dir)))), 30) * 0.7;
            specular += color * attenuation * hair * max(dir.z, 0);
#elif defined(SPECULAR)
            specular += color * pow(saturate(dot(normalize(viewDir + dir), n)), Toggles.z) * attenuation;
#endif
        }
    }

    float3 lit = diffuse + Ambient.rgb;
#if defined(GLOW)
    // The glow map's colour, as ShadowLightShader (SLS2042: emittance x glow.rgb); the shipped SM3010/SM3011 read
    // only red, which turns a red glow grey. Unclamped in both: with HDR the render target is floating point.
    lit += GlowColor.rgb * tex2D(GlowMap, input.uv.xy).rgb;
#endif
#if defined(HAIR)
    float3 albedo = lerp(base.rgb, layer.rgb, layer.a) * tint;
    float3 result = lit * albedo + specular * input.color.y * specularMask;
#elif defined(SPECULAR)
    float3 result = lit * base.rgb * input.color.rgb + specular * specularMask;
#else
    float3 result = lit * base.rgb * input.color.rgb;
#endif
    float3 fogged = lerp(result, input.fog.rgb, input.fog.w);
    float3 darkened = result * (1 - input.fog.w);
    float3 brightened = lerp(result, 1, input.fog.w);
    return float4(lerp(lerp(fogged, darkened, AlphaFog.z), brightened, AlphaFog.w), base.a * AlphaFog.x);
}
