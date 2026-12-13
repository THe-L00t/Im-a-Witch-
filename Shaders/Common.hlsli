// Common.hlsli — 바인드리스 접근, 디오라마 큐브 클리핑, 회화풍 툰 셰이딩 공통 함수.
// 셰이딩 기준: 기술/회화풍_셰이딩_계획.md (이전 기준이던 s1 목업 규칙을 대체한다).
#ifndef WITCH_COMMON_HLSLI
#define WITCH_COMMON_HLSLI

#include "Shared.hlsli"

ConstantBuffer<DrawConstants>  gDraw  : register(b0);
ConstantBuffer<FrameConstants> gFrame : register(b1);

SamplerState           gLinearWrap   : register(s0);
SamplerState           gLinearClamp  : register(s1);
SamplerState           gPointClamp   : register(s2);
SamplerComparisonState gShadowSampler : register(s3);
SamplerState           gAnisoWrap    : register(s4);   // 재질 텍스처 (밉 + 비등방 8)

static const float3 kUp = float3(0, 1, 0);
static const float3 kLuma = float3(0.2126, 0.7152, 0.0722);

float3 SrgbToLinear(float3 c) { return select(c <= 0.04045, c / 12.92, pow((c + 0.055) / 1.055, 2.4)); }
float3 LinearToSrgb(float3 c) { c = max(c, 0); return select(c <= 0.0031308, c * 12.92, 1.055 * pow(c, 1.0 / 2.4) - 0.055); }
float3 Hex(uint rgb) { return SrgbToLinear(float3((rgb >> 16) & 255, (rgb >> 8) & 255, rgb & 255) / 255.0); }
float3 UnpackColor(uint c) { return float3(c & 255, (c >> 8) & 255, (c >> 16) & 255) / 255.0; }
float  Ramp(float a, float b, float x) { return saturate((x - a) / (b - a)); }   // Blender 색 램프 (선형 두 점)

// ── 디오라마 큐브 ───────────────────────────────────────────────
// 옆면 4개와 바닥만 자른다. 윗면은 열려 있다 (높은 나무도 위가 잘리지 않음).
bool OutsideCube(float3 p)
{
    return p.x < gFrame.cubeMin.x || p.x > gFrame.cubeMax.x ||
           p.z < gFrame.cubeMin.z || p.z > gFrame.cubeMax.z ||
           p.y < gFrame.cubeMin.y;
}
void ClipToCube(float3 p) { if (OutsideCube(p)) discard; }

// 카메라에서 p로 가는 시선이 큐브에 들어온 면의 바깥 법선 (단면을 칠할 때 그 면 방향으로 빛을 받는다).
float3 CubeEntryNormal(float3 p)
{
    float3 o = gFrame.cameraPos;
    float3 d = p - o;
    float tx = -1e30, tz = -1e30;
    if (abs(d.x) > 1e-6) tx = min((gFrame.cubeMin.x - o.x) / d.x, (gFrame.cubeMax.x - o.x) / d.x);
    if (abs(d.z) > 1e-6) tz = min((gFrame.cubeMin.z - o.z) / d.z, (gFrame.cubeMax.z - o.z) / d.z);
    if (tx > tz) return float3(d.x > 0 ? -1 : 1, 0, 0);
    return float3(0, 0, d.z > 0 ? -1 : 1);
}

// 시선이 큐브에 들어온 점 (잘린 고체 단면의 실제 위치). p = 카메라에서 보이는 뒷면 위의 점.
float3 CubeEntryPoint(float3 p)
{
    float3 o = gFrame.cameraPos;
    float3 d = p - o;
    float t = 0;
    if (abs(d.x) > 1e-6) t = max(t, min((gFrame.cubeMin.x - o.x) / d.x, (gFrame.cubeMax.x - o.x) / d.x));
    if (abs(d.z) > 1e-6) t = max(t, min((gFrame.cubeMin.z - o.z) / d.z, (gFrame.cubeMax.z - o.z) / d.z));
    return o + d * min(t, 1.0);
}

// 큐브 안에서 출발한 레이가 큐브를 나가는 거리 (위는 그림자 높이까지). 그 너머의 가림은 세지 않는다
// = 목업처럼 큐브 밖은 없는 것으로 친다 (불리언 절단과 같은 결과).
float CubeExitDistance(float3 o, float3 d)
{
    float3 mn = gFrame.cubeMin, mx = gFrame.cubeMax;
    float t = 1e9;
    [unroll] for (int k = 0; k < 3; ++k)
    {
        if (abs(d[k]) > 1e-7)
            t = min(t, max((mn[k] - o[k]) / d[k], (mx[k] - o[k]) / d[k]));
    }
    return max(t, 0.0);
}

// ── 화면 ────────────────────────────────────────────────────────
float3 WorldFromDepth(float2 uv, float depth)
{
    float4 ndc = float4(uv.x * 2 - 1, 1 - uv.y * 2, depth, 1);
    float4 w = mul(ndc, gFrame.invViewProj);
    return w.xyz / w.w;
}

float LoadDepth(int2 px)
{
    Texture2D<float> d = ResourceDescriptorHeap[gFrame.depthIndex];
    return d.Load(int3(clamp(px, int2(0, 0), int2(gFrame.viewportSize) - 1), 0));
}

float3 PixelWorld(int2 px) { return WorldFromDepth((px + 0.5) / gFrame.viewportSize, LoadDepth(px)); }

// ── 자원 ────────────────────────────────────────────────────────
GpuMaterial LoadMaterial(uint id)
{
    StructuredBuffer<GpuMaterial> mats = ResourceDescriptorHeap[gFrame.materialBufferIndex];
    return mats[id];
}

