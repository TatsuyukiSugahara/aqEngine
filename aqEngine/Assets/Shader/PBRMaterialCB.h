#ifndef AQ_PBR_MATERIAL_CB_H
#define AQ_PBR_MATERIAL_CB_H

// PBR 専用マテリアル CB。MaterialCB.h と排他（同一 register b2 を使用）。
// forward シェーダーは MaterialCB.h を include すること。
#include "MaterialDef.h"
#include "PixelTag.h"

// PBR フラグ（MaterialFlags と同じビット位置を保持する）
#define PBR_HAS_NORMAL             (1u << 0)
#define PBR_HAS_METALLIC_ROUGHNESS (1u << 1)  // t2: R=metallic, G=roughness
#define PBR_HAS_EMISSIVE           (1u << 2)
#define PBR_RECEIVE_SHADOW         (1u << 3)
#define PBR_HAS_SPLATMAP           (1u << 4)  // Terrain 専用
#define PBR_NO_DECAL               (1u << 5)  // セットでデカール非対象 (既定 0 = 受ける)
#define PBR_OCCLUDER_FADE          (1u << 6)  // 注目点とカメラの間にあるとき透かす (OccluderFade.h)
#define PBR_TOON                   (1u << 7)  // 直接光の陰を段に分ける (トゥーン設計.md)

// _extra のうち SkeletalMesh の色の重ね (SetTintColor。rgb = 色、a = 強さ) に使う添字 (Graphics/Lighting.h と同じ値。スキンのモデルの色設計.md)
#define PBR_SKELETAL_TINT_INDEX    6
// _extra のうち SkeletalMesh の流れる模様 (SetPatternParams / SetPatternOffset) に使う先頭の添字 ([3..5]。SkeletalPattern.h)
#define PBR_SKELETAL_PATTERN_INDEX 3

cbuffer PBRMaterialCB : register(b2)
{
    float  metallic;         // [0,1]: 0=誘電体, 1=金属
    float  roughness;        // [0,1]: 0=鏡面, 1=粗面（旧 gloss とは逆）
    float  emissiveScale;
    uint   pbrMaterialFlags;
    float  specular;         // 誘電体 F0 スケール（0.5 → F0=0.04）
    float  dither;           // [0,1]: 1=不透明, 0=透明（スクリーンスペース ディザで擬似半透明）
    float2 _pad0;
    float4 _extra[7];        // Phase 2: subsurface, anisotropic, sheen, clearcoat...
};
// sizeof = 16 + 16 + 7*16 = 144 bytes（MaterialCBData と同サイズ）

bool PBR_HasNormalMap()         { return (pbrMaterialFlags & PBR_HAS_NORMAL)             != 0; }
bool PBR_HasMetallicRoughness() { return (pbrMaterialFlags & PBR_HAS_METALLIC_ROUGHNESS)  != 0; }
bool PBR_HasEmissiveMap()       { return (pbrMaterialFlags & PBR_HAS_EMISSIVE)            != 0; }
bool PBR_ReceivesShadow()       { return (pbrMaterialFlags & PBR_RECEIVE_SHADOW)          != 0; }
bool PBR_HasSplatMap()          { return (pbrMaterialFlags & PBR_HAS_SPLATMAP)            != 0; }
bool PBR_ReceivesDecal()        { return (pbrMaterialFlags & PBR_NO_DECAL)               == 0; }
bool PBR_IsToon()               { return (pbrMaterialFlags & PBR_TOON)                   != 0; }

// GBuffer3.a に書く pixelTag を生成する。
//   影: 1=シャドウなし, 2=シャドウあり / +4 = デカール非対象 / +8 = トゥーン
// 値の定義とデコードは PixelTag.h(PixelTag_* 関数)。読む側はそれを使うこと。
float PBR_EncodePixelTag()
{
    float tag = PBR_ReceivesShadow() ? 2.0 : 1.0;
    if (!PBR_ReceivesDecal()) tag += 4.0;
    if (PBR_IsToon())         tag += 8.0;
    return tag;
}

// PBR_EncodePixelTag に「透かしの最中」の +16 を足した pixelTag。
// faded は PBR_OccluderFadeClip の戻り値(透過の不透明度が 1 未満の範囲にいたか)を渡す。
float PBR_EncodePixelTagFaded(bool faded)
{
    return PBR_EncodePixelTag() + (faded ? 16.0 : 0.0);
}

// ディファードでは半透明を直接書けないため、dither(=不透明度) に応じてピクセルを
// 確率的に discard し擬似半透明を表現する（4x4 Bayer スクリーンスペース ディザ）。
// svPos には SV_POSITION.xy（ピクセル座標）を渡すこと。
// dither>=1.0 で全ピクセル残し、dither<=0.0 で全ピクセル破棄。
// 4x4 Bayer の閾値 [0,1] を返す。svPos には SV_POSITION.xy を渡すこと。
float PBR_DitherThreshold(float2 svPos)
{
    const float thresholds[16] = {
         0.5 / 16.0,  8.5 / 16.0,  2.5 / 16.0, 10.5 / 16.0,
        12.5 / 16.0,  4.5 / 16.0, 14.5 / 16.0,  6.5 / 16.0,
         3.5 / 16.0, 11.5 / 16.0,  1.5 / 16.0,  9.5 / 16.0,
        15.5 / 16.0,  7.5 / 16.0, 13.5 / 16.0,  5.5 / 16.0
    };

    uint ix = ((uint)svPos.x) & 3u;
    uint iy = ((uint)svPos.y) & 3u;
    return thresholds[iy * 4u + ix];
}

void PBR_DitherClip(float2 svPos)
{
    if (dither >= 1.0)
        return;

    clip(dither - PBR_DitherThreshold(svPos));
}

#endif // AQ_PBR_MATERIAL_CB_H
