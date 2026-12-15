// UIWaveGauge.fx -- 波ゲージ専用シェーダー (設計書 UI波ゲージ設計.md §3.3 / §3.4)
// 横棒のゲージの中身を「波打って流れる液体」として描く。テクスチャは形の抜き (アルファ) にだけ使う。
// 塗りの割合はクワッドを縮めず PS で切る。長さはすべて高さ基準 (X = uv.x * aspect)。

struct VSIn
{
    float2 position : POSITION;
    float2 uv       : TEXCOORD0;
    float4 color    : COLOR0;
};

struct PSIn
{
    float4 position : SV_POSITION;
    float2 uv       : TEXCOORD0;
    float4 color    : COLOR0;
};

// C++ 側の WaveGaugeCBData (UIRenderPipeline.cpp) と同じ並びにすること (80 bytes)
cbuffer WaveGaugeCB : register(b0)
{
    float4 g_glowColor;     // 流れる光の筋の色 (a は筋の強さ)
    float4 g_trailColor;    // 遅れて減る分の色
    float  g_fill;          // 0〜1。左からの塗りの割合
    float  g_trail;         // 0〜1。g_fill より大きいときだけ、その間を g_trailColor で塗る
    float  g_time;          // 秒 (ゲームが書く)
    float  g_aspect;        // 幅 / 高さ (px)
    float  g_amplitude;     // 筋の上下の振れ幅 (高さに対する割合)
    float  g_frequency;     // 高さ 1 つ分の長さあたりの山の数
    float  g_speed;         // 筋が流れる速さ (高さ 1 つ分の長さ / 秒)
    float  g_streakWidth;   // 筋の太さ (高さに対する割合)
    float  g_corner;        // 両端の丸みの半径 (高さに対する割合)
    float3 g_pad;
};

// === 頂点シェーダー (UISprite.fx と同じ素通し) ===
PSIn VSMain(VSIn v)
{
    PSIn o;
    o.position = float4(v.position, 0.0f, 1.0f);
    o.uv       = v.uv;
    o.color    = v.color;
    return o;
}

// === ピクセルシェーダー ===
Texture2D    gTexture : register(t0);
SamplerState gSampler : register(s0);

static const float TAU = 6.28318530717959f;

// 筋の太さの下限 (C++ の UIWaveGaugeComponent::MIN_STREAK_WIDTH と同じ。0 で割らないため)
static const float MIN_STREAK_WIDTH = 0.005f;

// 地の上下の明るさ (上を明るく、下を暗く)
static const float BASE_TOP_SCALE = 1.15f;
static const float BASE_Y_SLOPE   = 0.45f;

// 上の縁の弱い光 (液面)
static const float SURFACE_HEIGHT    = 0.15f;   // 上の縁から高さの 15%
static const float SURFACE_INTENSITY = 0.15f;   // 足す光の強さ

// 3 本の筋の係数 (周波数の倍率・流れの向きと速さの倍率・位相・強さ)
static const float STREAK_K[3] = { 1.0f,  1.7f, 0.6f  };
static const float STREAK_S[3] = { 1.0f, -0.7f, 1.4f  };
static const float STREAK_P[3] = { 0.0f,  2.1f, 4.2f  };
static const float STREAK_W[3] = { 1.0f,  0.6f, 0.45f };

// 塗りの右端 (fill の手前 0.5 × 高さ) の筋の倍率
static const float EDGE_LENGTH = 0.5f;
static const float EDGE_BOOST  = 1.3f;

float4 PSMain(PSIn p) : SV_TARGET
{
    const float x = p.uv.x;
    const float y = p.uv.y;
    const float aspect = max(g_aspect, 1e-4f);
    const float X = x * aspect;   // 高さ基準の横位置

    // --- 1. 形: テクスチャのアルファ × 角丸の四角の抜き ---
    // 微分 (fwidth) は discard より前に計算する
    float2 halfSize = float2(aspect * 0.5f, 0.5f);
    float  radius   = clamp(g_corner, 0.0f, min(halfSize.x, halfSize.y));
    float2 q        = abs(float2(X, y) - halfSize) - halfSize + radius;
    float  dist     = length(max(q, 0.0f)) + min(max(q.x, q.y), 0.0f) - radius;
    float  aa       = max(fwidth(dist), 1e-5f);              // 縁を 1 px ぶんなめらかにする
    float  roundMask = saturate(0.5f - dist / aa);

    float mask = gTexture.Sample(gSampler, p.uv).a * roundMask;

    // --- 2. 切り ---
    if (x > max(g_fill, g_trail))
        discard;

    if (x > g_fill)
    {
        // fill < x <= trail: 遅れて減る分 (全体の不透明度に従う)
        return float4(saturate(g_trailColor.rgb), saturate(g_trailColor.a * p.color.a * mask));
    }

    // --- 3. 地 ---
    float3 base = p.color.rgb * (BASE_TOP_SCALE - BASE_Y_SLOPE * y);
    base += SURFACE_INTENSITY * saturate(1.0f - y / SURFACE_HEIGHT);

    // --- 4. 筋 ---
    float streakWidth = max(g_streakWidth, MIN_STREAK_WIDTH);
    float flow = g_time * g_speed;   // 高さ基準の長さ
    float glow = 0.0f;
    [unroll]
    for (int i = 0; i < 3; ++i)
    {
        float yc = 0.5f + g_amplitude * sin(TAU * g_frequency * STREAK_K[i] * (X - flow * STREAK_S[i]) + STREAK_P[i]);
        float t  = (y - yc) / streakWidth;
        glow += STREAK_W[i] * exp(-t * t);
    }

    // 塗りの右端は筋を強めて、端が光る見た目にする(端から EDGE_LENGTH の間で 1 → EDGE_BOOST へなめらかに上げ、段を出さない)
    float toEdge = g_fill * aspect - X;
    glow *= lerp(1.0f, EDGE_BOOST, saturate(1.0f - toEdge / EDGE_LENGTH));

    // --- 5. 合成 (UI は AlphaBlend なので非乗算のアルファ) ---
    float3 rgb = base + g_glowColor.rgb * g_glowColor.a * glow;
    float  a   = p.color.a * mask;
    return float4(saturate(rgb), saturate(a));
}