float HeightTexel(int2 t)
{
    Texture2D<float> h = ResourceDescriptorHeap[gFrame.heightmapIndex];
    t = clamp(t, int2(0, 0), int2(gFrame.heightmapWidth - 1, gFrame.heightmapHeight - 1));
    return h.Load(int3(t, 0));
}

// Heightfield::SampleHeight와 같은 식 (셀을 (0,0)-(1,1) 대각선으로 나눈 삼각형 보간).
float TerrainHeight(float2 xz)
{
    float2 t = (xz - gFrame.heightOrigin) / gFrame.heightCellSize;
    float2 i = floor(t);
    float2 f = t - i;
    int2 c = int2(i);
    float h00 = HeightTexel(c), h10 = HeightTexel(c + int2(1, 0));
    float h01 = HeightTexel(c + int2(0, 1)), h11 = HeightTexel(c + int2(1, 1));
    if (f.y > f.x)
        return h00 + f.y * (h01 - h00) + f.x * (h11 - h01);
    return h00 + f.x * (h10 - h00) + f.y * (h11 - h10);
}

float2 HeightUV(float2 xz)
{
    return ((xz - gFrame.heightOrigin) / gFrame.heightCellSize + 0.5) / float2(gFrame.heightmapWidth, gFrame.heightmapHeight);
}

float WaterLevel(float2 xz)
{
    Texture2D<float> w = ResourceDescriptorHeap[gFrame.waterLevelIndex];
    return w.SampleLevel(gLinearClamp, HeightUV(xz), 0);
}

float4 GroundColor(float2 xz)   // rgb = 지면 색, a = 숲 밀도 (갓레이: 둘레 수관 덮임이 높은 숲에서만. 탁 트인 곳·외딴 나무 = 0)
{
    Texture2D<float4> g = ResourceDescriptorHeap[gFrame.groundColorIndex];
    return g.SampleLevel(gLinearClamp, HeightUV(xz), 0);
}

// 지면의 색조: 지면 색 지도는 풀 아래 흙색이라 아주 어둡다 → 밝기는 버리고 색조만 쓴다 (풀밭 = 올리브, 흙길 = 갈색).
float3 GroundHue(float2 xz)
{
    float3 g = GroundColor(xz).rgb;
    return g / max(max(g.r, g.g), max(g.b, 1e-4));
}

// 액체 지도 (높이맵과 같은 격자, RGBA8). 수면 높이 지도가 '어디에 얼마나 높이'를, 이 지도가 '무엇이 어디로'를 준다.
//   r·g = 흐름 속도 x·z (128 = 멈춤, 1 ~ 255 = -kFlowMax ~ +kFlowMax m/s)
//   b   = 종류 (0 = 물, 255 = 용암)
//   a   = 용암의 빛이 닿는 정도 (렌더러가 종류에서 계산해 넣는다 — 맵에는 그리지 않는다)
static const float kFlowMax = 2.0;
float4 LiquidMap(float2 xz)
{
    Texture2D<float4> t = ResourceDescriptorHeap[gFrame.liquidMapIndex];
    return t.SampleLevel(gLinearClamp, HeightUV(xz), 0);
}
float2 LiquidFlow(float4 liquid) { return (liquid.rg * 255.0 - 128.0) / 127.0 * kFlowMax; }

// ── 노이즈 (질감 색면용) ─────────────────────────────────────────
float Hash21(float2 p)
{
    p = frac(p * float2(123.34, 456.21));
    p += dot(p, p + 45.32);
    return frac(p.x * p.y);
}
float ValueNoise(float2 p)
{
    float2 i = floor(p), f = frac(p);
    float2 u = f * f * (3.0 - 2.0 * f);
    float a = Hash21(i), b = Hash21(i + float2(1, 0)), c = Hash21(i + float2(0, 1)), d = Hash21(i + float2(1, 1));
    return lerp(lerp(a, b, u.x), lerp(c, d, u.x), u.y);
}
float Hash31(float3 p)
{
    p = frac(p * 0.1031);
    p += dot(p, p.zyx + 31.32);
    return frac((p.x + p.y) * p.z);
}
float ValueNoise3(float3 p)
{
    float3 i = floor(p), f = frac(p);
    float3 u = f * f * (3.0 - 2.0 * f);
    float n000 = Hash31(i), n100 = Hash31(i + float3(1, 0, 0)), n010 = Hash31(i + float3(0, 1, 0)), n110 = Hash31(i + float3(1, 1, 0));
    float n001 = Hash31(i + float3(0, 0, 1)), n101 = Hash31(i + float3(1, 0, 1)), n011 = Hash31(i + float3(0, 1, 1)), n111 = Hash31(i + float3(1, 1, 1));
    return lerp(lerp(lerp(n000, n100, u.x), lerp(n010, n110, u.x), u.y),
                lerp(lerp(n001, n101, u.x), lerp(n011, n111, u.x), u.y), u.z);
}
// Blender 노이즈 텍스처의 Fac 비슷하게: 0.5 주변에 모이는 fBm (detail ≈ 옥타브 수)
float Fbm3(float3 p, int octaves)
{
    float sum = 0, amp = 0.5, norm = 0;
    for (int k = 0; k < octaves; ++k)
    {
        sum += ValueNoise3(p) * amp;
        norm += amp;
        amp *= 0.5;
        p = p * 2.03 + 17.1;
    }
    return sum / norm;
}

