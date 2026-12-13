// Lighting.hlsl — 지연 툰: 가시성(그림자·AO) 계산 → 잡음 제거 → 툰 결정.
//
// 원칙 (사용자 지시 2026-12-12): "그림자와 AO자체는 사실적이면 좋겠어. 표현은 애니메이션으로 이산적이어도 돼."
//   계산: 실제 삼각형에 레이를 쏜다 (DXR 1.1 인라인 레이 트레이싱). 잎·풀잎 하나하나가 그림자와 가림을 만든다.
//         레이는 큐브를 나가는 데서 끝난다 = 목업처럼 큐브 밖은 없는 것으로 친다.
//         레이 트레이싱이 없는 GPU는 그림자 맵 + 화면공간 AO로 같은 값을 근사한다.
//   표현: 회화풍 툰 (Common.hlsli PainterShade) — 명암 3단, 부드러운 전이, 색을 가진 환경광, 단계별 색상 이동.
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
    float  stroke;   // 붓 면의 칸 값 (0 = 붓 면 없음)
};

Surface LoadSurface(int2 px)
{
    Surface s;
    Texture2D<uint> gm = ResourceDescriptorHeap[gFrame.gMaterialIndex];
    uint m = gm.Load(int3(px, 0));
    s.sky = m == 0;
    s.material = (m & 0xFFFF) - 1;
    s.kind = (m >> 16) & 3;
    const float4 n = Tex(gFrame.gNormalIndex).Load(int3(px, 0));
    s.N = normalize(n.xyz);
    s.stroke = n.a;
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
// mask = 어떤 인스턴스를 볼지 (RT_MASK_SOLID / RT_MASK_PLANT / 0xFF 전부), tmin~tmax = 레이의 구간
bool Occluded(float3 o, float3 d, float tmin, float tmax, uint mask)
{
    RaytracingAccelerationStructure tlas = ResourceDescriptorHeap[gFrame.tlasIndex];
    RayQuery<RAY_FLAG_ACCEPT_FIRST_HIT_AND_END_SEARCH | RAY_FLAG_FORCE_OPAQUE | RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES> q;
    RayDesc r;
    r.Origin = o;
    r.Direction = d;
    r.TMin = tmin;
    r.TMax = tmax;
    q.TraceRayInline(tlas, RAY_FLAG_NONE, mask, r);
    q.Proceed();
    return q.CommittedStatus() == COMMITTED_TRIANGLE_HIT;
}

// 식물·지면이 받는 그림자는 둘로 나눠 센다 (사용자 지시 2026-12-12: "그림자 더 확실하게 구분되게"):
//   드리운 그림자 = 식물이 아닌 것(집·인물·울타리·돌·지형)이 가리거나, 식물이라도 kNearPlant보다 멀리서 가리는 것(나무 수관).
//                   모양이 또렷해야 한다 → 뭉개지 않는다.
//   풀잎끼리의 그림자 = kNearPlant 안의 식물이 가리는 것. 잎 하나하나라 화면에서 자글거린다 → 따로 모아 넓게 뭉갠다.
// 예전에는 둘을 한 값으로 뭉갰고, 마녀·울타리처럼 작은 물체의 그림자가 풀밭에서 사라졌다.
static const float kNearPlant = 0.35;   // m
bool CastShadow(float3 o, float3 d, float tmax, bool massed)
{
    if (!massed)
        return Occluded(o, d, 0, tmax, 0xFF);
    return Occluded(o, d, 0, tmax, RT_MASK_SOLID) || (tmax > kNearPlant && Occluded(o, d, kNearPlant, tmax, RT_MASK_PLANT));
}

// 맞은 물체의 재질 번호(TLAS InstanceID)와 거리를 돌려준다 — 주변 물체 색을 모을 때 쓴다.
// 가장 가까운 것이 아니라 먼저 찾은 것에서 멈춘다. 가장 가까운 것을 찾게 하면 프레임당 0.8ms가 더 들고
// 그림은 0.02%의 픽셀만 달라졌다 (2026-12-12 측정). AO 거리 안의 짧은 레이라 둘이 거의 같은 물체다.
bool TraceHit(float3 o, float3 d, float tmax, out uint id, out float t)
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
    id = 0;
    t = tmax;
    if (q.CommittedStatus() != COMMITTED_TRIANGLE_HIT)
        return false;
    id = q.CommittedInstanceID();
    t = q.CommittedRayT();
    return true;
}

