#ifndef AQ_PIXEL_TAG_H
#define AQ_PIXEL_TAG_H

// GBuffer3.a に書く pixelTag の値の定義と読み方(設計書/トゥーン設計.md)。
// pixelTag はビットの組で、0 は背景(G-Buffer は 0 でクリアされる)。
//   1 = 影を受けない / 2 = 影を受ける(どちらか一方) + 4 = デカール非対象 + 8 = トゥーン + 16 = 透かしの最中
// 書くのは PBRMaterialCB.h の PBR_EncodePixelTag()。読む所は必ずこのヘッダの関数を使う
// (「4.5 以上か」のような値の比較で読むと、ビットを足したときに壊れる)。
// half float は 2048 までの整数を正確に持てるので、31 までは Decode で丸めれば安全に読める。

#define PIXEL_TAG_SHADOW_OFF 1
#define PIXEL_TAG_SHADOW_ON  2
#define PIXEL_TAG_NO_DECAL   4
#define PIXEL_TAG_TOON       8
#define PIXEL_TAG_FADED      16

// GBuffer3.a の値を整数のビットの組に戻す
uint PixelTag_Decode(float a)
{
    return (uint)(a + 0.5);
}

// 背景(何も描かれていない画素)か
bool PixelTag_IsBackground(uint t)
{
    return t == 0;
}

// 影を受ける画素か(下位 2 ビットが 2)
bool PixelTag_ReceivesShadow(uint t)
{
    return (t & 3u) == 2u;
}

// デカール非対象か
bool PixelTag_IsNoDecal(uint t)
{
    return (t & 4u) != 0;
}

// トゥーンの画素か
bool PixelTag_IsToon(uint t)
{
    return (t & 8u) != 0;
}

// 環境光・SSAO・SSR に使う metallic(トゥーンの画素は 0。金属はハイライトだけで見せる。トゥーン設計.md §8)
float PixelTag_SurfaceMetallic(uint t, float metallic)
{
    return PixelTag_IsToon(t) ? 0.0 : metallic;
}

// 遮る物の透過で「透かしの最中」の画素か
bool PixelTag_IsFaded(uint t)
{
    return (t & 16u) != 0;
}

#endif // AQ_PIXEL_TAG_H
