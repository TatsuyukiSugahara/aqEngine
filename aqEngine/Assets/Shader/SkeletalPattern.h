#ifndef AQ_SKELETAL_PATTERN_H
#define AQ_SKELETAL_PATTERN_H

// スキンのモデルの流れる模様(立体の水玉。スキンのモデルの色設計.md §5)。
// SkeletalPBRGBuffer.fx(_extra[3..5])と SkeletalModelLit.fx(params[4..6])が、CB の同じ位置の値を渡す。
//   p0 = (radius: セルに対する半径の割合 (0, 0.5], softness: 縁のぼかし [0, 0.25], 0, 0)
//   p1 = (模様の色 rgb, 強さ。0 なら模様なし)
//   p2 = (流れの量 offset xyz [m], cellSize [m])
// localPos はスキンの前の位置(骨の休みの姿勢のモデル空間)。q = (localPos - offset) / cellSize の格子の各セルに球を 1 つ置き、
// 中心はセルの 0.25〜0.75、半径は radius × 0.6〜1.0(セルの番号のハッシュで決める)。radius + softness が 0.75 以下なので、近い 27 セルで足りる。

// 整数のハッシュ(pcg3d)。セルの番号から 3 つの乱数を作る
uint3 SkPattern_Hash(uint3 v)
{
    v = v * 1664525u + 1013904223u;
    v.x += v.y * v.z;
    v.y += v.z * v.x;
    v.z += v.x * v.y;
    v ^= v >> 16u;
    v.x += v.y * v.z;
    v.y += v.z * v.x;
    v.z += v.x * v.y;
    return v;
}

// 模様の濃さ [0, 1]
float SkPattern_Mask(float3 localPos, float4 p0, float4 p2)
{
    const float  cellSize = max(p2.w, 1e-4);
    const float3 q        = (localPos - p2.xyz) / cellSize;
    const float3 base     = floor(q);
    const float  softness = max(p0.y, 1e-4);

    float mask = 0.0;
    [loop] for (int z = -1; z <= 1; ++z)
    {
        [loop] for (int y = -1; y <= 1; ++y)
        {
            [loop] for (int x = -1; x <= 1; ++x)
            {
                const float3 cell   = base + float3(x, y, z);
                const uint3  h      = SkPattern_Hash(uint3(int3(cell) + 32768));
                const float3 r      = float3(h & 0xFFFFFFu) / 16777216.0;
                const float3 center = cell + 0.25 + 0.5 * r;
                const float  radius = p0.x * (0.6 + 0.4 * (float(h.x >> 24u) / 255.0));
                mask = max(mask, saturate((radius - length(q - center)) / softness));
            }
        }
    }
    return mask;
}

// テクスチャの色に模様を重ねる。目のような暗い所(明るさ 0.15〜0.35 で 0 → 1)には重ねない
float3 SkPattern_Apply(float3 baseColor, float3 localPos, float4 p0, float4 p1, float4 p2)
{
    if (p1.w <= 0.0)
        return baseColor;

    const float luma = dot(baseColor, float3(0.299, 0.587, 0.114));
    const float k    = SkPattern_Mask(localPos, p0, p2) * saturate(p1.w) * smoothstep(0.15, 0.35, luma);
    return lerp(baseColor, p1.rgb, k);
}

#endif // AQ_SKELETAL_PATTERN_H