// 기울기 노이즈 (값 노이즈와 달리 격자 모양이 비치지 않는다). 0~1, 0.5 주변에 모인다.
float3 Hash33(float3 p)
{
    p = frac(p * float3(0.1031, 0.1030, 0.0973));
    p += dot(p, p.yxz + 33.33);
    return frac((p.xxy + p.yxx) * p.zyx) * 2.0 - 1.0;
}
float GradNoise3(float3 p)
{
    float3 i = floor(p), f = frac(p);
    float3 u = f * f * f * (f * (f * 6.0 - 15.0) + 10.0);
    float n000 = dot(Hash33(i), f), n100 = dot(Hash33(i + float3(1, 0, 0)), f - float3(1, 0, 0));
    float n010 = dot(Hash33(i + float3(0, 1, 0)), f - float3(0, 1, 0)), n110 = dot(Hash33(i + float3(1, 1, 0)), f - float3(1, 1, 0));
    float n001 = dot(Hash33(i + float3(0, 0, 1)), f - float3(0, 0, 1)), n101 = dot(Hash33(i + float3(1, 0, 1)), f - float3(1, 0, 1));
    float n011 = dot(Hash33(i + float3(0, 1, 1)), f - float3(0, 1, 1)), n111 = dot(Hash33(i + float3(1, 1, 1)), f - float3(1, 1, 1));
    float n = lerp(lerp(lerp(n000, n100, u.x), lerp(n010, n110, u.x), u.y),
                   lerp(lerp(n001, n101, u.x), lerp(n011, n111, u.x), u.y), u.z);
    return saturate(n * 0.9 + 0.5);
}
float GradFbm3(float3 p)   // 두 옥타브
{
    return GradNoise3(p) * 0.67 + GradNoise3(p * 2.03 + 17.1) * 0.33;
}

// ── 붓결 ────────────────────────────────────────────────────────
// 붓으로 찍은 얼룩: 노이즈를 부드러운 3단(어두운 자국 / 바탕 / 밝은 자국)으로 나눈 값, -1 ~ +1.
// 연속으로 흐르는 얼룩이 아니라 경계가 있는 자국이라야 붓질로 읽힌다. 경계는 부드럽게 둔다.
float Dab(float3 p)
{
    float n = GradFbm3(p);
    return smoothstep(0.42, 0.47, n) + smoothstep(0.53, 0.58, n) - 1.0;
}
// 큰 자국 70% + 작은 자국 30%. p = 좌표 × 재질 brushScale.
float BrushField(float3 p)
{
    return 0.7 * Dab(p) + 0.3 * Dab(p * 2.7 + 11.3);
}

// ── 붓 면 (아케인풍 칠) ─────────────────────────────────────────
// 표면을 붓 자국 크기의 칸으로 나눈다. 칸 하나는 한 번의 붓질 = 한 가지 색·한 방향의 면으로 칠한다 (툰 결정 패스).
// 아케인의 텍스처는 "모양이 분명한 큰 붓 자국"으로 칠해져 있고, 곡면이 각진 면들로 나뉘어 보인다 (조사 문서 §2.3, §2.11).
//   p = 물체 좌표 × 재질 strokeScale (한 축을 줄여 넣으면 그 축으로 길쭉한 칸이 된다).
//   h = 칸마다 다른 값 (0~1), edge = 칸 경계에서 0, 안쪽으로 갈수록 1, center = 그 칸의 중심 (p와 같은 좌표).
// 칸은 물체 좌표의 흩은 격자점에 가장 가까운 영역(보로노이)이다. 좌표를 노이즈로 조금 흔들어 경계가 자로 그은 선이 되지 않게 한다
// (많이 흔들면 얼룩무늬처럼 둥글어진다 — 붓 자국은 각져야 한다).
void StrokeCell(float3 p, out float h, out float edge, out float3 center)
{
    p += 0.10 * (float3(GradNoise3(p * 1.7 + 5.3), GradNoise3(p * 1.7 + 23.1), GradNoise3(p * 1.7 + 47.9)) - 0.5) * 2.0;
    const float3 ip = floor(p), fp = frac(p);
    float d1 = 1e9, d2 = 1e9;
    float3 id = 0;
    center = p;
    [loop] for (int z = -1; z <= 1; ++z)
        [loop] for (int y = -1; y <= 1; ++y)
            [loop] for (int x = -1; x <= 1; ++x)
            {
                const float3 g = float3(x, y, z);
                const float3 r = g + (Hash33(ip + g) * 0.5 + 0.5) - fp;
                const float d = dot(r, r);
                if (d < d1)
                {
                    d2 = d1;
                    d1 = d;
                    id = ip + g;
                    center = p + r;
                }
                else if (d < d2)
                    d2 = d;
            }
    h = Hash31(id * 1.37 + 11.5);
    edge = saturate((sqrt(d2) - sqrt(d1)) * 2.5);
}