struct VisOut
{
    float4 vis   : SV_Target0;   // r = 드리운 그림자 (1 트임), g = AO (1 트임), b = 풀잎끼리의 그림자 (1 트임, 식물·지면만)
    float4 bleed : SV_Target1;   // rgb = 주변 물체 색 (AO 레이가 맞은 물체들의 평균색, 안 맞은 레이는 0)
};
VisOut MakeVis(float sh, float ao, float3 bleed, float shNear = 1.0)
{
    VisOut o;
    o.vis = float4(sh, ao, shNear, 0);
    o.bleed = float4(bleed, 0);
    return o;
}

VisOut PSVisibilityRT(PVOut i)
{
    int2 px = int2(i.pos.xy);
    Surface s = LoadSurface(px);
    if (s.sky || s.kind == PIXEL_UNLIT)
        return MakeVis(1, 1, 0);
    GpuMaterial m = LoadMaterial(s.material);

    // 자기 면에 다시 맞지 않게 법선·카메라 쪽으로 조금 띄움 (멀수록 조금 더)
    float dist = length(gFrame.cameraPos - s.P);
    float eps = 0.0012 + dist * 0.00025;
    float3 o = s.P + s.N * eps + normalize(gFrame.cameraPos - s.P) * eps * 0.5;

    // 그림자: 픽셀 안 4 표본마다 해(달) 쪽으로 레이 하나. 레이를 해의 겉보기 크기 안에서 흩는다 →
    // 가리는 물체가 멀수록 가장자리가 넓게 번지고(반그림자), 풀잎처럼 바로 붙은 그림자는 또렷하게 남는다.
    // 흩는 무늬는 픽셀마다 고정이다 (프레임마다 바뀌지 않음 → 화면이 반짝이지 않음).
    // 잎을 비쳐 드는 빛(translucency)이 있는 재질은 해를 등진 면에서도 쏜다: 해가 잎 뒤에서 실제로 보이는지 알아야 한다.
    // 이때는 출발점을 해 쪽으로 띄운다 (법선 쪽으로 띄우면 잎이 제 그림자에 갇힌다).
    float3 L = -gFrame.sunDir;
    float sh = 1, shNear = 1;
    const bool massed = s.material == gFrame.groundMaterial || (m.flags & MATERIAL_THIN) != 0;
    const bool backlit = m.translucency > 0 && dot(s.N, L) <= 0;
    if (backlit)
        o = s.P + L * (eps * 3.0);
    if (dot(s.N, L) > 0 || backlit)
    {
        float3 fx = 0, fy = 0;
        if (s.kind != PIXEL_SECTION) PixelFootprint(px, s.P, s.N, fx, fy);
        float3 Tl = normalize(abs(L.y) < 0.9 ? cross(L, kUp) : cross(L, float3(1, 0, 0)));
        float3 Bl = cross(L, Tl);
        float rot = PixelRotation(px);
        float lit = 0, litNear = 0, count = 4;
        // 원판 위 8점 (황금각 나선) 가운데 홀수 번째 4점 먼저
        [unroll] for (int k = 0; k < 4; ++k)
        {
            int id = k * 2 + 1;
            float a = rot + id * 2.39996, r = sqrt((id + 0.5) / 8.0) * gFrame.sunSoftTan;
            float3 d = normalize(L + (Tl * cos(a) + Bl * sin(a)) * r);
            float3 ok = o + fx * kSub[k].x + fy * kSub[k].y;
            // 큐브 밖 물체도 가린다 (사실적). 단, 큐브에 잘린 단면은 목업처럼 바깥에 가리지 않음.
            float tmax = s.kind == PIXEL_SECTION ? CubeExitDistance(ok, d) : 80.0;
            const bool cast = CastShadow(ok, d, tmax, massed);
            lit += cast ? 0 : 1;
            // 풀잎끼리의 그림자 (드리운 그림자 속이면 셀 필요 없다 → 트인 것으로 둔다)
            if (massed)
                litNear += (cast || !Occluded(ok, d, 0, min(kNearPlant, tmax), RT_MASK_PLANT)) ? 1 : 0;
        }
        // 결과가 섞여 나온 픽셀(그림자 가장자리)만 나머지 4점을 더 쏜다 → 5단계 계단이 9단계로
        if (lit > 0.5 && lit < 3.5)
        {
            [unroll] for (int k2 = 0; k2 < 4; ++k2)
            {
                int id = k2 * 2;
                float a = rot + id * 2.39996, r = sqrt((id + 0.5) / 8.0) * gFrame.sunSoftTan;
                float3 d = normalize(L + (Tl * cos(a) + Bl * sin(a)) * r);
                float3 ok = o + fx * kSub[(k2 + 2) & 3].x + fy * kSub[(k2 + 2) & 3].y;
                float tmax = s.kind == PIXEL_SECTION ? CubeExitDistance(ok, d) : 80.0;
                lit += CastShadow(ok, d, tmax, massed) ? 0 : 1;
            }
            count = 8;
        }
        sh = lit / count;
        if (massed)
            shNear = litNear * 0.25;
    }

    // AO: 재질의 AO 거리 안에서 가려진 비율 (목업 AO 노드 Distance).
    // 같은 레이로 주변 물체 색도 모은다: 맞은 물체의 되비치는 색(재질 bounceColor, 지형은 그 자리 지면의 색조)을 더한다.
    float ao = 1;
    float3 bleed = 0;
    int n = int(gFrame.aoRays);
    if (n > 0 && m.aoDistance > 0)
    {
        float rot = PixelRotation(px);
        int hits = 0;
        [loop] for (int k = 0; k < n; ++k)
        {
            float3 d = normalize(HemisphereDir(s.N, k, n, rot));
            float tmax = s.kind == PIXEL_SECTION ? min(m.aoDistance, CubeExitDistance(o, d)) : m.aoDistance;
            uint id;
            float t;
            if (tmax > 0 && TraceHit(o, d, tmax, id, t))
            {
                ++hits;
                if (id == RT_TERRAIN_ID)
                    bleed += GroundHue((o + d * t).xz) * 0.4;
                else
                    bleed += LoadMaterial(id).bounceColor;
            }
        }
        ao = 1.0 - float(hits) / n;
        bleed /= n;
    }
    return MakeVis(sh, ao, bleed, shNear);
}

