#include "Lighting.fx"
#include "ShadowSampling.fx"
#include "SkeletalPattern.h"

// SkinnedVertexData layout: position(float3) normal(float3) uv(float2) tangent(float4)
//                           boneWeights(float4) boneIndices(uint4)
struct VSInput
{
    float3 position    : POSITION;
    float3 normal      : NORMAL;
    float2 uv          : TEXCOORD0;
    float4 tangent     : TANGENT;
    float4 boneWeights : BLENDWEIGHT;
    uint4  boneIndices : BLENDINDICES;
};

struct PSInput
{
    float4 svPos    : SV_POSITION;
    float3 worldPos : TEXCOORD0;
    float3 N        : TEXCOORD1;
    float3 T        : TEXCOORD2;
    float3 B        : TEXCOORD3;
    float2 uv       : TEXCOORD4;
    float3 localPos : TEXCOORD5;   // スキンの前の位置 (流れる模様。SkeletalPattern.h)
};

cbuffer PerDrawCB : register(b0)
{
    float4x4 world;
    float4x4 view;
    float4x4 projection;
};

cbuffer BonesCB : register(b4)
{
    float4x4 boneMatrices[128];
};

Texture2D albedoTex   : register(t0);
Texture2D normalTex   : register(t1);
Texture2D specularTex : register(t2);
Texture2D emissiveTex : register(t3);
SamplerState samp     : register(s0);

PSInput VSMain(VSInput input)
{
    PSInput o = (PSInput)0;

    float4 weights = input.boneWeights;
    float weightSum = weights.x + weights.y + weights.z + weights.w;
    weights = (weightSum > 0.0001) ? (weights / weightSum) : float4(1.0, 0.0, 0.0, 0.0);

    // Blend skinning matrices
    float4x4 skinMatrix =
        boneMatrices[input.boneIndices.x] * weights.x +
        boneMatrices[input.boneIndices.y] * weights.y +
        boneMatrices[input.boneIndices.z] * weights.z +
        boneMatrices[input.boneIndices.w] * weights.w;

    float4 skinnedPos    = mul(skinMatrix, float4(input.position, 1.0));
    float3 skinnedNormal = mul((float3x3)skinMatrix, input.normal);
    float3 skinnedTangent = mul((float3x3)skinMatrix, input.tangent.xyz);
    if (abs(skinnedPos.w) < 0.0001)
    {
        skinnedPos     = float4(input.position, 1.0);
        skinnedNormal  = input.normal;
        skinnedTangent = input.tangent.xyz;
    }

    float4 worldPos = mul(world, skinnedPos);
    o.worldPos = worldPos.xyz;
    o.svPos    = mul(projection, mul(view, worldPos));

    float3 wN    = normalize(mul((float3x3)world, skinnedNormal));
    float3 wTraw = mul((float3x3)world, skinnedTangent);
    float3 wT = (dot(wTraw, wTraw) > 0.0001) ? normalize(wTraw) : float3(1.0, 0.0, 0.0);
    float3 wB = cross(wN, wT) * input.tangent.w;

    o.N  = wN;
    o.T  = wT;
    o.B  = wB;
    o.uv = input.uv;
    o.localPos = input.position;
    return o;
}

float4 PSMain(PSInput input) : SV_TARGET
{
    float4 albedoSample = albedoTex.Sample(samp, input.uv);

    float3 N;
    if (HasNormalMap())
    {
        float3 tangentN = DecodeNormalMap(normalTex.Sample(samp, input.uv).rg);
        N = TangentToWorld(tangentN, input.T, input.B, input.N);
    }
    else
    {
        N = normalize(input.N);
    }

    // 流れる模様 (params[4..6]。G-Buffer の PS の _extra[3..5] と CB の同じ位置。スキンのモデルの色設計.md §5.2)
    float3 albedo  = SkPattern_Apply(albedoSample.rgb, input.localPos, params[4], params[5], params[6]);
    float specMask = HasSpecularMap() ? specularTex.Sample(samp, input.uv).r : 1.0;

    float3 emissive = HasEmissiveMap()
        ? emissiveTex.Sample(samp, input.uv).rgb
        : float3(0.0, 0.0, 0.0);

    float4 dirShadow = float4(1.0, 1.0, 1.0, 1.0);
    if (ReceivesShadow())
    {
        if (directionalLightCount > 0) dirShadow.x = SampleShadowForLight(input.worldPos, 0);
        if (directionalLightCount > 1) dirShadow.y = SampleShadowForLight(input.worldPos, 1);
        if (directionalLightCount > 2) dirShadow.z = SampleShadowForLight(input.worldPos, 2);
        if (directionalLightCount > 3) dirShadow.w = SampleShadowForLight(input.worldPos, 3);
    }
    float3 lit = ComputeLightingEx(input.worldPos, N, albedo, specMask,
                                   emissive * emissiveScale, gloss, specularIntensity,
                                   dirShadow);

    // 半透明 (ゴースト等)。MaterialCB (b2) は Lighting.fx -> MaterialCB.h 経由で宣言済み。
    // params[7].x = SkeletalMesh::SetTranslucent(enable, alpha) が載せる不透明度。
    // 既定値 0 のときは何も掛けず従来どおりテクスチャのアルファをそのまま出す
    // (既存の不透明メッシュの見た目を変えないため)。
    float translucentAlpha = params[7].x;
    float alpha = (translucentAlpha > 0.0) ? (albedoSample.a * translucentAlpha) : albedoSample.a;

    return float4(lit, alpha);
}