// 붓 자국의 방향 (아케인: 붓 자국은 형태를 따라간다 — 널·보는 길이 방향, 팔다리는 뻗은 방향, 벽은 위아래, 지붕은 경사).
//   flow = 정점이 가진 붓·결 방향 (물체 좌표. 0이면 없음), n = 물체 좌표의 법선.
//   방향이 있으면 그 방향(면 위로 눕힌 것)으로, 없으면 "면 위에서 위쪽을 가리키는 방향"으로 칸을 k배 길쭉하게 만든다.
//   위·아래를 보는 면에 방향이 없으면 늘이지 않는다.
//   u = 늘이는 축, s = 그 축으로 좌표를 줄이는 비율 (StrokeSquash / StrokeUnsquash에 넘긴다).
float3 UnpackFlow(uint f)
{
    if ((f >> 30) == 0)
        return 0.0.xxx;
    return normalize(float3(f & 1023, (f >> 10) & 1023, (f >> 20) & 1023) / 1023.0 * 2.0 - 1.0);
}
void StrokeAxis(float3 n, float3 flow, float k, out float3 u, out float s)
{
    const float3 along = flow - n * dot(flow, n);
    const float la = length(along);
    if (la > 0.2)
    {
        u = along / la;
        s = 1.0 / k;
        return;
    }
    u = kUp - n * n.y;
    const float l = length(u);
    u /= max(l, 1e-4);
    s = 1.0 - (1.0 - 1.0 / k) * smoothstep(0.3, 0.6, l);
}
float3 StrokeSquash(float3 p, float3 u, float s)   { return p - u * (dot(p, u) * (1.0 - s)); }
float3 StrokeUnsquash(float3 q, float3 u, float s) { return q + u * (dot(q, u) * (1.0 / s - 1.0)); }

// ── 붓 자국 그림 ────────────────────────────────────────────────
// 칸마다 실제 붓 자국 하나를 찍는다 (사용자 지시 2026-12-14. 그림은 사용자가 고른 실제 붓 자국들 — Assets/Textures/BrushStrokes).
//   "칸 하나 = 붓질 한 번 = 한 가지 색·한 방향의 면"은 그대로다. 달라지는 것은 칸의 모양이다:
//   각진 다각형이 아니라 그 붓 자국의 모양(끊기는 끝, 붓털이 지나간 결, 마른 붓의 빈 줄)이 된다.
//   - 붓 자국은 칸보다 크게 찍혀 이웃과 겹친다. 겹친 곳에서는 나중에 칠한 것이 위에 온다 (칠한 순서는 칸마다 정해진 값).
//   - 물감이 묻지 않은 자리(마른 붓의 빈 줄, 붓 자국의 바깥)로는 아래에 칠한 붓 자국이, 아무것도 없으면 바탕 칸이 보인다.
//   - 섞지 않는다. 픽셀마다 붓 자국 하나를 고른다 (G버퍼에 칸 값 하나만 넘어간다). 가까운 칸 셋만 보므로 그림 읽기는 많아야 세 번이다.
//   p = 칸 좌표 (StrokeCell에 넣는 것과 같은 값), t1 = 붓이 지나가는 방향, t2 = 가로지르는 방향 (둘 다 면 위의 단위 벡터),
//   size = 그림 한 장이 덮는 크기 (칸 단위: 길이, 폭), turn = 칸마다 돌려 찍는 각의 범위 (rad), dpx·dpy = p의 화면 미분 (밉을 고른다).
//   h = 고른 칸의 값 (StrokeCell의 h와 같은 값), thick = 그 자리 물감의 두께 0~1 (바탕 칸은 kStrokeBase), center = 그 칸의 중심.
static const float kStrokeCut = 0.40;     // 물감이 이보다 옅은 자리는 그 붓 자국이 없는 것으로 친다
static const float kStrokeBase = 0.70;    // 바탕 칸의 두께 값 (툰 결정 패스에서 변화 없음이 되는 값)
static const float kStampWide = 1.7;      // 그림 한 장의 폭 (칸 단위). 칸보다 넓어야 이웃과 겹친다
static const float kStampAspect = 2.2;    // 그림 한 장의 길이 ÷ 폭 (물체 위에서)
static const float kStampTurn = 0.45;     // 방향이 있는 붓 자국을 칸마다 돌리는 각의 범위 (rad, ±13°)
void StrokePaint(float3 p, float3 t1, float3 t2, float2 size, float turn, float3 dpx, float3 dpy, out float h, out float thick, out float3 center)
{
    p += 0.10 * (float3(GradNoise3(p * 1.7 + 5.3), GradNoise3(p * 1.7 + 23.1), GradNoise3(p * 1.7 + 47.9)) - 0.5) * 2.0;   // StrokeCell과 같은 흔들기 → 같은 칸
    const float3 ip = floor(p), fp = frac(p);
    float3 near3 = 1e9;                       // 가까운 칸 셋까지의 거리² (가까운 순)
    float3 id0 = 0, id1 = 0, id2 = 0;         // 그 칸들의 번호
    float3 r0 = 0, r1 = 0, r2 = 0;            // 칸 중심 − p
    [loop] for (int z = -1; z <= 1; ++z)
        [loop] for (int y = -1; y <= 1; ++y)
            [loop] for (int x = -1; x <= 1; ++x)
            {
                const float3 g = float3(x, y, z);
                const float3 r = g + (Hash33(ip + g) * 0.5 + 0.5) - fp;
                const float d = dot(r, r);
                if (d < near3.x)      { near3 = float3(d, near3.xy); id2 = id1; r2 = r1; id1 = id0; r1 = r0; id0 = ip + g; r0 = r; }
                else if (d < near3.y) { near3.yz = float2(d, near3.y); id2 = id1; r2 = r1; id1 = ip + g; r1 = r; }
                else if (d < near3.z) { near3.z = d; id2 = ip + g; r2 = r; }
            }
    float3 ids[3], rel[3];                    // (const 배열을 변수로 초기화하면 값이 0으로 들어간다 — 하나씩 넣는다)
    ids[0] = id0; ids[1] = id1; ids[2] = id2;
    rel[0] = r0;  rel[1] = r1;  rel[2] = r2;
    // 바탕: 가장 가까운 칸
    h = Hash31(id0 * 1.37 + 11.5);
    thick = kStrokeBase;
    center = p + r0;
    Texture2DArray<float> strokes = ResourceDescriptorHeap[gFrame.strokeTexIndex];
    const float2 px = float2(dot(dpx, t1), dot(dpx, t2)), py = float2(dot(dpy, t1), dot(dpy, t2));
    float top = -1.0;                         // 지금까지 고른 붓 자국의 칠한 순서
    [unroll] for (int k = 0; k < 3; ++k)
    {
        const float hk = Hash31(ids[k] * 1.37 + 11.5);
        const float3 rnd = Hash33(ids[k] * 0.731 + 3.7) * 0.5 + 0.5;
        const float order = frac(hk * 61.7 + rnd.z * 7.3);
        if (order > top)
        {
            float sn, cs;
            sincos((rnd.x - 0.5) * turn, sn, cs);
            // 좌우·위아래를 뒤집어 같은 그림도 달리 보이게 한다. 크기도 조금씩 다르다.
            const float2 inv = float2(frac(hk * 57.31) < 0.5 ? -1.0 : 1.0, frac(hk * 23.17) < 0.5 ? -1.0 : 1.0) / (size * lerp(0.85, 1.20, rnd.y));
            const float2 q = float2(dot(rel[k], t1), dot(rel[k], t2)) * -1.0;   // 칸 중심에서 본 이 픽셀의 자리
            const float2 uv = float2(q.x * cs + q.y * sn, q.y * cs - q.x * sn) * inv;
            if (all(abs(uv) < 0.5))
            {
                const uint slice = min(uint(frac(hk * 173.3 + rnd.x * 31.7) * gFrame.strokeTexCount), gFrame.strokeTexCount - 1);
                const float cov = strokes.SampleGrad(gAnisoWrap, float3(uv + 0.5, slice),
                                                     float2(px.x * cs + px.y * sn, px.y * cs - px.x * sn) * inv,
                                                     float2(py.x * cs + py.y * sn, py.y * cs - py.x * sn) * inv);
                if (cov > kStrokeCut)
                {
                    top = order;
                    h = hk;
                    thick = cov;
                    center = p + rel[k];
                }
            }
        }
    }
}

