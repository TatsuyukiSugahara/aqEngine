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
// 法線マップ・metallic/roughness マップ・emissive マップは持たない(t1〜t3 は束ねないので読まない)。
//
// **VS は slot0 の全属性(位置・法線・UV・接線)と slot1 の全属性(I_WORLD0..3・I_COLOR)を必ず使う**。
// DXC は使わない頂点入力を消して残りを詰めるため、途中の属性を使わないとオフセットがずれる(Mac移植設計.md §8-17)。
// 接線は PS で使わないが、そのために出力へ写している。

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
    float4 tangent  : TEXCOORD4;   // 未使用(入力を詰められないよう VS で使うためだけに写す)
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

Texture2D    baseColorTex : register(t0);   // アルベド(無いメッシュは 1x1 の白)
SamplerState samp         : register(s0);

PSInput VSMain(VSInput input)
{
    PSInput o = (PSInput)0;
    float4x4 iworld = float4x4(input.iWorld0, input.iWorld1, input.iWorld2, input.iWorld3);
    float4 worldPos = mul(iworld, float4(input.position, 1.0));
    o.worldPos = worldPos.xyz;
    o.svPos    = mul(projection, mul(view, worldPos));
    // 一様スケール前提で法線を world 空間へ(InstancedSimple.fx / PBRGBuffer.fx と同じ扱い)
    o.N        = normalize(mul((float3x3)iworld, input.normal));
    o.uv       = input.uv;
    o.color    = input.iColor;
    o.tangent  = input.tangent;
    return o;
}

PSOutput PSMain(PSInput input)
{
    // 擬似半透明: dither<1.0 のピクセルをスクリーンスペース ディザで discard
    // 遮る物の透過(PBR_OCCLUDER_FADE の材質のみ。遮る物の透過設計.md)も同じ clip でまとめる
    const bool faded = PBR_OccluderFadeClip(input.svPos.xy, input.worldPos);

    // 基本色 = アルベド × インスタンスの色
    float3 baseColor = baseColorTex.Sample(samp, input.uv).rgb * input.color.rgb;

    // pixelTag: 1=影なし, 2=影あり / +4=デカール非対象(PBR_EncodePixelTag 参照)
    float pixelTag = PBR_EncodePixelTagFaded(faded);

    PSOutput o;
    o.gbuffer0 = float4(baseColor, metallic);
    o.gbuffer1 = float4(normalize(input.N), roughness);
    o.gbuffer2 = float4(input.worldPos, specular);
    o.gbuffer3 = float4(0.0, 0.0, 0.0, pixelTag);
    return o;
}
