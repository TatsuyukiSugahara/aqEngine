#include "MaterialCB.h"

cbuffer VSPSCb : register(b0)
{
    float4x4 world;
    float4x4 view;
    float4x4 project;
};

/**
 * 地面に敷く半透明の円(攻撃の予測円・範囲表示)。単位キューブを薄い板にして描く。
 * params[0] = 色 (rgb) と不透明度 (a)、params[1] = (fill, ringWidth, 0, 0)
 *   fill      : 中心から外へ塗る割合 [0,1]
 *   ringWidth : 輪郭の太さ (円の半径に対する割合)
 */
struct VSInput
{
    float3 position : SV_Position;
    float3 normal : NORMAL0;
    float2 tex : TEXCOORD0;
};

struct PSInput
{
    float4 position : SV_Position;
    float2 local : TEXCOORD1;
};

PSInput VSMain(VSInput input)
{
    PSInput o = (PSInput) 0;
    float4 position = float4(input.position, 1.0f);
    position = mul(world, position);
    position = mul(view, position);
    position = mul(project, position);
    o.position = position;
    o.local = input.position.xz;   // 単位キューブは ±0.5。r = length * 2 で 0〜1
    return o;
}

float4 PSMain(PSInput input) : SV_Target0
{
    const float r = length(input.local) * 2.0f;
    const float fill = saturate(params[1].x);
    const float ringWidth = max(params[1].y, 0.01f);
    const float soft = 0.02f;

    // 円の外 (r >= 1) は必ず 0。箱の側面・辺の筋を出さない
    const float inside = 1.0f - smoothstep(1.0f - soft, 1.0f, r);
    const float ring = smoothstep(1.0f - ringWidth - soft, 1.0f - ringWidth, r);
    const float body = (1.0f - smoothstep(fill - soft, fill, r)) * 0.45f * step(0.0001f, fill);

    const float a = max(ring, body) * inside * params[0].a;
    clip(a - 0.001f);
    return float4(params[0].rgb, a);
}
