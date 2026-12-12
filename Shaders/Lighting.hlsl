// Lighting.hlsl — 지연 툰: 가시성(그림자·AO) 계산 → 잡음 제거 → 툰 결정.
//
// 원칙 (사용자 지시 2026-12-12): "그림자와 AO자체는 사실적이면 좋겠어. 표현은 애니메이션으로 이산적이어도 돼."
//   계산: 실제 삼각형에 레이를 쏜다 (DXR 1.1 인라인 레이 트레이싱). 잎·풀잎 하나하나가 그림자와 가림을 만든다.
//         레이는 큐브를 나가는 데서 끝난다 = 목업처럼 큐브 밖은 없는 것으로 친다.
//         레이 트레이싱이 없는 GPU는 그림자 맵 + 화면공간 AO로 같은 값을 근사한다.
//   표현: 셰이딩목업 s1 규칙 그대로 — 빛값 0.40에서 2단으로 끊고, AO는 0.42~0.52 띠로만.
#include "Common.hlsli"

struct PVOut
{
    float4 pos : SV_Position;
    float2 uv  : TEXCOORD;
};

Texture2D<float4> Tex(uint index) { return ResourceDescriptorHeap[index]; }

struct Surface
{
    bool   sky;
    float3 P;        // 셰이딩 위치 (단면은 큐브에 들어온 점)
    float3 N;
    uint   material;
    uint   kind;
};

Surface LoadSurface(int2 px)
{
    Surface s;
    Texture2D<uint> gm = ResourceDescriptorHeap[gFrame.gMaterialIndex];
    uint m = gm.Load(int3(px, 0));
    s.sky = m == 0;
    s.material = (m & 0xFFFF) - 1;
    s.kind = m >> 16;
    s.N = normalize(Tex(gFrame.gNormalIndex).Load(int3(px, 0)).xyz);
    s.P = PixelWorld(px);
    if (s.kind == PIXEL_SECTION)
        s.P = CubeEntryPoint(s.P);
    return s;
}

// 코사인 가중 반구 방향 k번째 (황금각 나선 + 픽셀마다 회전)
float3 HemisphereDir(float3 N, int k, int n, float rot)
{
    float3 T = normalize(abs(N.y) < 0.9 ? cross(N, kUp) : cross(N, float3(1, 0, 0)));
    float3 B = cross(N, T);
    float fk = (k + 0.5) / n;
    float a = rot + k * 2.39996;
    float r = sqrt(fk);
    return T * (cos(a) * r) + B * (sin(a) * r) + N * sqrt(1 - fk);
}

float PixelRotation(int2 px)   // 고정 잡음 (프레임마다 바뀌지 않음 → 화면이 반짝이지 않음)
{
    return frac(52.9829189 * frac(dot(float2(px), float2(0.06711056, 0.00583715)))) * 6.2831853;
}

// 픽셀 발자국: 이웃 픽셀 위치로 면 위의 한 픽셀 크기 (같은 면 쪽 이웃을 골라 실루엣에서 튀지 않게)
void PixelFootprint(int2 px, float3 P, float3 N, out float3 dx, out float3 dy)
{
    float3 r = PixelWorld(px + int2(1, 0)), l = PixelWorld(px - int2(1, 0));
    float3 u = PixelWorld(px + int2(0, 1)), b = PixelWorld(px - int2(0, 1));
    dx = abs(dot(r - P, N)) < abs(dot(P - l, N)) ? r - P : P - l;
    dy = abs(dot(u - P, N)) < abs(dot(P - b, N)) ? u - P : P - b;
    dx -= N * dot(dx, N);   // 면 위로
    dy -= N * dot(dy, N);
    float lim = 0.05 + 0.004 * length(gFrame.cameraPos - P);
    if (length(dx) > lim) dx = 0;
    if (length(dy) > lim) dy = 0;
}

// 픽셀 안 4 표본 (회전 격자, RGSS)
static const float2 kSub[4] = { float2(0.125, 0.375), float2(0.375, -0.125), float2(-0.125, -0.375), float2(-0.375, 0.125) };

// ── 가시성: 레이 트레이싱 ───────────────────────────────────────
bool Occluded(float3 o, float3 d, float tmax)
{
    RaytracingAccelerationStructure tlas = ResourceDescriptorHeap[gFrame.tlasIndex];
    RayQuery<RAY_FLAG_ACCEPT_FIRST_HIT_AND_END_SEARCH | RAY_FLAG_FORCE_OPAQUE | RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES> q;
    RayDesc r;
    r.Origin = o;
    r.Direction = d;
    r.TMin = 0.0;
    r.TMax = tmax;
    q.TraceRayInline(tlas, RAY_FLAG_NONE, 0xFF, r);
    q.Proceed();
    return q.CommittedStatus() == COMMITTED_TRIANGLE_HIT;
}

