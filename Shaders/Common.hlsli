// Common.hlsli — 바인드리스 접근, 디오라마 큐브 클리핑, s1 툰 셰이딩 공통 함수.
// 셰이딩 기준: 기획/목업/셰이딩목업/안내.md 와 s1_src/lib4.py 의 toon() — 값은 거기서 그대로 옮긴다.
#ifndef WITCH_COMMON_HLSLI
#define WITCH_COMMON_HLSLI

#include "Shared.hlsli"

ConstantBuffer<DrawConstants>  gDraw  : register(b0);
ConstantBuffer<FrameConstants> gFrame : register(b1);

SamplerState           gLinearWrap   : register(s0);
SamplerState           gLinearClamp  : register(s1);
SamplerState           gPointClamp   : register(s2);
SamplerComparisonState gShadowSampler : register(s3);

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

// 이산적 경계(0.40에서 딱 끊음) + 1픽셀 앨리어싱 제거: 화면 미분 폭만큼만 덮임 비율.
// 반그림자처럼 넓게 번지지 않는다 — 평평한 면에서는 미분이 0이라 완전히 딱 끊긴다.
float AAStep(float edge, float x)
{
    float w = max(fwidth(x), 1e-5);
    return saturate((x - edge) / w + 0.5);
}

// ── s1 툰 셰이딩 ────────────────────────────────────────────────
// 2: 그늘색 = (기본색 × tint)의 HSV 채도 ×1.18 + 기본색 색상(명도 1) × tint × 0.05
float3 ShadowColor(float3 base, float3 tint)
{
    float3 s = base * tint;
    float v = max(max(s.r, s.g), s.b);
    s = max(v - (v - s) * 1.18, 0);                       // 색상·명도 그대로, 채도만 ×1.18
    float m = max(max(base.r, base.g), max(base.b, 1e-4));
    return s + (base / m) * tint * 0.05;
}

struct ToonOut
{
    float3 color;
    float3 deep;     // AO 띠에 쓰일 깊은 그늘색 = 그늘색 × (0.45 + 0.45 tint)
    float  lit;
};

// 계산은 사실적, 표현은 이산적:
//   sh = 픽셀 안 표본(4개) 중 햇빛이 닿는 비율 (표본마다 0/1, 레이 트레이싱 또는 그림자 맵 한 번 비교)
//   ao = 실제 기하로 계산한 가림 (1 = 트임)
// 1: 명암 2단 — 표본마다 빛값(태양 × ndl × 그림자 + 하늘빛 × AO)을 0.40에서 딱 끊는다 (면 안은 평탄).
//    픽셀 값 = 끊은 결과의 표본 평균 → 경계 픽셀 한 줄만 사이값 (앨리어싱 없음, 반그림자 없음).
// 5: 림 — 빛 받는 면 가장자리(Facing 0.72)만, 색 = 기본색 × (1.45, 1.3, 1.05)
ToonOut ToonShadeEx(float3 base, float3 tint, float3 N, float3 wp, float rimStrength, float sh, float ao = 1.0)
{
    float3 V = normalize(gFrame.cameraPos - wp);
    float ndl = saturate(dot(N, -gFrame.sunDir));
    float sky = gFrame.ambient * ao;
    float litSun = AAStep(0.40, gFrame.sunIntensity * ndl + sky);   // 표본에 햇빛이 닿을 때
    float litShadow = AAStep(0.40, sky);                             // 표본이 그림자 속일 때
    float lit = lerp(litShadow, litSun, sh);

    float3 shade = ShadowColor(base, tint) * gFrame.shadeColor;
    float3 c = lerp(shade, base * gFrame.litColor, lit);

    float facing = 1.0 - saturate(abs(dot(N, V)));
    float rim = AAStep(0.72, facing) * lit * rimStrength;
    c = lerp(c, base * float3(1.45, 1.3, 1.05) * gFrame.litColor / float3(1.07, 1.0, 0.90), rim);

    ToonOut o;
    o.color = c;
    o.deep = shade * (0.45 + 0.45 * tint);
    o.lit = lit;
    return o;
}

// ── G버퍼 (본 패스 출력) ────────────────────────────────────────
struct GBufferOut
{
    float4 albedo   : SV_Target0;   // 기본색 (발광은 세기까지 곱함)
    float4 normal   : SV_Target1;   // 조명 법선
    uint   material : SV_Target2;   // (재질 + 1) | 종류 << 16
};
GBufferOut MakeGBuffer(float3 albedo, float3 N, uint materialId, uint kind)
{
    GBufferOut o;
    o.albedo = float4(albedo, 1);
    o.normal = float4(normalize(N), 0);
    o.material = (materialId + 1) | (kind << 16);
    return o;
}

#endif