// ── 그림자 ──────────────────────────────────────────────────────
// 그림자 맵 비교 한 번 (섞지 않음: 0 또는 1). 반그림자·PCF 없음.
float ShadowMapBinary(float3 wp, float3 n)
{
    float3 p = wp + n * gFrame.shadowNormalBias;
    float4 s = mul(float4(p, 1), gFrame.lightViewProj);
    float2 uv = s.xy * float2(0.5, -0.5) + 0.5;
    if (any(uv < 0) || any(uv > 1) || s.z > 1)
        return 1;
    Texture2D<float> sm = ResourceDescriptorHeap[gFrame.shadowMapIndex];
    int2 t = int2(uv * SHADOW_MAP_SIZE);
    return s.z <= sm.Load(int3(t, 0)) ? 1.0 : 0.0;
}

// ── 색 공간: OKLab (Björn Ottosson). 입력·출력은 선형 sRGB ────────
// 색상을 돌려도 보이는 밝기가 유지된다 (HSV로 돌리면 밝기가 같이 틀어진다).
float3 LinearToOklab(float3 c)
{
    float3 lms = float3(dot(c, float3(0.4122214708, 0.5363325363, 0.0514459929)),
                        dot(c, float3(0.2119034982, 0.6806995451, 0.1073969566)),
                        dot(c, float3(0.0883024619, 0.2817188376, 0.6299787005)));
    lms = sign(lms) * pow(abs(lms), 1.0 / 3.0);
    return float3(dot(lms, float3(0.2104542553, 0.7936177850, -0.0040720468)),
                  dot(lms, float3(1.9779984951, -2.4285922050, 0.4505937099)),
                  dot(lms, float3(0.0259040371, 0.7827717662, -0.8086757660)));
}
float3 OklabToLinear(float3 lab)
{
    float3 lms = float3(lab.x + 0.3963377774 * lab.y + 0.2158037573 * lab.z,
                        lab.x - 0.1055613458 * lab.y - 0.0638541728 * lab.z,
                        lab.x - 0.0894841775 * lab.y - 1.2914855480 * lab.z);
    lms = lms * lms * lms;
    return float3(dot(lms, float3(4.0767416621, -3.3077115913, 0.2309699292)),
                  dot(lms, float3(-1.2684380046, 2.6097574011, -0.3413193965)),
                  dot(lms, float3(-0.0041960863, -0.7034186147, 1.7076147010)));
}

