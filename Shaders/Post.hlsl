// Post.hlsl — 툰 결정 뒤 처리.
//   Composite: 하늘 그라데이션 → 표시 공간(sRGB 값)으로 잘라 저장
//   Bright   : 블룸 밝은 부분 (1/4 해상도)
//   Blur     : 가우스 (가로·세로)
//   Final    : post_s1.py grade() 그대로 — 블룸 0.3, 분할톤, 리프트, 비네트
// post_s1.py는 PNG(표시 공간 0~1)에 보정을 걸었으므로 여기서도 표시 공간 값으로 계산한다.
#include "Common.hlsli"

struct PVOut
{
    float4 pos : SV_Position;
    float2 uv  : TEXCOORD;
};

PVOut VSFullscreen(uint vid : SV_VertexID)
{
    PVOut o;
    o.uv = float2((vid << 1) & 2, vid & 2);
    o.pos = float4(o.uv * float2(2, -2) + float2(-1, 1), 0, 1);
    return o;
}

Texture2D<float4> Tex(uint index) { return ResourceDescriptorHeap[index]; }

// ── 합성 ────────────────────────────────────────────────────────
float3 SkyGradient(float y)
{
    y = saturate(y);
    return y < 0.45 ? lerp(gFrame.skyBottom, gFrame.skyMid, y / 0.45)
                    : lerp(gFrame.skyMid, gFrame.skyTop, (y - 0.45) / 0.55);
}

// 가로로 긴 붓 자국 칸의 값 (0~1)
float SkyStroke(float2 p)
{
    const float2 ip = floor(p), fp = frac(p);
    float d1 = 1e9;
    float2 id = 0;
    [unroll] for (int y = -1; y <= 1; ++y)
        [unroll] for (int x = -1; x <= 1; ++x)
        {
            const float2 g = float2(x, y);
            const float2 r = g + float2(Hash21(ip + g), Hash21(ip + g + 19.7)) - fp;
            const float d = dot(r, r);
            if (d < d1)
            {
                d1 = d;
                id = ip + g;
            }
        }
    return Hash21(id + 3.7);
}

// 밤하늘의 별. 하늘은 배경 그림이라 별도 화면에 고정한다 (카메라가 돌아도 그대로).
// 화면을 칸으로 나누고 칸마다 별이 하나 있거나 없다. 지평선 쪽(화면 아래)에는 두지 않고, 천천히 깜박인다.
// q = 화면 높이를 1로 본 좌표, y = 0 아래 ~ 1 위.
float3 Stars(float2 q, float y)
{
    if (gFrame.starStrength <= 0)
        return 0;
    const float cells = 30.0;                           // 화면 높이를 30칸으로
    const float2 g = q * cells;
    const float2 id = floor(g);
    const float pick = Hash21(id + 71.3);
    if (pick > 0.22)                                    // 칸의 22%에만 별
        return 0;
    const float2 center = 0.15 + 0.7 * float2(Hash21(id + 5.1), Hash21(id + 9.7));
    const float radius = lerp(0.9, 1.9, Hash21(id + 13.9)) * cells / 900.0;   // 반지름: 화면 높이 900픽셀에서 0.9~1.9픽셀
    const float d = length(frac(g) - center);
    const float twinkle = 0.75 + 0.25 * sin(gFrame.time * lerp(0.6, 1.8, Hash21(id + 23.3)) + pick * 400.0);
    const float bright = lerp(0.25, 0.8, Hash21(id + 31.7));
    const float3 tint = lerp(float3(0.80, 0.88, 1.0), float3(1.0, 0.93, 0.82), Hash21(id + 41.1));   // 푸른 별 ~ 누런 별
    return tint * (smoothstep(radius, radius * 0.35, d) * bright * twinkle * gFrame.starStrength * smoothstep(0.30, 0.62, y));
}

// 하늘. 아케인풍 칠(gFrame.skyPaint)이 켜져 있으면 넓은 붓으로 칠한 띠와 구름을 얹는다.
// 아케인의 배경은 그림이다 (조사 문서 §2.8). 하늘은 배경 그림이므로 화면에 고정한다 — 카메라가 돌아도 그대로다.
// 색은 전부 하늘 그라데이션의 세 색에서 만든다 → 해질녘·밤에도 따라 바뀐다.
float3 Sky(float2 uv)
{
    float y = 1.0 - uv.y;   // 0 아래, 1 위 (목업 world: Window Y 램프 0 / 0.45 / 1)
    const float2 q = float2(uv.x * gFrame.viewportSize.x / gFrame.viewportSize.y, y);
    if (gFrame.skyPaint <= 0)
        return SkyGradient(y) + Stars(q, y);
    // 붓 자국: 칸마다 그라데이션의 위치를 조금 어긋나게 읽는다 → 색이 띠 모양의 면으로 끊긴다
    float2 sp = q * float2(2.4, 9.0);
    sp += 0.35 * (float2(ValueNoise(sp * 0.9 + 3.1), ValueNoise(sp * 0.9 + 17.3)) - 0.5);
    float3 c = SkyGradient(y + (SkyStroke(sp) - 0.5) * 0.09 * gFrame.skyPaint);
    c += Stars(q, y);   // 구름보다 먼저: 구름이 별을 가린다
    // 구름: 큰 덩어리 몇 개. 가장자리는 또렷하게, 위쪽은 밝고 아래쪽은 하늘색 그늘
    const float3 cp = float3(q * float2(1.3, 2.6) + float2(0.37, 0.11), 0.37);
    const float n = Fbm3(cp, 4);
    const float mask = smoothstep(0.575, 0.60, n) * smoothstep(0.12, 0.35, y);
    if (mask > 0)
    {
        const float top = Fbm3(cp + float3(0, 0.10, 0), 4);
        const float3 lit = gFrame.skyBottom * 1.18 + 0.04 * dot(gFrame.skyBottom, kLuma);
        const float3 shade = lerp(gFrame.skyMid, gFrame.skyTop, 0.35);
        c = lerp(c, lerp(shade, lit, smoothstep(-0.02, 0.05, n - top)), mask * 0.85 * gFrame.skyPaint);
    }
    return c;
}

