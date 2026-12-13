// Shafts.hlsl — 숲의 빛줄기 (갓레이).
//
// 방식: 빛줄기는 해 방향으로 곧게 뻗으므로, 해 방향으로 내려다본 "틈 무늬" 한 장이면 빛줄기 전체가 정해진다.
//   1) 틈 지도 (Lighting.hlsl PSGapMapRT / PSGapMap): 수관 아래 평면(큐브 지면 + 1.3m)의 각 칸에서 해가 보이는가.
//      실제 잎에 레이를 쏜다 → 바람에 움직인 지금의 수관 그대로다.
//   2) 마스크 (PSShaftBlur): 틈 지도를 두 가지 폭으로 흐린다. 좁게 흐린 값은 잎 사이의 잔 틈을 덩어리로 묶고,
//      넓게 흐린 값은 그 둘레가 얼마나 트였는지를 말한다 (빈터는 빛줄기가 아니라 그냥 밝은 곳이다).
//   3) 빛줄기 (PSShafts): 픽셀마다 시선을 따라가며 "빛줄기 속을 지나온 길이"를 모은다. 표본 위치를 해 방향으로
//      평면까지 옮겨 마스크를 읽는다. 표본 사이 구간은 비등방 필터가 통째로 읽으므로 띠나 잡음이 생기지 않는다.
//      앞에 있는 잎·줄기에서 시선이 끝나므로 빛줄기는 수관 아래 공기에만 보인다 (수관 위로 솟지 않는다).
// 틈 지도와 마스크는 초당 12번만 갱신한다 (Renderer::PassLighting) — 손으로 그린 효과의 박자.
#include "Common.hlsli"

struct PVOut
{
    float4 pos : SV_Position;
    float2 uv  : TEXCOORD;
};

Texture2D<float4> Tex(uint index) { return ResourceDescriptorHeap[index]; }

static const float kMaskTexel = 1.0 / 128.0;   // 틈 지도 한 칸 (LightShafts::kGridSize)

// 틈 지도 → 마스크. pass 0 = 가로 (원본: 틈 지도), 1 = 세로 (원본: 가로로 흐린 것).
//   r = 좁게 흐린 값 (σ 약 20cm), g = 넓게 흐린 값 (σ 약 1.2m)
float2 PSShaftBlur(PVOut i) : SV_Target
{
    Texture2D<float4> src = Tex(gDraw.materialId);
    const bool first = gDraw.pass == 0;
    const float2 dir = first ? float2(kMaskTexel, 0) : float2(0, kMaskTexel);
    float2 sum = 0, wsum = 0;
    [loop] for (int k = -24; k <= 24; ++k)
    {
        const float4 s = src.SampleLevel(gPointClamp, i.uv + dir * k, 0);
        const float2 v = first ? (s.r < 0 ? 1.0 : s.r).xx : s.rg;   // 숲이 아닌 칸(-1)은 트인 곳으로 친다
        const float2 w = exp(-0.5 * k * k / float2(1.6 * 1.6, 9.0 * 9.0));
        sum += v * w;
        wsum += w;
    }
    return sum / wsum;
}

// 마스크 값 → 그 자리가 빛줄기인 정도 (0 ~ 1)
float ShaftShape(float2 m)
{
    // 닫힌 수관 속의 틈만 빛줄기다. 둘레가 트일수록(g) 옅어지고, 빈터에서는 없다.
    return smoothstep(0.34, 0.60, m.r) * (1.0 - smoothstep(0.30, 0.55, m.g));
}

// 1D 노이즈 (빛살): 0 ~ 1
float Noise1(float x)
{
    const float i = floor(x), f = x - i;
    const float u = f * f * (3.0 - 2.0 * f);
    return lerp(Hash21(float2(i, 7.31)), Hash21(float2(i + 1.0, 7.31)), u);
}

static const int   kSteps = 16;
static const float kShaftTop = 2.0;   // 평면 위 이 높이까지 올라가며 사라진다 (수관 속으로 스며든다)
static const float kMoteCell = 0.42;  // 먼지 한 알이 드는 칸의 크기 (m)