// 명암 단계의 기본색: OKLab에서 색상을 angle(rad)만큼 돌리고 채도를 chroma배 한 뒤, 따뜻한/차가운 색을 조금 더한다.
//   angle > 0 = 따뜻한 쪽(색상각 75°, 주황~노랑)으로, angle < 0 = 차가운 쪽(255°, 파랑)으로.
//   회전량에 sin(목표까지의 각)을 곱한다 → 목표의 정반대 색에서 방향이 뒤집히는 불연속이 없고 색상 순서가 바뀌지 않는다.
//   채도가 낮은 색(돌·벽·껍질·피부)은 색상이 불안정하므로 회전을 줄인다.
//   채도 배율도 채도가 낮은 색에는 걸지 않는다 (크림색 벽의 누런 기를 키우지 않게).
//   tint > 0 = 따뜻한 색, < 0 = 차가운 색을 (a, b)에 더한다. 채도가 낮은 색에는 전부, 진한 색에는 15%만 —
//   크림색 벽의 그늘이 차가운 회색이 되는 것은 이 값 덕이다. 진한 색은 회전이 이미 색상을 옮겼고,
//   더 더하면 빨강이 분홍으로 넘어간다.
static const float2 kWarmDir = float2(0.25882, 0.96593);   // 색상각 75°의 단위 벡터 (a, b)
float3 BandColor(float3 lab, float angle, float chroma, float tint)
{
    float C = length(lab.yz);
    float2 u = lab.yz / max(C, 1e-5);
    float k = smoothstep(0.01, 0.05, C);
    float sn, cs;
    sincos(angle * (u.x * kWarmDir.y - u.y * kWarmDir.x) * k, sn, cs);
    float2 ab = float2(lab.y * cs - lab.z * sn, lab.y * sn + lab.z * cs) * lerp(1.0, chroma, k);
    ab += kWarmDir * (tint * (1.0 - 0.85 * k));
    float3 rgb = OklabToLinear(float3(lab.x, ab));
    // sRGB 밖으로 나가면 같은 밝기의 회색 쪽으로 당겨 맞춘다 (그냥 자르면 색상이 틀어진다)
    float g = lab.x * lab.x * lab.x;
    float mn = min(rgb.r, min(rgb.g, rgb.b));
    if (mn < 0)
        rgb = lerp(g.xxx, rgb, g / (g - mn));
    return max(rgb, 0);
}

// 폭을 가진 경계 (명암 단계 사이의 부드러운 전이). 폭 = soft. 1픽셀 계단이 생기지 않게 화면 미분의 절반 이상으로 하되,
// 미분은 물체 윤곽에서 튀므로 soft의 3배에서 자른다.
float SoftStep(float edge, float soft, float x)
{
    soft = max(soft, 1e-4);
    float w = min(max(soft, 0.5 * fwidth(x)), 3.0 * soft);
    return smoothstep(edge - w, edge + w, x);
}

// ── 회화풍 툰 ───────────────────────────────────────────────────
// 계산은 사실적, 표현은 단계적:
//   sh = 픽셀 안 표본 중 햇빛이 닿는 비율 (레이 트레이싱 또는 그림자 맵), ao = 실제 기하로 계산한 가림 (1 = 트임)
// 명암 3단 — 세 단계의 차이는 얹히는 햇빛의 양이다:
//   그늘 = 환경광 × shadeDepth / 중간 = 환경광(그늘과 빛의 중간) + 햇빛 35% / 빛 = 환경광 80% + 햇빛 전부.
//   그늘은 두 가지다: 그림자가 드리운 곳과 해를 등진 면. 집·소품·인물은 둘이 같은 색이고, 식물만 해를 등진 잎을 덜 깊게 한다.
//   그늘은 주로 밝기로 가른다 (사용자 지시 2026-12-12: 아케인의 그림자 표현을 적용). 색상 이동(hueShiftScale)과
//   더하는 색(bandTintScale)은 작게, 그늘의 채도(shadeChroma)는 빛 쪽보다 높게 둔다 → 그늘에서도 재질의 제 색이 남는다.
//   shadeDepth는 그늘의 깊이다 (사용자 지시 2026-12-12: "그림자 더 확실하게 구분되게"). 빛 단계는 건드리지 않는다 —
//   햇빛을 키워 대비를 내면 풀이 노래지기 때문에, 그늘 쪽만 어둡게 한다.
//   빛값 = 해 세기 × ndl + 환경광 × AO. 경계는 bandT1(그늘↔중간)과 bandT1 + bandT2Scale × 해 세기(중간↔빛).
//   표본별로 단계를 정한 뒤 sh로 섞는다 → 드리운 그림자의 가장자리에 중간색 띠가 끼지 않는다.
// 환경광은 색을 가진 빛이다: 위를 보는 면은 하늘색(차가움), 아래를 보는 면은 지면에서 되비친 색(따뜻함).
//   환경광의 색은 옅게 둔다. 진하게 하면 빛을 곱하는 방식이라 진한 빨강·노랑이 그늘에서 탁해진다.
//   차가운 그늘의 대부분은 아래의 색상 이동(BandColor)이 만든다 — 색상만 옮기므로 채도와 밝기가 유지된다.
//   AO는 환경광을 넓은 구간에서 천천히 줄인다 (예전의 좁은 "AO 띠"는 없앴다).
// 단계마다 기본색의 색상·채도를 옮긴다 (BandColor): 빛은 따뜻한 쪽, 그늘은 차가운 쪽, 채도는 명암 경계(중간)에서 가장 높다.
struct PaintOut
{
    float3 color;
    float  lit;       // 빛 단계 가중치
    float  mid;       // 중간 단계 이상 가중치
    float3 ambient;   // 환경광 (확인용)
    float3 bleed;     // 주변 물체 색에서 온 빛 (확인용)
    float  through;   // 잎을 비쳐 드는 빛의 양 (확인용)
};