// ── 가시성: 대체 경로 (그림자 맵 + 화면공간 AO) ──────────────────
VisOut PSVisibilityRaster(PVOut i)
{
    int2 px = int2(i.pos.xy);
    Surface s = LoadSurface(px);
    if (s.sky || s.kind == PIXEL_UNLIT)
        return MakeVis(1, 1, 0);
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
    return MakeVis(sh, 1.0 - occ / kSamples, 0);   // 대체 경로: 주변 물체 색 없음
}

// ── 잡음 제거: À-trous 5×5, 깊이(평면 거리)·법선으로 가장자리 보존 ──
// AO와 주변 물체 색은 세 단계 모두 거친다.
// 드리운 그림자(r)는 첫 단계(간격 1)만 — 반그림자의 계단과 흩은 무늬를 없애고, 모양은 뭉개지 않는다.
// 풀잎끼리의 그림자(b, 식물·지면만)는 세 단계 모두 — 잎 하나하나의 그림자를 뭉개 큰 덩어리로 만든다.
VisOut PSDenoise(PVOut i)
{
    int2 px = int2(i.pos.xy);
    Texture2D<float4> src = Tex(gDraw.materialId);
    Texture2D<float4> srcBleed = Tex(gDraw.source2);
    float3 c = src.Load(int3(px, 0)).rgb;
    float3 cb = srcBleed.Load(int3(px, 0)).rgb;
    Texture2D<uint> gm = ResourceDescriptorHeap[gFrame.gMaterialIndex];
    const uint m0 = gm.Load(int3(px, 0));
    if (m0 == 0)
        return MakeVis(c.r, c.g, cb, c.b);
    int step = int(gDraw.pass);
    const uint mat0 = (m0 & 0xFFFF) - 1;
    const bool massed = mat0 == gFrame.groundMaterial || (LoadMaterial(mat0).flags & MATERIAL_THIN) != 0;
    float3 P0 = PixelWorld(px);
    float3 N0 = normalize(Tex(gFrame.gNormalIndex).Load(int3(px, 0)).xyz);
    float tol = 0.01 + 0.0015 * length(gFrame.cameraPos - P0);
    const float h[5] = { 1.0 / 16, 1.0 / 4, 3.0 / 8, 1.0 / 4, 1.0 / 16 };
    float sum = 0, sumSh = 0, sumNear = 0, wsum = 0;
    float3 sumBleed = 0;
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
            const float3 v = src.Load(int3(q, 0)).rgb;
            sum += v.g * w;
            sumSh += v.r * w;
            sumNear += v.b * w;
            sumBleed += srcBleed.Load(int3(q, 0)).rgb * w;
            wsum += w;
        }
    if (wsum <= 0)
        return MakeVis(c.r, c.g, cb, c.b);
    return MakeVis(step == 1 ? sumSh / wsum : c.r, sum / wsum, sumBleed / wsum, massed ? sumNear / wsum : c.b);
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

