#ifndef AQ_LIGHTING_CB_H
#define AQ_LIGHTING_CB_H

#define MAX_POINT_LIGHTS       8
#define MAX_DIRECTIONAL_LIGHTS 4

struct AmbientLight
{
    float3 color;
    float  intensity;
};

struct DirectionalLight
{
    float3 direction;  // world 空間、正規化、光源→シーン方向
    float  intensity;
    float3 color;
    float  pad;
};

struct PointLight
{
    float3 position;
    float  range;
    float3 color;
    float  intensity;
};

cbuffer LightingCB : register(b1)
{
    AmbientLight     ambient;
    DirectionalLight directionals[MAX_DIRECTIONAL_LIGHTS];
    uint             directionalLightCount;
    float            globalSpecularScale;
    uint             _lpad0;
    uint             _lpad1;
    PointLight       pointLights[MAX_POINT_LIGHTS];
    uint             pointLightCount;
    float3           cameraPosition;
    // 遮る物の透過(遮る物の透過設計.md)。cameraPosition(float3)が 16B 境界で終わるので 432B / 448B に置かれる
    float4           occluderFocus;   // xyz = 注目点(ワールド)、w = 半径 [m]
    float4           occluderParams;  // x = 有効なら 1、y = minOpacity、z = edgeSoftness [m]、w = focusMargin [m]
    // トゥーン(トゥーン設計.md)。464B に置かれる
    float4           toonParams;      // x = threshold、y = softness、z = shadowTone、w = detailMix(法線の凹凸を混ぜる割合)
    // トゥーンの金属のハイライト(トゥーン設計.md §8)。480B に置かれる
    float4           toonHighlight;   // x = hThreshold、y = hSoftness、z = intensity、w = whiteMix
};

#endif // AQ_LIGHTING_CB_H