float2 PSVisibilityRT(PVOut i) : SV_Target
{
    int2 px = int2(i.pos.xy);
    Surface s = LoadSurface(px);
    if (s.sky || s.kind == PIXEL_UNLIT)
        return 1;
    GpuMaterial m = LoadMaterial(s.material);

    // 자기 면에 다시 맞지 않게 법선·카메라 쪽으로 조금 띄움 (멀수록 조금 더)
    float dist = length(gFrame.cameraPos - s.P);
    float eps = 0.0012 + dist * 0.00025;
    float3 o = s.P + s.N * eps + normalize(gFrame.cameraPos - s.P) * eps * 0.5;

    // 그림자: 픽셀 안 4 표본마다 해(달) 쪽으로 레이 하나 — 표본은 0/1 (단단한 그림자, 반그림자 없음)
    float3 L = -gFrame.sunDir;
    float sh = 1;
    if (dot(s.N, L) > 0)
    {
        float3 fx = 0, fy = 0;
        if (s.kind != PIXEL_SECTION) PixelFootprint(px, s.P, s.N, fx, fy);
        float lit = 0;
        [unroll] for (int k = 0; k < 4; ++k)
        {
            float3 ok = o + fx * kSub[k].x + fy * kSub[k].y;
            // 큐브 밖 물체도 가린다 (사실적). 단, 큐브에 잘린 단면은 목업처럼 바깥에 가리지 않음.
            float tmax = s.kind == PIXEL_SECTION ? CubeExitDistance(ok, L) : 80.0;
            lit += Occluded(ok, L, tmax) ? 0 : 1;
        }
        sh = lit * 0.25;
    }

    // AO: 재질의 AO 거리 안에서 가려진 비율 (목업 AO 노드 Distance)
    float ao = 1;
    int n = int(gFrame.aoRays);
    if (n > 0 && m.aoDistance > 0)
    {
        float rot = PixelRotation(px);
        int hits = 0;
        [loop] for (int k = 0; k < n; ++k)
        {
            float3 d = normalize(HemisphereDir(s.N, k, n, rot));
            float tmax = s.kind == PIXEL_SECTION ? min(m.aoDistance, CubeExitDistance(o, d)) : m.aoDistance;
            if (tmax > 0 && Occluded(o, d, tmax)) ++hits;
        }
        ao = 1.0 - float(hits) / n;
    }
    return float2(sh, ao);
}

// ── 가시성: 대체 경로 (그림자 맵 + 화면공간 AO) ──────────────────
float2 PSVisibilityRaster(PVOut i) : SV_Target
{
    int2 px = int2(i.pos.xy);
    Surface s = LoadSurface(px);
    if (s.sky || s.kind == PIXEL_UNLIT)
        return 1;
    GpuMaterial m = LoadMaterial(s.material);
    float3 fx = 0, fy = 0;
    if (s.kind != PIXEL_SECTION) PixelFootprint(px, s.P, s.N, fx, fy);
    float sh = 0;
    [unroll] for (int k = 0; k < 4; ++k)
        sh += ShadowMapBinary(s.P + fx * kSub[k].x + fy * kSub[k].y, s.N) * 0.25;

    float R = max(m.aoDistance, 0.05);
    float rot = PixelRotation(px);
    const int kSamples = 12;
    float occ = 0;
    [loop] for (int k = 0; k < kSamples; ++k)
    {
        float3 S = s.P + HemisphereDir(s.N, k, kSamples, rot) * (R * lerp(0.25, 1.0, frac((k + 0.5) / kSamples * 7.31 + rot)));
        float4 c = mul(float4(S, 1), gFrame.viewProj);
        float2 suv = c.xy / c.w * float2(0.5, -0.5) + 0.5;
        if (any(suv < 0) || any(suv > 1)) continue;
        float3 Q = WorldFromDepth(suv, LoadDepth(int2(suv * gFrame.viewportSize)));
        float blocked = length(Q - gFrame.cameraPos) < length(S - gFrame.cameraPos) - 0.01 ? 1.0 : 0.0;
        occ += blocked * saturate(1.0 - (length(Q - s.P) - R) / R);
    }
    return float2(sh, 1.0 - occ / kSamples);
}