static const float kStrokeRelief = 3.0;   // 붓 자국 그림의 물감 두께가 밝기·채도를 흔드는 세기 (두께 1에서 밝기 약 +3%)
float4 PSResolve(PVOut i) : SV_Target
{
    int2 px = int2(i.pos.xy);
    Surface s = LoadSurface(px);
    if (s.sky)
        return 0;
    const float4 ga = Tex(gFrame.gAlbedoIndex).Load(int3(px, 0));
    float3 albedo = ga.rgb;
    if (s.kind == PIXEL_UNLIT)
        return float4(albedo, 1);
    GpuMaterial m = LoadMaterial(s.material);
    float3 vis = Tex(gFrame.visIndex).Load(int3(px, 0)).rgb;
    if (gFrame.debugView == 5) vis.r = 1;   // 확인용: 그림자 끔 (나머지는 그대로)
    // 식물·지면: 넓게 뭉갠 '풀잎끼리의 그림자'를 덩어리로 만들어 드리운 그림자에 곱한다. 드리운 그림자(vis.r)는 뭉개지 않아 모양이 그대로다.
    // 풀잎끼리의 그림자는 빛을 35%까지만 줄인다. 전부 반영하면 햇빛 드는 풀밭의 절반이 그늘색이 되어,
    // 정작 물체가 드리운 그림자와 구분이 안 됐다 (풀 속의 어두움은 AO가 이미 나타낸다).
    if (s.material == gFrame.groundMaterial || (m.flags & MATERIAL_THIN) != 0)
        vis.r *= lerp(0.65, 1.0, smoothstep(0.15, 0.55, vis.b));
    const bool underground = s.kind == PIXEL_SECTION || s.material == gFrame.sectionMaterial;
    const float3 bleed = Tex(gFrame.bleedIndex).Load(int3(px, 0)).rgb;
    // 붓결: 고정된 물체는 세계 좌표로 여기서 계산한다 (화면 픽셀당 한 번. G버퍼 패스에서 하면 풀의 겹쳐 그리기만큼 계산된다).
    // 뼈대 캐릭터는 G버퍼 패스가 물체 좌표로 계산해 알파에 담아 보낸다.
    // 붓자국이 화면에서 4픽셀보다 작아지면 줄이고 2픽셀에서 끈다. 픽셀 크기는 거리로 계산한다 —
    // 이 패스의 화면 미분은 물체 윤곽에서 튀어서, 풀밭처럼 윤곽이 촘촘한 곳에서 붓결이 통째로 꺼진다.
    float brush = 0, brushHue = 1.0;
    float3 N = s.N;
    if (s.stroke > 0)
    {
        // 붓 면 (아케인풍 칠): 붓 자국 칸마다 한 값을 쓴다 → 칸 하나가 한 번의 붓질처럼 한 면으로 칠해진다.
        //   칸 값에서 난수 셋을 만든다: 색을 흔드는 값, 법선을 기울이는 방향과 크기.
        //   법선을 칸마다 한 방향으로 기울이면 명암 경계가 칸 단위로 꺾이고, 곡면이 각진 면들로 나뉘어 보인다.
        //   기울인 법선은 여기서만 쓴다 (외곽선 패스는 G버퍼의 원래 법선으로 평평한 면을 가려낸다).
        const float amt = m.strokeAmount * gFrame.strokeStrength;
        const float3 r = frac(s.stroke * float3(127.1, 311.7, 74.7));
        const float3 T = normalize(abs(N.y) < 0.9 ? cross(N, kUp) : cross(N, float3(1, 0, 0)));
        const float3 B = cross(N, T);
        // 기울기는 최대 10°쯤. 더 크면 빛이 비스듬히 닿는 넓은 평면(밤의 단면 벽)이 밝은 칸·어두운 칸으로 바둑판처럼 갈린다
        const float a = r.y * 6.2831853, tilt = 0.18 * amt * (0.35 + 0.65 * r.z);
        N = normalize(N + (T * cos(a) + B * sin(a)) * tilt);
        brush = (r.x * 2.0 - 1.0) * amt * 1.5;    // 덧칠 색: 칸마다 밝기 ±5%, 채도 ±15%. 색상은 ±2°만 (아케인: 색을 엄격히 통제)
        brushHue = 0.35;
        if (gFrame.strokeTexture > 0)
            // 붓 자국 그림: G버퍼 알파 = 그 자리 물감의 두께 (Common.hlsli StrokePaint). 물감이 두꺼운 줄은 조금 밝고 진하게,
            // 옅은 줄은 그 반대로 칠한다 → 붓 자국 안에 붓털이 지나간 결이 보인다. 바탕 칸(kStrokeBase)은 변화가 없다.
            brush += (ga.a / 0.9 - kStrokeBase) * kStrokeRelief * amt * gFrame.strokeTexture;
        else
            // 칸 가장자리는 아주 살짝 어둡게 (겹쳐 칠한 붓 자국의 경계). 세게 하면 스테인드글라스처럼 보인다
            albedo *= 1.0 - 0.03 * amt * (1.0 - smoothstep(0.0, 0.5, ga.a / 0.9));
    }
    else if (m.brushAmount > 0)
    {
        const float b = ga.a < 0.95 ? ga.a / 0.9 * 2.0 - 1.0 : BrushField(s.P * m.brushScale);
        const float dabPx = 1.0 / max(m.brushScale * gFrame.pixelScale * length(gFrame.cameraPos - s.P), 1e-5);
        brush = b * m.brushAmount * saturate((dabPx - 2.0) * 0.5);
    }
    PaintOut t = PainterShade(albedo, m, N, s.P, underground, vis.r, vis.g, bleed, brush, brushHue);
    if (gFrame.debugView == 13)  // 확인용: 잎을 비쳐 드는 빛의 양
        return float4(t.through.xxx, 1);
    if (gFrame.debugView == 15)  // 확인용: 붓 자국 그림의 물감 두께 (붓 면이 없는 곳은 검정)
        return float4((s.stroke > 0 ? ga.a / 0.9 : 0.0).xxx, 1);
    if (gFrame.debugView == 16)  // 확인용: 붓 자국(칸)마다 다른 색 (붓 면이 없는 곳은 검정)
        return float4(s.stroke > 0 ? frac(s.stroke * float3(127.1, 311.7, 74.7)) : 0.0.xxx, 1);
    if (gFrame.debugView == 9)   // 확인용: 붓결 값
        return float4((brush * 0.5 + 0.5).xxx, 1);
    if (gFrame.debugView == 8)   // 확인용: 주변 물체 색에서 온 빛 (4배 밝게)
        return float4(t.bleed * 4.0, 1);
    if (gFrame.debugView == 6)   // 확인용: 명암 단계 (그늘 남색 / 중간 초록 / 빛 노랑)
        return float4(lerp(lerp(float3(0.08, 0.14, 0.42), float3(0.30, 0.50, 0.22), t.mid), float3(1.0, 0.86, 0.40), t.lit), 1);
    if (gFrame.debugView == 7)   // 확인용: 환경광만
        return float4(t.ambient, 1);
    t.color = CutHighlight(m, t.color, s.N, s.P, t.lit);
    // 용암의 빛: 액체 지도의 알파 = 그 자리에 닿는 용암빛. 지면에 가까울수록, 옆·아래를 보는 면일수록 세다.
    // 가까운 용암에서 퍼진 빛을 지도로 읽는 것이라 가리는 물체의 그림자는 없다.
    const float glow = LiquidMap(s.P.xz).a * gFrame.lavaLight;
    if (glow > 0.003)
    {
        const float away = abs(s.P.y - TerrainHeight(s.P.xz));   // 지면에서 위로든 (땅속 단면이면) 아래로든 멀어질수록 약하다
        t.color += albedo * float3(1.00, 0.42, 0.13) * (glow * glow * 2.6 * lerp(1.0, 0.6, saturate(s.N.y)) * exp(-away / 1.2));
    }
    return float4(t.color, 1);
}