// underground = 큐브에 잘린 단면·땅속 옆면: 림과 지면 반사광을 받지 않는다.
// bleed = AO 레이가 맞은 주변 물체들의 평균색 (안 맞은 레이는 0으로 셈 → 가려진 만큼만 들어온다).
// brush = 붓결 값 × 재질 세기 (-1 ~ +1). 밝은 자국은 조금 더 밝고 진하고 따뜻하게, 어두운 자국은 그 반대로 칠하고,
//         명암 경계도 같은 값으로 흔든다 → 경계선이 붓으로 그은 듯 들쭉날쭉해진다. 변화량은 작게 묶어 둔다.
PaintOut PainterShade(float3 base, GpuMaterial m, float3 N, float3 wp, bool underground, float sh, float ao, float3 bleed, float brush, float brushHue = 1.0)
{
    float rimStrength = underground ? 0.0 : m.rimStrength;
    float3 V = normalize(gFrame.cameraPos - wp);
    float ndl = saturate(dot(N, -gFrame.sunDir));
    float S = gFrame.sunIntensity;
    // 직사광이 없는 동안(해가 지고 달이 뜨는 사이)에는 모든 곳이 그림자 속이다.
    // 빛의 방향이 해 → 달로 넘어가는 순간이 이때라, 드리운 그림자가 한 번에 자리를 옮기는 것이 보이지 않는다.
    sh *= gFrame.directLight;

    // 단계 가중치
    float soft = max(m.bandSoftness, 0.05);
    float s1 = gFrame.bandSoft1 * S * soft, s2 = gFrame.bandSoft2 * S * soft;
    float T2 = gFrame.bandT1 + gFrame.bandT2Scale * S;
    float L0 = gFrame.ambient * ao;   // 그림자 속 표본의 빛값
    float L1 = S * ndl + L0 + brush * 0.03 * S;   // 햇빛이 닿는 표본의 빛값 (+ 붓결로 경계를 흔듦)
    float wMidSh = SoftStep(gFrame.bandT1, s1, L0), wMidSun = SoftStep(gFrame.bandT1, s1, L1);
    float wMid = lerp(wMidSh, wMidSun, sh);
    float wLit = min(lerp(SoftStep(T2, s2, L0), SoftStep(T2, s2, L1), sh), wMid);
    // 그늘 단계의 몫(1 - wMid)을 둘로 가른다: 그림자가 드리워 어두운 것(wCast)과, 햇빛은 닿지만 해를 등져 어두운 것(wForm)
    float wCast = (1.0 - sh) * (1.0 - wMidSh), wForm = sh * (1.0 - wMidSun);

    // 빛: 환경광(방향에 따라 하늘색 ↔ 지면색, AO로 부드럽게 줄어듦)과 해
    float3 E = lerp(gFrame.ambientGround, gFrame.ambientSky, N.y * 0.5 + 0.5) * gFrame.shadeColor;
    E *= lerp(1.0 - 0.40 * m.aoStrength, 1.0, smoothstep(0.15, 0.85, ao));
    float3 sun = gFrame.litColor * gFrame.sunEnergy;
    // 지면에서 되비친 빛: 그 자리 지면 색 지도의 색조(풀밭 = 올리브, 흙길 = 갈색)를 햇빛에 입혀, 아래·옆을 보는 면에 얹는다.
    // 지면에 가까울수록 세다. 해가 낮으면 약해진다.
    if (!underground)
    {
        float3 hue = (GroundHue(wp.xz) + GroundHue(wp.xz + float2(0.7, 0)) + GroundHue(wp.xz - float2(0.7, 0)) +
                      GroundHue(wp.xz + float2(0, 0.7)) + GroundHue(wp.xz - float2(0, 0.7))) * 0.2;
        float w = saturate(0.5 - 0.5 * N.y) * exp(-max(wp.y - TerrainHeight(wp.xz), 0.0) / 1.2) * saturate(-gFrame.sunDir.y * 2.0);
        E += hue * gFrame.litColor * (gFrame.bounceStrength * w * gFrame.dayFactor);
    }
    // 주변 물체 색: 가려진 방향에서는 검은색이 아니라 그 물체가 되비친 빛이 들어온다 (빨간 지붕 밑 벽은 붉은 기, 풀 옆 돌은 초록 기).
    // 그 물체가 받는 빛은 환경광 평균 + 햇빛 일부로 어림한다. 그늘 속 물체도 밝게 치는 오차가 있어 환경광 밝기의 30%에서 자른다.
    float3 bleedLight = 0;
    {
        float3 received = 0.5 * (gFrame.ambientSky + gFrame.ambientGround) * gFrame.shadeColor
                        + gFrame.litColor * (gFrame.sunEnergy * 0.4 * gFrame.dayFactor);
        bleedLight = bleed * received * gFrame.bleedStrength;
        bleedLight *= min(1.0, 0.30 * dot(E, kLuma) / max(dot(bleedLight, kLuma), 1e-4));
        E += bleedLight;
    }
    // 재질 그늘 색조: 밝기를 뺀 색 성분만 쓴다 (벽 그늘의 보랏빛, 피부 그늘의 분홍이 여기서 나온다).
    // 식물은 15%만 — 세게 걸면 풀 그늘이 청록으로 넘어간다. 그 밖은 35%.
    float3 tint = lerp(1.0.xxx, m.shadowTint / max(dot(m.shadowTint, kLuma), 1e-3), (m.flags & MATERIAL_THIN) ? 0.15 : 0.35);

    // 단계별 기본색 (색상·채도 이동)
    float3 lab = LinearToOklab(base);
    lab.x *= 1.0 + 0.035 * brush;                    // 붓결: 밝기 ±3.5%
    float bc = 1.0 + 0.10 * brush, ba = 0.07 * brush * brushHue;   // 채도 ±10%, 색상 ±4° (brushHue: 붓 면은 색상을 덜 흔든다)
    // hs·ts: 그늘을 색으로 가를지 밝기로 가를지 정하는 배율 (Renderer.h hueShiftScale / bandTintScale 참고)
    const float hs = gFrame.hueShiftScale, ts = gFrame.bandTintScale;
    float3 aShade = BandColor(lab, -m.hueShiftShade * hs + ba, gFrame.shadeChroma * gFrame.vivid * bc, -0.075 * ts);
    // 식물은 "해를 등진 잎"을 드리운 그림자처럼 깊게·차갑게·탁하게 칠하지 않는다 (formDeep = 얼마나 따라가는지, 0 = 전혀).
    // 풀잎은 법선이 제각각이라 햇빛 드는 풀밭에도 해를 등진 잎이 많이 섞여 있다. 그것까지 그림자 색으로 칠하면
    // 풀밭 전체가 어두워질 뿐 드리운 그림자와의 차이는 그대로였다 (2026-12-12 측정, 풀의 빛-그늘 밝기 차:
    // 가르기 전 0.147 → 0.138, formDeep 0.35 → 0.160, formDeep 0 → 0.175).
    // 집·소품·인물은 해를 등진 면과 드리운 그림자가 같은 색이어야 형태가 맞으므로 가르지 않는다.
    const float formDeep = (m.flags & MATERIAL_THIN) ? 0.0 : 1.0;
    float3 aForm = aShade;
    if (formDeep < 1.0)
        aForm = BandColor(lab, -m.hueShiftShade * hs * lerp(0.67, 1.0, formDeep) + ba,
                          lerp(1.20, gFrame.shadeChroma, formDeep) * gFrame.vivid * bc, lerp(-0.060, -0.075, formDeep) * ts);
    const float dForm = lerp(1.0, gFrame.shadeDepth, formDeep);
    float3 aMid   = BandColor(lab, 0.5 * (m.hueShiftLit - m.hueShiftShade) * hs + ba, 1.25 * gFrame.vivid * bc, -0.018 * ts);
    float3 aLit   = BandColor(lab, m.hueShiftLit * hs + ba, 1.10 * gFrame.vivid * bc, 0.015 * ts);

    // 바닥값: 아주 어두운 기본색(풀 아래 흙)이 그늘에서 검게 죽지 않게, 기본색의 색상만 가진 옅은 빛을 더한다 (s1 규칙 2에서 가져옴)
    float3 lift = base / max(max(base.r, base.g), max(base.b, 1e-4)) * E * (0.04 * lerp(1.0, gFrame.shadeDepth, 0.6));   // 그늘을 깊게 하면 바닥값도 따라 낮춘다

    float3 cCast = aShade * E * tint * gFrame.shadeDepth + lift;   // 드리운 그림자 속
    float3 cForm = aForm * E * tint * dForm + lift;                // 해를 등진 면
    float3 cMid  = aMid * (E * lerp(1.0.xxx, tint, 0.5) * lerp(dForm, 1.0, 0.5) + sun * 0.35) + lift * 0.5;
    float3 cLit  = aLit * (E * 0.80 + sun);
    float3 c = cCast * wCast + cForm * wForm + cMid * (wMid - wLit) + cLit * wLit;

    // 잎을 비쳐 드는 빛 (식물): 해가 잎 뒤에 있고 실제로 보이면, 해를 등진 면이 노랑 연두로 밝아진다 → 수관 가장자리가 빛난다.
    // DICE의 근사식: 법선 쪽으로 조금 휜 빛 방향과 시선이 마주 볼수록 밝다. sh = 해 쪽으로 쏜 레이의 결과.
    float through = 0;
    if (m.translucency > 0)
    {
        float3 Lw = -gFrame.sunDir;
        through = pow(saturate(dot(V, -normalize(Lw + N * 0.35))), 3.0) * saturate(-dot(N, Lw) * 3.0)
                * sh * m.translucency * gFrame.dayFactor;
        c += aLit * sun * (through * 1.6);
    }

    // 림: 빛 단계의 가장자리에 햇빛을 더 얹는다
    float facing = 1.0 - saturate(abs(dot(N, V)));
    float rim = smoothstep(0.66, 0.78, facing) * wLit * rimStrength;
    c = lerp(c, cLit * float3(1.38, 1.28, 1.08), rim);

    PaintOut o;
    o.color = c;
    o.lit = wLit;
    o.mid = wMid;
    o.ambient = E;
    o.bleed = bleedLight;
    o.through = through;
    return o;
}

