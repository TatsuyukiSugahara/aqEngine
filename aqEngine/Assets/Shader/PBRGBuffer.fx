#include "PBRMaterialCB.h"
#include "OccluderFade.h"

// Static mesh 用 PBR G-Buffer パス（MRT 書き込み）。
// GBuffer レイアウト:
//   GBuffer0: baseColor.rgb + metallic
//   GBuffer1: N.xyz + roughness
//   GBuffer2: worldPos.xyz + specular(F0 scale)
//   GBuffer3: emissive*scale + pixelTag

struct VSInput
{
    float3 position : POSITION;
    float3 normal   : NORMAL;
    float2 uv       : TEXCOORD0;
    float4 tangent  : TANGENT;
};

struct PSInput
{
    float4 svPos    : SV_POSITION;
    float3 worldPos : TEXCOORD0;
    float3 N        : TEXCOORD1;
    float3 T        : TEXCOORD2;
    float3 B        : TEXCOORD3;
    float2 uv       : TEXCOORD4;
};

struct PSOutput
{
    float4 gbuffer0 : SV_Target0;  // baseColor.rgb + metallic
    float4 gbuffer1 : SV_Target1;  // N.xyz + roughness
    float4 gbuffer2 : SV_Target2;  // worldPos.xyz + specular(F0 scale)
    float4 gbuffer3 : SV_Target3;  // emissive*scale + pixelTag
};

cbuffer PerDrawCB : register(b0)
{
    float4x4 world;
    float4x4 view;
    float4x4 projection;
};

Texture2D baseColorTex         : register(t0);
Texture2D normalTex            : register(t1);
Texture2D metallicRoughnessTex : register(t2);  // R=metallic, G=roughness
Texture2D emissiveTex          : register(t3);
SamplerState samp              : register(s0);

PSInput VSMain(VSInput input)
{
    PSInput o = (PSInput)0;
    float4 worldPos = mul(world, float4(input.position, 1.0));
    o.worldPos = worldPos.xyz;
    o.svPos    = mul(projection, mul(view, worldPos));

    float3 wN    = normalize(mul((float3x3)world, input.normal));
    float3 wTraw = mul((float3x3)world, input.tangent.xyz);
    float3 wT    = (dot(wTraw, wTraw) > 0.0001) ? normalize(wTraw) : float3(1.0, 0.0, 0.0);
    float3 wB    = cross(wN, wT) * input.tangent.w;
    o.N  = wN;
    o.T  = wT;
    o.B  = wB;
    o.uv = input.uv;
    return o;
}

float3 DecodeNM(float2 rg)
{
    float3 n;
    n.xy = rg * 2.0 - 1.0;
    n.z  = sqrt(saturate(1.0 - dot(n.xy, n.xy)));
    return n;
}

float3 TBNToWorld(float3 tN, float3 T, float3 B, float3 N)
{
    return normalize(tN.x * T + tN.y * B + tN.z * N);
}

PSOutput PSMain(PSInput input)
{
    // 擬似半透明: dither<1.0 のピクセルをスクリーンスペース ディザで discard
    // 遮る物の透過(PBR_OCCLUDER_FADE の材質のみ。遮る物の透過設計.md)も同じ clip でまとめる
    const bool faded = PBR_OccluderFadeClip(input.svPos.xy, input.worldPos);

    float3 baseColor = baseColorTex.Sample(samp, input.uv).rgb;

    float3 N;
    if (PBR_HasNormalMap())
        N = TBNToWorld(DecodeNM(normalTex.Sample(samp, input.uv).rg), input.T, input.B, input.N);
    else
        N = normalize(input.N);

    float mat_metallic  = metallic;
    float mat_roughness = roughness;
    if (PBR_HasMetallicRoughness())
    {
        float2 mr   = metallicRoughnessTex.Sample(samp, input.uv).rg;
        mat_metallic  = mr.r;
        mat_roughness = mr.g;
    }

    float3 emissive = PBR_HasEmissiveMap()
        ? emissiveTex.Sample(samp, input.uv).rgb
        : float3(0.0, 0.0, 0.0);

    // pixelTag: 1=影なし, 2=影あり / +4=デカール非対象（PBR_EncodePixelTag 参照）
    float pixelTag = PBR_EncodePixelTagFaded(faded);

    PSOutput o;
    o.gbuffer0 = float4(baseColor, mat_metallic);
    o.gbuffer1 = float4(N, mat_roughness);
    o.gbuffer2 = float4(input.worldPos, specular);
    o.gbuffer3 = float4(emissive * emissiveScale, pixelTag);
    return o;
}