// ── 잡음 제거: À-trous 5×5, 깊이(평면 거리)·법선으로 가장자리 보존. AO만 (그림자는 레이 하나라 잡음 없음) ──
float2 PSDenoise(PVOut i) : SV_Target
{
    int2 px = int2(i.pos.xy);
    Texture2D<float4> src = Tex(gDraw.materialId);
    float2 c = src.Load(int3(px, 0)).rg;
    Texture2D<uint> gm = ResourceDescriptorHeap[gFrame.gMaterialIndex];
    if (gm.Load(int3(px, 0)) == 0)
        return c;
    int step = int(gDraw.pass);
    float3 P0 = PixelWorld(px);
    float3 N0 = normalize(Tex(gFrame.gNormalIndex).Load(int3(px, 0)).xyz);
    float tol = 0.01 + 0.0015 * length(gFrame.cameraPos - P0);
    const float h[5] = { 1.0 / 16, 1.0 / 4, 3.0 / 8, 1.0 / 4, 1.0 / 16 };
    float sum = 0, wsum = 0;
    [unroll] for (int y = -2; y <= 2; ++y)
        [unroll] for (int x = -2; x <= 2; ++x)
        {
            int2 q = clamp(px + int2(x, y) * step, int2(0, 0), int2(gFrame.viewportSize) - 1);
            if (gm.Load(int3(q, 0)) == 0) continue;
            float3 Nq = normalize(Tex(gFrame.gNormalIndex).Load(int3(q, 0)).xyz);
            float3 Pq = PixelWorld(q);
            float wz = exp(-abs(dot(Pq - P0, N0)) / tol);
            float wn = pow(saturate(dot(Nq, N0)), 16);
            float w = h[x + 2] * h[y + 2] * wz * wn;
            sum += src.Load(int3(q, 0)).g * w;
            wsum += w;
        }
    return float2(c.r, wsum > 0 ? sum / wsum : c.g);
}

// ── 툰 결정 ─────────────────────────────────────────────────────
float3 CutHighlight(GpuMaterial m, float3 c, float3 N, float3 wp, float lit)
{
    if (m.specThreshold <= 0)
        return c;
    float3 V = normalize(gFrame.cameraPos - wp);
    float3 R = reflect(-V, N);
    float s = Ramp(m.specThreshold, m.specThreshold + max(0.0005, (1 - m.specThreshold) * 0.1), dot(R, -gFrame.sunDir)) * lit;
    return lerp(c, float3(1.6, 1.55, 1.4) * gFrame.litColor / float3(1.07, 1.0, 0.90), s);
}

float4 PSResolve(PVOut i) : SV_Target
{
    int2 px = int2(i.pos.xy);
    Surface s = LoadSurface(px);
    if (s.sky)
        return 0;
    float3 albedo = Tex(gFrame.gAlbedoIndex).Load(int3(px, 0)).rgb;
    if (s.kind == PIXEL_UNLIT)
        return float4(albedo, 1);
    GpuMaterial m = LoadMaterial(s.material);
    float2 vis = Tex(gFrame.visIndex).Load(int3(px, 0)).rg;
    if (gFrame.debugView == 5) vis.r = 1;   // 확인용: 그림자 끔 (나머지는 그대로)

    ToonOut t = ToonShadeEx(albedo, m.shadowTint, s.N, s.P, s.kind == PIXEL_SECTION ? 0 : m.rimStrength, vis.r, vis.g);
    t.color = CutHighlight(m, t.color, s.N, s.P, t.lit);
    t.color = lerp(t.color, t.deep, Ramp(0.52, 0.42, vis.g) * m.aoStrength);   // 4: AO는 띠로만
    return float4(t.color, 1);
}

// ── 빛 기둥 (숲의 갓레이) — 틈 지도 ─────────────────────────────
// 공기를 걷는 볼륨 갓레이가 아니다. 빛 기둥은 모양이 정해진 메시(Beam.hlsl)로 그린다.
// 여기서는 기둥 자리를 찾기 위한 틈 지도만 만든다: 수관 아래 평면에서 잎을 다 지나온 햇빛이 닿는 곳.
// CPU가 이 지도를 읽어 틈 덩어리 → 볼록 다각형 → 해 방향 기둥을 만든다 (해가 1.5° 움직이거나 큐브가 1m 움직일 때만).
float ShadowPoint(float3 p)
{
    float4 s = mul(float4(p, 1), gFrame.lightViewProj);
    float2 uv = s.xy * float2(0.5, -0.5) + 0.5;
    if (any(uv < 0) || any(uv > 1) || s.z > 1)
        return 1;
    Texture2D<float> sm = ResourceDescriptorHeap[gFrame.shadowMapIndex];
    return sm.SampleCmpLevelZero(gShadowSampler, uv, s.z);
}

float PSGapMap(PVOut i) : SV_Target
{
    float3 q = float3(gFrame.gapOrigin.x + i.uv.x * gFrame.gapSize, gFrame.gapPlaneY, gFrame.gapOrigin.y + i.uv.y * gFrame.gapSize);
    float forest = GroundColor(q.xz).a;
    if (forest <= 0.3)
        return -1;   // 숲이 아님 (CPU가 수관 그늘 비율을 셀 때 빼고 셈)
    float3 L = -gFrame.sunDir;
    float3 U = normalize(abs(L.y) < 0.9 ? cross(L, kUp) : cross(L, float3(1, 0, 0)));
    float3 V = cross(L, U);
    // 햇빛이 닿는 정도 (반지름 6cm로 흐림 — 잎 끝 한두 텍셀 틈은 무시)
    float lit = 0.2 * (ShadowPoint(q) + ShadowPoint(q + U * 0.06) + ShadowPoint(q - U * 0.06) + ShadowPoint(q + V * 0.06) + ShadowPoint(q - V * 0.06));
    return lit;
}
