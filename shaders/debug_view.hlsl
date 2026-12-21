// Debug view for Lighting30 draws (src/lighting/debug_view.cpp): replaces the pixel shader of every draw on this
// plugin's Lighting30 shaders, while a debug view mode is on, with one input as colour. c200-c202, which no
// Lighting30 shader reads, pick the input: the result is the sum of each input times its weight.
// Not loaded by Shader Loader: the plugin embeds the compiled shader (shaders/debug_view.pso, built by
// shaders/build.sh) and creates it on the game's device.
// Copyright (C) 2026 Single Pass Lighting contributors.
// SPDX-License-Identifier: GPL-3.0-only

float4 Ambient : register(c0);
float4 AlphaFog : register(c3);
float4 Toggles : register(c20);
float4 DefaultLightColor : register(c21);
float4 DefaultLightDir : register(c22);
float4 PassColor : register(c200);
float4 WeightsA : register(c201); // pass colour, base map, normal map, vertex colour
float4 WeightsB : register(c202); // ambient, ambient + default light (no textures), fog amount, unused

sampler2D BaseMap : register(s0);
sampler2D NormalMap : register(s1);

// lighting30.hlsl's inputs.
struct Input {
    float4 uv : TEXCOORD0;
    float4 color : COLOR0_centroid;
    float3 normal : TEXCOORD5_centroid;
    float4 fog : TEXCOORD7_centroid;
};

float4 main(Input input) : COLOR0 {
    float4 base = tex2D(BaseMap, input.uv.xy);
    // The same alpha test as the real shaders, so cut-out parts stay cut out.
    if (AlphaFog.x < 1 && base.a - AlphaFog.y < 0)
        discard;
    // The default light (the sun outdoors) on the vertex normal: both in object space.
    float3 sun = Toggles.x > 0 ? saturate(dot(normalize(input.normal), DefaultLightDir.xyz)) * DefaultLightColor.rgb : 0;
    float3 rgb = WeightsA.x * PassColor.rgb + WeightsA.y * base.rgb + WeightsA.z * tex2D(NormalMap, input.uv.xy).rgb +
                 WeightsA.w * saturate(input.color.rgb) + WeightsB.x * Ambient.rgb + WeightsB.y * (Ambient.rgb + sun) +
                 WeightsB.z * input.fog.w;
    return float4(rgb, base.a * AlphaFog.x);
}