// ── 빛줄기 (숲의 갓레이) — 틈 지도 ─────────────────────────────
// 수관 아래 평면에서 잎을 다 지나온 햇빛이 닿는 곳 (1 = 닿음, 0 = 가림, -1 = 숲이 아님).
// 이 지도를 흐려 빛줄기의 마스크를 만들고 (Shafts.hlsl), CPU가 가끔 읽어 수관 그늘 비율을 잰다 (LightShafts).
float ShadowPoint(float3 p)
{
    float4 s = mul(float4(p, 1), gFrame.lightViewProj);
    float2 uv = s.xy * float2(0.5, -0.5) + 0.5;
    if (any(uv < 0) || any(uv > 1) || s.z > 1)
        return 1;
    Texture2D<float> sm = ResourceDescriptorHeap[gFrame.shadowMapIndex];
    return sm.SampleCmpLevelZero(gShadowSampler, uv, s.z);
}

// 레이 트레이싱: 칸 안 네 점에서 해 쪽으로 레이를 쏜다 (실제 잎). 바람에 움직인 지금의 수관 그대로이고 그림자 맵이 필요 없다.
float PSGapMapRT(PVOut i) : SV_Target
{
    float3 q = float3(gFrame.gapOrigin.x + i.uv.x * gFrame.gapSize, gFrame.gapPlaneY, gFrame.gapOrigin.y + i.uv.y * gFrame.gapSize);
    if (GroundColor(q.xz).a <= 0.3)
        return -1;   // 숲이 아님
    const float3 L = -gFrame.sunDir;
    const float h = gFrame.gapSize / 128.0 * 0.25;
    float lit = 0;
    [unroll] for (int k = 0; k < 4; ++k)
    {
        const float3 p = q + float3((k & 1) ? h : -h, 0, (k & 2) ? h : -h);
        lit += Occluded(p, L, 0.0, 80.0, 0xFF) ? 0.0 : 0.25;
    }
    return lit;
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
