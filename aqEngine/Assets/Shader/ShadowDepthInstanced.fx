// インスタンス描画の影(深度のみ)。ShadowDepth.fx の VS の world を per-instance の I_WORLD0..3 に置き換えたもの
// (インスタンス描画のライティング設計.md)。CPU 側は転置したワールドを 4 行で渡す(InstancedSimple.fx と同じ)。
//
// 入力は POSITION(slot0 の先頭)と I_WORLD0..3(slot1 の先頭)だけ。DXC は使わない頂点入力を消して
// 残りを詰めるので、各ストリームの先頭から連続して使う形にしてオフセットのずれを避ける(Mac移植設計.md §8-17)。
// slot1 の I_COLOR は読まない(末尾なので消えてもずれない)。

#include "ShadowCB.h"

cbuffer PerDrawCB : register(b0)
{
    float4x4 world;       // 未使用(per-instance の I_WORLD を使う)
    float4x4 view;        // unused in depth pass
    float4x4 projection;  // unused in depth pass
};

cbuffer ShadowLightCB : register(b2)
{
    uint lightSlice;
    uint _slicePad0;
    uint _slicePad1;
    uint _slicePad2;
};

struct VSInput
{
    float3 position : POSITION;   // slot0(共有ジオメトリ)の先頭
    float4 iWorld0  : I_WORLD0;   // slot1(per-instance・転置済みワールドの各行)の先頭から
    float4 iWorld1  : I_WORLD1;
    float4 iWorld2  : I_WORLD2;
    float4 iWorld3  : I_WORLD3;
};

float4 VSMain(VSInput input) : SV_POSITION
{
    float4x4 iworld = float4x4(input.iWorld0, input.iWorld1, input.iWorld2, input.iWorld3);
    float4 worldPos = mul(iworld, float4(input.position, 1.0));
    float4x4 lvp;
    if      (lightSlice == 1) lvp = lightViewProj[1];
    else if (lightSlice == 2) lvp = lightViewProj[2];
    else if (lightSlice == 3) lvp = lightViewProj[3];
    else                      lvp = lightViewProj[0];
    return mul(lvp, worldPos);
}
