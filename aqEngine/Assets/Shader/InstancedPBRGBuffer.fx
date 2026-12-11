#include "PBRMaterialCB.h"
#include "OccluderFade.h"

// インスタンス描画用 PBR G-Buffer パス(MRT 書き込み。インスタンス描画のライティング設計.md)。
// ワールド行列と色は per-instance 頂点ストリーム(slot1)から取る。CPU 側は転置したワールドを
// 4 行(I_WORLD0..3)で渡す(InstancedSimple.fx と同じ。CB 経路と同姿勢になる)。
// GBuffer レイアウトは PBRGBuffer.fx と同じ:
//   GBuffer0: baseColor.rgb + metallic
//   GBuffer1: N.xyz + roughness
//   GBuffer2: worldPos.xyz + specular(F0 scale)
//   GBuffer3: emissive*scale + pixelTag
//
// 法線マップ(t1)・metallic/roughness マップ(t2)は PBRGBuffer.fx と同じ分岐で読む(インスタンス描画のライティング設計.md §9)。
// フラグ(PBR_HasNormalMap / PBR_HasMetallicRoughness)は、マップを読み終えて束ねたときだけ C++ 側が立てる。
// emissive マップは持たない(t3 は束ねないので読まない)。
//
// **VS は slot0 の全属性(位置・法線・UV・接線)と slot1 の全属性(I_WORLD0..3・I_COLOR)を必ず使う**。
// DXC は使わない頂点入力を消して残りを詰めるため、途中の属性を使わないとオフセットがずれる(Mac移植設計.md §8-17)。

struct VSInput
{
    float3 position : POSITION;    // slot0(共有ジオメトリ = VertexData の順)
    float3 normal   : NORMAL;
    float2 uv       : TEXCOORD0;
    float4 tangent  : TANGENT;
    float4 iWorld0  : I_WORLD0;    // slot1(per-instance・転置済みワールドの各行)
    float4 iWorld1  : I_WORLD1;
    float4 iWorld2  : I_WORLD2;
    float4 iWorld3  : I_WORLD3;
    float4 iColor   : I_COLOR;     // slot1(per-instance・RGBA)
};

struct PSInput
{
    float4 svPos    : SV_POSITION;
    float3 worldPos : TEXCOORD0;
    float3 N        : TEXCOORD1;
    float2 uv       : TEXCOORD2;
    float4 color    : TEXCOORD3;
    float3 T        : TEXCOORD4;   // world 空間の接線(u が増える向き)
    float3 B        : TEXCOORD5;   // world 空間の従接線(v が増える向き。cross(N, T) × tangent.w)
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
    float4x4 world;    // 未使用(per-instance の I_WORLD を使う)
    float4x4 view;
    float4x4 projection;
};

Texture2D    baseColorTex         : register(t0);   // アルベド(無いメッシュは 1x1 の白)
Texture2D    normalTex            : register(t1);   // 法線マップ(PBR_HasNormalMap のときだけ読む)
Texture2D    metallicRoughnessTex : register(t2);   // R=metallic, G=roughness(PBR_HasMetallicRoughness のときだけ読む)
SamplerState samp                 : register(s0);

PSInput VSMain(VSInput input)
{
    PSInput o = (PSInput)0;
    float4x4 iworld = float4x4(input.iWorld0, input.iWorld1, input.iWorld2, input.iWorld3);
    float4 worldPos = mul(iworld, float4(input.position, 1.0));
    o.worldPos = worldPos.xyz;
    o.svPos    = mul(projection, mul(view, worldPos));
    // 一様スケール前提で法線・接線を world 空間へ(InstancedSimple.fx / PBRGBuffer.fx と同じ扱い)
    float3 wN    = normalize(mul((float3x3)iworld, input.normal));
    float3 wTraw = mul((float3x3)iworld, input.tangent.xyz);
    float3 wT    = (dot(wTraw, wTraw) > 0.0001) ? normalize(wTraw) : float3(1.0, 0.0, 0.0);
    o.N        = wN;
    o.T        = wT;
    o.B        = cross(wN, wT) * input.tangent.w;
    o.uv       = input.uv;
    o.color    = input.iColor;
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

    // 基本色 = アルベド × インスタンスの色
    float3 baseColor = baseColorTex.Sample(samp, input.uv).rgb * input.color.rgb;

    // 法線(法線マップがあれば接線空間から world へ。PBRGBuffer.fx と同じ)
    float3 N;
    if (PBR_HasNormalMap())
        N = TBNToWorld(DecodeNM(normalTex.Sample(samp, input.uv).rg), input.T, input.B, input.N);
    else
        N = normalize(input.N);

    // metallic / roughness(マップがあればマップの値。無ければ材質の定数)
    float mat_metallic  = metallic;
    float mat_roughness = roughness;
    if (PBR_HasMetallicRoughness())
    {
        float2 mr     = metallicRoughnessTex.Sample(samp, input.uv).rg;
        mat_metallic  = mr.r;
        mat_roughness = mr.g;
    }

    // pixelTag: 1=影なし, 2=影あり / +4=デカール非対象(PBR_EncodePixelTag 参照)
    float pixelTag = PBR_EncodePixelTagFaded(faded);

    PSOutput o;
    o.gbuffer0 = float4(baseColor, mat_metallic);
    o.gbuffer1 = float4(N, mat_roughness);
    o.gbuffer2 = float4(input.worldPos, specular);
    o.gbuffer3 = float4(0.0, 0.0, 0.0, pixelTag);
    return o;
}