// ── G버퍼 (본 패스 출력) ────────────────────────────────────────
struct GBufferOut
{
    float4 albedo   : SV_Target0;   // 기본색 (발광은 세기까지 곱함). a = 물체 좌표 붓결 값, 붓 면이 있으면 칸 가장자리 값 (MakeGBuffer 참고)
    float4 normal   : SV_Target1;   // 조명 법선. a = 붓 면의 칸 값 (0 = 붓 면 없음)
    uint   material : SV_Target2;   // (재질 + 1) | 종류 << 16 | 물체 번호 << 18
};
// objectId: 물체(인스턴스)마다 다른 14비트 값. 외곽선 패스가 같은 재질의 이웃 물체를 구분한다 (지형·물 = 0).
// localBrush: 붓결을 물체 좌표에서 미리 계산해 넘길 때 0 ~ 0.9 (뼈대 캐릭터 — 무늬가 몸에 붙어 움직여야 한다).
//             1 = 툰 결정 패스가 세계 좌표로 계산한다 (고정된 물체).
// stroke: 붓 면의 칸 값 (StrokeCell의 h, 1/255 이상). 0 = 붓 면 없음. 붓 면이 있으면 localBrush 자리에 칸 가장자리 값(0 ~ 0.9)을 넣는다.
GBufferOut MakeGBuffer(float3 albedo, float3 N, uint materialId, uint kind, uint objectId = 0, float localBrush = 1.0, float stroke = 0.0)
{
    GBufferOut o;
    o.albedo = float4(albedo, localBrush);
    o.normal = float4(normalize(N), stroke);
    o.material = (materialId + 1) | (kind << 16) | (objectId << 18);
    return o;
}

#endif
