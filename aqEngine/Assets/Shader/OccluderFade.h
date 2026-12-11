#ifndef AQ_OCCLUDER_FADE_H
#define AQ_OCCLUDER_FADE_H

// 遮る物の透過(遮る物の透過設計.md)。カメラと注目点を結ぶ線分の周りの円柱に入る画素を、
// Bayer ディザで透かす。LightingCB(b1)を読むため、使うシェーダだけが include する
// (PBRMaterialCB.h には書かない。SkeletalPBRGBuffer.fx / TerrainPBRGBuffer.fx は LightingCB.h を読まない)。
#include "LightingCB.h"
#include "PBRMaterialCB.h"

// PBR_DitherClip の代わりに PS の先頭で呼ぶ。
// フラグ PBR_OCCLUDER_FADE が無い、または occluderParams.x が無効なら PBR_DitherClip と同じ。
// svPos には SV_POSITION.xy、worldPos には画素のワールド位置を渡すこと。
// 戻り値: 透過の不透明度(dither との合成前)が 1 未満だった = 注目点の円柱の、透ける範囲にいた。
// フラグが無い・無効のときは false。clip の動きは戻り値に影響されない。
bool PBR_OccluderFadeClip(float2 svPos, float3 worldPos)
{
    if ((pbrMaterialFlags & PBR_OCCLUDER_FADE) == 0 || occluderParams.x < 0.5)
    {
        PBR_DitherClip(svPos);
        return false;
    }

    float opacity = 1.0;

    float3 C = cameraPosition;
    float3 d = occluderFocus.xyz - C;
    float  L = length(d);
    if (L >= 1e-3)
    {
        float t    = dot(worldPos - C, d) / (L * L);   // 線分上の位置(0 = カメラ、1 = 注目点)
        float tMax = 1.0 - occluderParams.w / L;       // 注目点の手前 focusMargin [m] まで
        if (t > 0.0 && t < tMax)
        {
            float radius = occluderFocus.w;
            float dist   = length(worldPos - (C + d * t));
            float soft   = min(occluderParams.z, radius);
            opacity = lerp(occluderParams.y, 1.0, smoothstep(radius - soft, radius, dist));
        }
    }

    // dither(1 = 不透明)との合成は小さい方。両方 1 なら全画素残す(PBR_DitherClip と同じ早期 return)
    const bool faded = opacity < 1.0;
    float a = min(opacity, dither);
    if (a >= 1.0)
        return faded;

    clip(a - PBR_DitherThreshold(svPos));
    return faded;
}

#endif // AQ_OCCLUDER_FADE_H