float4 PSComposite(PVOut i) : SV_Target
{
    float4 src = Tex(gFrame.hdrIndex).Load(int3(i.pos.xy, 0));
    // 알파 = 덮임 (지형·물체 1, 하늘 0, 하늘 위에 그은 외곽선은 그 사이) → 하늘은 덮이지 않은 만큼만 보인다.
    // 하늘 픽셀에 더해진 빛 기둥(알파 0)은 그대로 더해진다.
    const float cov = saturate(src.a);
    float3 c = src.rgb;
    if (cov < 1.0)
        c += Sky(i.uv) * (1.0 - cov);
    return float4(saturate(LinearToSrgb(c)), 1);
}

// ── 블룸 ────────────────────────────────────────────────────────
float4 PSBright(PVOut i) : SV_Target
{
    Texture2D<float4> d = Tex(gFrame.displayIndex);
    float2 t = 1.0 / gFrame.viewportSize;
    float3 sum = 0;
    [unroll] for (int y = 0; y < 2; ++y)
        [unroll] for (int x = 0; x < 2; ++x)
        {
            float3 a = d.SampleLevel(gLinearClamp, i.uv + (float2(x, y) - 0.5) * 2 * t, 0).rgb;
            sum += saturate((a - 0.82) / 0.18) * a;
        }
    return float4(sum * 0.25, 1);
}

float4 PSBlur(PVOut i) : SV_Target
{
    Texture2D<float4> s = Tex(gDraw.materialId);           // 원본 번호
    float2 dir = (gDraw.pass == 0 ? float2(1, 0) : float2(0, 1)) * gFrame.bloomTexel;
    float sigma = gFrame.bloomSigma;
    int radius = int(ceil(sigma * 3));
    float3 sum = 0;
    float wsum = 0;
    [loop] for (int k = -radius; k <= radius; ++k)
    {
        float w = exp(-0.5 * k * k / (sigma * sigma));
        sum += s.SampleLevel(gLinearClamp, i.uv + dir * k, 0).rgb * w;
        wsum += w;
    }
    return float4(sum / wsum, 1);
}

float4 PSFinal(PVOut i) : SV_Target
{
    if (gFrame.debugView >= 1 && gFrame.debugView <= 3)
    {
        float2 v = Tex(gFrame.visIndex).Load(int3(i.uv * gFrame.viewportSize, 0)).rg;
        float d = gFrame.debugView == 1 ? v.g : gFrame.debugView == 2 ? Ramp(0.52, 0.42, v.g) : v.r;
        return float4(d.xxx, 1);
    }
    if (gFrame.debugView == 14)   // 확인용: 빛줄기 마스크 (화면 왼쪽 위 정사각형. 빨강 = 좁게 흐린 틈, 초록 = 넓게 흐린 트임)
    {
        const float2 m = i.uv * gFrame.viewportSize / gFrame.viewportSize.y;
        if (m.x < 1.0)
            return float4(Tex(gFrame.shaftMaskIndex).SampleLevel(gLinearClamp, m, 0).rg, 0, 1);
    }
    // 화면 좌표가 아니라 UV로 읽는다: 내부 렌더 해상도가 화면보다 작으면(품질 단계) 여기서 늘어난다. 같은 크기면 픽셀 그대로다.
    float3 a = Tex(gFrame.displayIndex).SampleLevel(gLinearClamp, i.uv, 0).rgb;
    float lum = (a.r + a.g + a.b) / 3.0;
    a += Tex(gFrame.bloomIndex).SampleLevel(gLinearClamp, i.uv, 0).rgb * 0.3;
    a = a * (1 - lum) * float3(0.97, 0.95, 1.05) + a * lum * float3(1.05, 1.01, 0.93);   // 분할톤
    a = 0.03 + a * 0.98;                                                                  // 리프트
    float2 q = (i.uv - 0.5) * 2;
    a *= 1 - 0.14 * saturate(length(q) - 0.55);                                           // 비네트
    return float4(SrgbToLinear(saturate(a)), 1);   // 백버퍼 RTV가 sRGB라 다시 선형으로
}