float4 PSShafts(PVOut i) : SV_Target
{
    const float3 L = -gFrame.sunDir;
    if (L.y < 0.1)
        return 0;
    const float depth = LoadDepth(int2(i.pos.xy));
    if (depth >= 1.0)
        return 0;   // 하늘 앞에는 그리지 않는다: 빛줄기는 어두운 바탕 앞에서만 보인다 (큐브 가장자리의 빛줄기가 하늘에 떠 보이지 않게)
    const float3 o = gFrame.cameraPos;
    float3 d = WorldFromDepth(i.uv, depth) - o;
    const float tEnd = length(d);
    d /= tEnd;

    // 시선이 큐브 안(옆면 4개)이면서 높이 [큐브 바닥, 평면 + kShaftTop]에 있는 구간
    const float planeY = gFrame.gapPlaneY;
    const float3 mn = gFrame.cubeMin;
    const float3 mx = float3(gFrame.cubeMax.x, planeY + kShaftTop, gFrame.cubeMax.z);
    float t0 = 0, t1 = tEnd;
    [unroll] for (int a = 0; a < 3; ++a)
    {
        if (abs(d[a]) < 1e-6)
        {
            if (o[a] < mn[a] || o[a] > mx[a])
                return 0;
            continue;
        }
        const float ta = (mn[a] - o[a]) / d[a], tb = (mx[a] - o[a]) / d[a];
        t0 = max(t0, min(ta, tb));
        t1 = min(t1, max(ta, tb));
    }
    if (t1 <= t0)
        return 0;

    Texture2D<float4> mask = Tex(gFrame.shaftMaskIndex);
    const float dt = (t1 - t0) / kSteps;
    // 한 걸음 사이에 마스크 좌표가 움직이는 양 → 비등방 필터가 그 구간을 통째로 읽는다
    const float2 stepXZ = (d.xz - L.xz * (d.y / L.y)) * dt;          // 평면 위에서 한 걸음 (m)
    const float2 stepUV = stepXZ / gFrame.gapSize;
    const float stepLen = max(length(stepXZ), 1e-5);
    const float2 across = float2(-stepXZ.y, stepXZ.x) / stepLen;     // 평면 위에서 시선에 수직인 방향
    const float2 acrossUV = across * kMaskTexel;
    const float groundY = planeY - 1.3;
    const float tq = floor(gFrame.time * 12.0) / 12.0;               // 끊기는 시간 (먼지)
    float sum = 0, motes = 0;
    [loop] for (int k = 0; k < kSteps; ++k)
    {
        const float3 p = o + d * (t0 + (k + 0.5) * dt);
        const float2 q = p.xz + L.xz * ((planeY - p.y) / L.y);       // 해 방향으로 평면까지 옮긴 자리
        const float2 uv = (q - gFrame.gapOrigin) / gFrame.gapSize;
        if (any(uv < 0.01) || any(uv > 0.99))
            continue;
        const float shape = ShaftShape(mask.SampleGrad(gAnisoWrap, uv, stepUV, acrossUV).rg);
        // 높이: 수관 속으로 올라가며 사라지고, 땅으로 내려가며 옅어진다 (빛은 수관 바로 아래에서 가장 진하다)
        const float h = (1.0 - smoothstep(planeY + 0.2, planeY + kShaftTop, p.y)) * lerp(0.45, 1.0, saturate((p.y - groundY) / 1.3));
        sum += shape * h;

        // 먼지: 공간을 칸으로 나눠 칸마다 한 알. 알은 제 칸 안에서 천천히 떠다닌다. 시선이 알 가까이를 지나고 그 알이 빛줄기 속이면 반짝인다.
        if (shape > 0.25)
        {
            const float3 cell = floor(p / kMoteCell);
            const float3 r = float3(Hash31(cell), Hash31(cell + 17.3), Hash31(cell + 41.7));
            const float3 drift = 0.12 * sin(tq * (0.25 + 0.3 * r.zxy) + r * 40.0);
            const float3 m = (cell + 0.2 + 0.6 * r) * kMoteCell + drift;
            const float tm = dot(m - o, d);
            const float dist = length(m - (o + d * tm));
            const float size = (0.004 + 0.006 * r.y) + 0.6 * gFrame.pixelScale * tm;   // 알의 반지름: 4~10mm, 화면에서 한 픽셀보다 작아지지 않게
            if (tm > t0 && tm < t1 && dist < size)
                motes = max(motes, shape * h * (0.5 + 0.5 * sin(tq * (1.5 + 2.0 * r.x) + r.z * 30.0)));
        }
    }
    const float through = sum * dt;                                  // 빛줄기 속을 지나온 길이 (m)
    float a = 1.0 - exp(-through * 1.6);
    // 빛살: 빛줄기를 따라 난 가는 줄무늬. 시선에 수직인 좌표로만 정하면 시선을 따라 적분해도 뭉개지지 않는다.
    const float c0 = dot(o.xz + d.xz * t0 + L.xz * ((planeY - (o.y + d.y * t0)) / L.y), across);
    const float streak = 0.6 * Noise1(c0 * 6.0) + 0.4 * Noise1(c0 * 17.0 + 3.7);
    a *= lerp(0.62, 1.12, streak);

    // 표시 공간의 색 (0 ~ 1). 스크린으로 얹힌다: 결과 = 바탕 + 이 색 × (1 - 바탕)
    const float strength = gFrame.beamStrength * gFrame.dayFactor;
    float3 c = float3(1.0, 0.90, 0.66) * (0.62 * a * strength);
    c += float3(1.0, 0.96, 0.82) * (0.55 * motes * strength);
    return float4(c, 0);
}
