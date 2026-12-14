// Terrain.hlsl — 하이트맵 지형 윗면, 수면, 큐브 옆면 단면 벽 (기획안 9장: 옆면에 흙층·돌이 보인다).
// 정점 버퍼 없음: 정점 번호로 위치를 계산하고 높이는 높이맵 텍스처에서 읽는다.
// 색은 셰이딩목업 scene_s1.py 의 b_ground(지면 색 지도 + 옆면 층) / water 재질을 옮김.
#include "Common.hlsli"

// 지형·물·단면 재질 값(tint 등)은 렌더러 내장 재질 (Renderer.cpp)

struct TVOut
{
    float4 pos : SV_Position;
    float3 wp  : WORLDPOS;
    float3 nrm : NORMAL;
};

float2 GridXZ(uint vid)
{
    uint n = gFrame.terrainGridSize;
    return gFrame.terrainGridOrigin + float2(vid % n, vid / n) * gFrame.heightCellSize;
}

TVOut TerrainVertex(uint vid)
{
    float cell = gFrame.heightCellSize;
    float2 xz = GridXZ(vid);
    int2 t = int2(round((xz - gFrame.heightOrigin) / cell));

    float h = HeightTexel(t);
    float hl = HeightTexel(t + int2(-1, 0)), hr = HeightTexel(t + int2(1, 0));
    float hd = HeightTexel(t + int2(0, -1)), hu = HeightTexel(t + int2(0, 1));

    TVOut o;
    o.wp = float3(xz.x, h, xz.y);
    o.nrm = normalize(float3(hl - hr, 2.0 * cell, hd - hu));
    o.pos = mul(float4(o.wp, 1), gFrame.viewProj);
    return o;
}

TVOut VSTerrain(uint vid : SV_VertexID) { return TerrainVertex(vid); }

TVOut VSTerrainShadow(uint vid : SV_VertexID)
{
    TVOut o = TerrainVertex(vid);
    o.pos = mul(float4(o.wp, 1), gFrame.lightViewProj);
    return o;
}

void PSTerrainShadow(TVOut i) { ClipToCube(i.wp); }

// 셀 노이즈 거리 (Voronoi F1) — 옆면 자갈
float CellDistance(float2 p)
{
    float2 i = floor(p), f = frac(p);
    float d = 1e9;
    [unroll] for (int y = -1; y <= 1; ++y)
        [unroll] for (int x = -1; x <= 1; ++x)
        {
            float2 g = float2(x, y);
            float2 o = float2(Hash21(i + g), Hash21(i + g + 19.7));
            d = min(d, length(g + o - f));
        }
    return d;
}

// 옆면·가파른 비탈의 흙층: 높이 + 노이즈로 나눈 6색 띠 + 자갈
float3 StrataColor(float3 wp, float along)
{
    float zz = wp.y + (Fbm3(wp * 1.6, 3) - 0.5) * 2.0 * 0.35;
    // 띠의 자리는 큐브 깊이에 대한 비율이다 (깊이 2.4m일 때 2.75m에 걸쳐 여섯 띠). 큐브가 담는 범위를 넓혀도 단면에 띠가 같은 자리에 놓인다.
    // 띠 경계의 굴곡(위 줄)과 자갈은 세계의 크기 그대로다 → 큐브가 넓어지면 다른 물체처럼 작게 보인다.
    float f = saturate((zz - gFrame.cubeMin.y) / (gFrame.sectionDepth * (2.75 / 2.4)));
    // 층 경계: 딱 끊지 않고 좁은 폭으로 넘어간다 (폭은 화면 1픽셀 이상)
    float s = max(0.008, 0.7 * fwidth(f));
    float3 c = Hex(0x6E675F);
    c = lerp(c, Hex(0x8E7B66), smoothstep(0.22 - s, 0.22 + s, f));
    c = lerp(c, Hex(0x9A7258), smoothstep(0.42 - s, 0.42 + s, f));
    c = lerp(c, Hex(0x6B4A39), smoothstep(0.62 - s, 0.62 + s, f));
    c = lerp(c, Hex(0x55392C), smoothstep(0.80 - s, 0.80 + s, f));
    c = lerp(c, Hex(0x4A3328), smoothstep(0.86 - s, 0.86 + s, f));
    float peb = Ramp(0.09, 0.06, CellDistance(float2(along, wp.y) * 7.0));
    return lerp(c, Hex(0xB8AA98), peb);
}

// 붓 면 (아케인풍 칠): 지면은 세계 좌표의 칸. 옆면·단면은 가로로 길쭉하게 (지층을 따라 옆으로 칠한 붓질).
// 붓 자국 그림이 켜져 있으면 칸마다 실제 붓 자국을 찍는다 (Common.hlsli StrokePaint): 옆면·단면은 가로로 그은 붓질,
// 지면은 방향이 없어 칸마다 아무 쪽으로나 돌려 찍는다. N = 면의 법선, dwx·dwy = 세계 좌표의 화면 미분.
void TerrainStroke(uint material, float3 wp, bool wall, float3 N, float3 dwx, float3 dwy, out float stroke, out float alpha)
{
    stroke = 0;
    alpha = 1.0;
    GpuMaterial m = LoadMaterial(material);
    if (m.strokeScale > 0 && gFrame.strokeStrength > 0)
    {
        const float3 scale = (wall ? float3(0.42, 1.3, 0.42) : float3(1.0, 0.55, 1.0)) * m.strokeScale;
        float h, e;
        float3 c;
        if (gFrame.strokeTexture > 0)
        {
            float3 t1 = wall ? cross(kUp, N) : float3(1, 0, 0) - N * N.x;
            t1 = dot(t1, t1) > 1e-4 ? normalize(t1) : float3(1, 0, 0);
            const float3 t2 = normalize(cross(N, t1));
            // 그림 한 장이 길이:폭 = kStampAspect가 되게: 옆면의 칸 좌표는 가로 0.42배·세로 1.3배다. 지면은 늘이지 않은 칸이라 폭을 줄인다 (Mesh.hlsl MeshStroke).
            const float2 size = wall ? float2(kStampAspect * kStampWide * 0.42 / 1.3, kStampWide) : float2(kStampAspect, 1.0) * (kStampWide * 0.55);
            StrokePaint(wp * scale, t1, t2, size, wall ? kStampTurn : 6.2832, dwx * scale, dwy * scale, h, e, c);
        }
        else
            StrokeCell(wp * scale, h, e, c);
        stroke = max(h, 1.0 / 255.0);
        alpha = e * 0.9;
    }
}

GBufferOut PSTerrain(TVOut i)
{
    ClipToCube(i.wp);
    const float3 dwx = ddx(i.wp), dwy = ddy(i.wp);
    float3 N = normalize(i.nrm);
    const bool wall = N.y <= 0.6;
    float3 base = wall ? StrataColor(i.wp, i.wp.x + i.wp.z) : GroundColor(i.wp.xz).rgb;
    float stroke, alpha;
    TerrainStroke(gFrame.groundMaterial, i.wp, wall, N, dwx, dwy, stroke, alpha);
    return MakeGBuffer(base, N, gFrame.groundMaterial, PIXEL_LIT, 0, alpha, stroke);
}

// ── 수면 (물·용암) ───────────────────────────────────────────────
// 수면 높이 지도로 격자를 띄우고, 액체가 지형보다 낮은 곳은 버린다. 무엇이 어디로 흐르는지는 액체 지도가 준다 (Common.hlsli LiquidMap).
TVOut VSWater(uint vid : SV_VertexID)
{
    float2 xz = GridXZ(vid);
    TVOut o;
    o.wp = float3(xz.x, WaterLevel(xz), xz.y);
    o.nrm = kUp;
    o.pos = mul(float4(o.wp, 1), gFrame.viewProj);
    return o;
}

// 물·용암의 무늬는 아케인의 2D 효과가 가진 성질을 따른다 (기술/아케인풍_렌더링_조사.md §8.5.2):
//   손으로 한 장씩 그린 그림처럼 시간이 끊기고(초당 12~24장), 평평하게 칠하고, 모양의 가장자리가 또렷하다.
// 그래서 무늬의 시간을 계단으로 끊고(StepTime), 노이즈를 문턱값으로 잘라 모양을 만든다. 수면의 높이와 그림자는 끊지 않는다.
float StepTime(float fps) { return floor(gFrame.time * fps) / fps; }

// 흐름 지도로 무늬를 민다: 반 주기 어긋난 두 층 (Valve, "Water Flow in Portal 2").
//   한 층은 주기 동안 흐름을 따라 밀리다가 되감긴다. 되감기는 순간에는 다른 층만 보이게 섞는다 (wb = 둘째 층의 비율).
//   scatter = 1이면 되감기는 때를 자리마다 다르게 한다 (수면 전체가 한꺼번에 바뀌지 않게). 층을 부드럽게 섞는 무늬(물)에 쓴다.
struct FlowLayers
{
    float2 a, b;   // 두 층의 무늬 좌표
    float  wb;
};
FlowLayers Flow(float2 xz, float2 flow, float t, float cycle, float scatter)
{
    const float p = frac(t / cycle + scatter * ValueNoise(xz * 0.2));
    FlowLayers f;
    f.a = xz - flow * (p * cycle);
    f.b = xz - flow * (frac(p + 0.5) * cycle) + 37.3;
    f.wb = abs(p * 2.0 - 1.0);
    return f;
}

// 흐름 방향으로 늘인 좌표 (along = 흐름 방향 배율, across = 가로 배율. 작을수록 그쪽으로 길다)
float2 Stretch(float2 q, float2 dir, float2 scale)
{
    return float2(dot(q, dir) * scale.x, dot(q, float2(-dir.y, dir.x)) * scale.y);
}

// ── 물 ──
// 색: 흐름 방향으로 길게 늘어난 두 색 얼룩 (목업 water 재질 '#79A6CC' / '#9CC0DE'). 흐름을 따라 떠내려간다.
// 거품: 노이즈를 문턱값으로 잘라 흰 모양을 만든다. 얕을수록 문턱이 낮아 물가에서는 이어지고, 깊은 곳에는 빠른 물살에만
//       드문드문 뜬다. 수심 = 수면 높이 − 지형 높이라서 깊이 버퍼를 비교하지 않아도 된다. 물가에는 가는 선이 하나 더 붙는다.
// 잔물결: 법선을 조금 흔든다 (끊긴 점 하이라이트는 물 재질의 specThreshold로 툰 결정에서).
GBufferOut WaterSurface(float3 wp, float4 liquid, float depth)
{
    const float t = StepTime(12.0);
    const float2 flow = LiquidFlow(liquid);
    const float speed = length(flow);
    const float2 dir = speed > 0.02 ? flow / speed : float2(0.7071, 0.7071);
    const float moving = saturate(speed / 0.15);
    const FlowLayers f = Flow(wp.xz, flow, t, 2.4, 1.0);

    const float2 blotch = lerp(float2(0.55, 0.55), float2(0.30, 0.77), moving);
    const float na = Ramp(0.40, 0.65, Fbm3(float3(Stretch(f.a, dir, blotch) * 2.2, t * 0.03), 2));
    const float nb = Ramp(0.40, 0.65, Fbm3(float3(Stretch(f.b, dir, blotch) * 2.2, t * 0.03 + 7.1), 2));
    float3 base = lerp(Hex(0x79A6CC), Hex(0x9CC0DE), lerp(na, nb, f.wb));

    const float2 fleck = lerp(float2(1.0, 1.0), float2(0.40, 1.0), moving);
    const float2 qa = Stretch(f.a, dir, fleck) * 8.5, qb = Stretch(f.b, dir, fleck) * 8.5;
    const float fa = 0.65 * ValueNoise(qa) + 0.35 * ValueNoise(qa * 2.3 + 7.7);
    const float fb = 0.65 * ValueNoise(qb) + 0.35 * ValueNoise(qb * 2.3 + 7.7);
    const float fn = lerp(fa, fb, f.wb);
    const float cutoff = lerp(0.34, lerp(1.05, 0.76, saturate(speed / 0.5)), saturate(depth / 0.14));
    const float aa = max(fwidth(fn), 0.015);
    float foam = smoothstep(cutoff - aa, cutoff + aa, fn);
    const float lineWidth = 0.020 + 0.018 * (fn - 0.5);                       // 물가 선: 폭이 조금씩 일렁인다
    foam = max(foam, 1.0 - smoothstep(lineWidth, lineWidth + max(fwidth(depth), 0.004), depth));
    base = lerp(base, Hex(0xE6F0F5), foam);

    const float2 ra = float2(ValueNoise(f.a * 9.0 + t * 0.4), ValueNoise(f.a * 9.0 + 31.0 - t * 0.3)) - 0.5;
    const float2 rb = float2(ValueNoise(f.b * 9.0 + t * 0.4), ValueNoise(f.b * 9.0 + 31.0 - t * 0.3)) - 0.5;
    const float2 r = lerp(ra, rb, f.wb) * (1.0 - foam);                       // 거품 위는 평평하게 (하이라이트가 끊기지 않게)
    return MakeGBuffer(base, normalize(float3(r.x * 0.12, 1, r.y * 0.12)), gFrame.waterMaterial, PIXEL_LIT);
}

// ── 용암 ──
// 식은 껍질(판)과 그 사이의 녹은 곳. 판은 칸 무늬(보로노이)다 — 칸 하나 = 판 하나, 칸의 경계 = 빛나는 틈.
//   조명을 받지 않고 스스로 빛난다 (PIXEL_UNLIT). 둘레를 비추는 빛은 툰 결정 패스가 액체 지도의 알파로 더한다 (Lighting.hlsl).
//   물보다 느리게 끊긴다 (초당 10장).
//   heat = 그 자리가 얼마나 뜨거운가 (0 = 가장자리의 식은 곳, 1 = 깊고 흐름이 빠른 한가운데). 뜨거울수록 틈이 넓다.
//   색은 팔레트의 불 색이다: 불씨 주황 #CE7C4A, 민들레 금빛 #DAB564, 광대버섯 적색 #AB5548.
//
// 판은 흐름을 따라 떠내려간다 (흐름 두 층, Flow). 한 층이 되감기는 것을 감추는 방법:
//   판을 통째로 바꾸면 붓 자국이 갑자기 뜨는 것처럼 보였다 (사용자 지적 2026-12-13). 두 층을 반투명하게 섞으면 틈이 유령처럼 비친다.
//   → 판의 "크기"를 바꾼다. 되감길 때가 가까운 층의 판은 가장자리부터 녹아 줄어들어 사라지고,
//     다른 층의 판은 작은 점에서 굳기 시작해 자란다. 화면에는 두 층 가운데 판이 있는 쪽이 보인다.
//     모든 값이 이어져 있어 갑자기 나타나거나 잘리는 것이 없다.

// 판 하나 (2D 보로노이). h = 판마다 다른 값. g = 판 가장자리에서 0, 판 가운데로 갈수록 커지는 값 (잘리지 않는다 → 문턱을 올리면 판이 가운데로 줄어든다).
void LavaPlate(float2 p, out float h, out float g)
{
    p += 0.12 * (float2(ValueNoise(p * 1.7 + 5.3), ValueNoise(p * 1.7 + 23.1)) - 0.5) * 2.0;   // 가장자리가 자로 그은 선이 되지 않게
    const float2 ip = floor(p), fp = frac(p);
    float d1 = 1e9, d2 = 1e9;
    float2 id = 0;
    [unroll] for (int y = -1; y <= 1; ++y)
        [unroll] for (int x = -1; x <= 1; ++x)
        {
            const float2 c = float2(x, y);
            const float2 r = c + float2(Hash21(ip + c), Hash21(ip + c + 19.7)) - fp;
            const float d = dot(r, r);
            if (d < d1)
            {
                d2 = d1;
                d1 = d;
                id = ip + c;
            }
            else if (d < d2)
                d2 = d;
        }
    h = Hash21(id * 1.37 + 11.5);
    g = sqrt(d2) - sqrt(d1);
}

GBufferOut LavaSurface(float3 wp, float4 liquid, float depth)
{
    const float t = StepTime(10.0);
    const float2 flow = LiquidFlow(liquid);
    const float speed = length(flow);
    const FlowLayers f = Flow(wp.xz, flow, t, 7.0, 1.0);
    const float heat = saturate(0.15 + 0.55 * saturate(depth / 0.25) + 0.5 * saturate(speed / 0.25));
    const float night = lerp(0.55, 1.0, gFrame.dayFactor);   // 밤에는 식은 판이 더 어둡다

    // 두 층의 판. 크기: 되감길 때(그 층의 비율 0)에는 0, 한가운데에서는 다 자란 크기.
    float ha, ga, hb, gb;
    LavaPlate(f.a * 2.4, ha, ga);
    LavaPlate(f.b * 2.4 + 5.9, hb, gb);
    const float gap = lerp(0.03, 0.10, heat);                 // 다 자란 판 사이 틈의 반폭 (칸 단위. 칸 하나 = 약 42cm)
    const float sa = ga - lerp(1.30, gap, smoothstep(0.0, 0.7, 1.0 - f.wb));
    const float sb = gb - lerp(1.30, gap, smoothstep(0.0, 0.7, f.wb));
    const float s = max(sa, sb);                              // 양수 = 판 위 (가장자리에서 안쪽으로), 음수 = 녹은 곳 (판에서 멀어질수록 작다)
    const float h = sa > sb ? ha : hb;

    float3 c;
    if (s > 0)
    {
        // 판: 판마다 조금 다른 어두운 색. 몇몇 판은 속이 비쳐 검붉게 달아올랐다 식는다. 가장자리는 달궈져 붉다.
        c = lerp(Hex(0x241B19), Hex(0x3D2C27), frac(h * 7.31)) * night;
        const float ember = smoothstep(0.55, 0.9, 0.5 + 0.5 * sin(t * 0.7 + h * 39.0)) * step(0.6, h) * heat;
        c = lerp(c, Hex(0x7A2F22), ember * 0.8);
        c = lerp(Hex(0xAB5548) * 0.9, c, smoothstep(0.0, 0.07, s));
    }
    else
    {
        // 녹은 곳: 판 바로 옆은 불씨 주황, 조금 떨어지면 금빛. 넓게 열린 곳에는 흐름을 따라 늘어난 두 색 얼룩이 흐른다.
        const float m = -s;
        const float2 dir = speed > 0.02 ? flow / speed : float2(0.7071, 0.7071);
        const float2 streak = lerp(float2(1.0, 1.0), float2(0.35, 1.3), saturate(speed / 0.15));
        const float na = Fbm3(float3(Stretch(f.a, dir, streak) * 3.0, t * 0.05), 2);
        const float nb = Fbm3(float3(Stretch(f.b, dir, streak) * 3.0, t * 0.05 + 7.1), 2);
        const float3 open = lerp(Hex(0xE8924E) * 1.45, Hex(0xFFE08A) * 1.3, Ramp(0.42, 0.58, lerp(na, nb, f.wb)));
        c = Hex(0xCE7C4A) * 1.5;
        c = lerp(c, Hex(0xFFE08A) * 1.3, smoothstep(0.030, 0.045, m));
        c = lerp(c, open, smoothstep(0.10, 0.22, m));
    }
    // 둑에 닿은 가장자리는 식어서 굳었다
    c = lerp(Hex(0x1E1716) * night, c, smoothstep(0.015, 0.05, depth));
    return MakeGBuffer(c, kUp, gFrame.waterMaterial, PIXEL_UNLIT);
}

GBufferOut PSWater(TVOut i)
{
    ClipToCube(i.wp);
    const float depth = i.wp.y - TerrainHeight(i.wp.xz);
    if (depth <= 0.002)
        discard;
    const float4 liquid = LiquidMap(i.wp.xz);
    if (liquid.b > 0.5)
        return LavaSurface(i.wp, liquid, depth);
    return WaterSurface(i.wp, liquid, depth);
}

// ── 단면 벽 ─────────────────────────────────────────────────────
// 인스턴스 번호 = 옆면 (0 서, 1 동, 2 남, 3 북). 정점 2개(위·아래)가 한 점.
// 점은 셀 경계와 셀 대각선 교차점에 놓아, 윗선이 지형 삼각형과 정확히 같은 꺾은선이 된다.
// 물이 지형보다 높은 곳은 벽을 수면까지 올리고 그 부분을 물 단면으로 칠한다.
struct SVOut
{
    float4 pos      : SV_Position;
    float3 wp       : WORLDPOS;
    float  surfaceY : SURFACE;
    nointerpolation float3 nrm : NORMAL;
};

SVOut VSSection(uint vid : SV_VertexID, uint side : SV_InstanceID)
{
    uint p = vid >> 1;
    bool bottom = (vid & 1) != 0;
    float cell = gFrame.heightCellSize;
    bool alongZ = side < 2;

    float fixedC = side == 0 ? gFrame.cubeMin.x : side == 1 ? gFrame.cubeMax.x
                 : side == 2 ? gFrame.cubeMin.z : gFrame.cubeMax.z;
    float sideMin = alongZ ? gFrame.cubeMin.z : gFrame.cubeMin.x;
    float sideMax = alongZ ? gFrame.cubeMax.z : gFrame.cubeMax.x;
    float orgFixed = alongZ ? gFrame.heightOrigin.x : gFrame.heightOrigin.y;
    float orgAlong = alongZ ? gFrame.heightOrigin.y : gFrame.heightOrigin.x;

    float ff = frac((fixedC - orgFixed) / cell);              // 고정 축의 셀 안 위치 = 대각선이 지나는 위치
    float startCell = floor((sideMin - orgAlong) / cell);
    float u = orgAlong + (startCell + float(p >> 1) + ((p & 1) ? ff : 0.0)) * cell;
    u = clamp(u, sideMin, sideMax);

    float2 xz = alongZ ? float2(fixedC, u) : float2(u, fixedC);
    float top = TerrainHeight(xz);
    float water = WaterLevel(xz);

    SVOut o;
    o.wp = float3(xz.x, bottom ? gFrame.cubeMin.y : max(top, water), xz.y);
    o.surfaceY = top;
    o.nrm = side == 0 ? float3(-1, 0, 0) : side == 1 ? float3(1, 0, 0)
          : side == 2 ? float3(0, 0, -1) : float3(0, 0, 1);
    o.pos = mul(float4(o.wp, 1), gFrame.viewProj);
    return o;
}

GBufferOut PSSection(SVOut i)
{
    const float3 dwx = ddx(i.wp), dwy = ddy(i.wp);
    float along = i.wp.x + i.wp.z;
    if (i.wp.y > i.surfaceY + 0.001)
    {
        const float below = WaterLevel(i.wp.xz) - i.wp.y;
        const float d = saturate(below / 0.5);
        if (LiquidMap(i.wp.xz).b > 0.5)
        {
            // 용암 단면: 맨 위는 식은 껍질, 그 아래는 녹은 속 (위가 가장 밝고 아래로 갈수록 검붉다). 스스로 빛난다.
            float3 c = lerp(Hex(0xFFE08A) * 1.3, Hex(0xCE7C4A) * 1.3, saturate(d * 2.5));
            c = lerp(c, Hex(0x8E3A22), saturate(d * 1.6 - 0.5));
            c = lerp(Hex(0x2A1F1C) * lerp(0.55, 1.0, gFrame.dayFactor), c, smoothstep(0.03, 0.045, below));
            return MakeGBuffer(c, i.nrm, gFrame.waterMaterial, PIXEL_UNLIT);
        }
        // 물 단면: 위는 밝고 아래로 갈수록 짙은 물색
        return MakeGBuffer(lerp(Hex(0x9CC0DE), Hex(0x6F9BC4), d), i.nrm, gFrame.waterMaterial, PIXEL_LIT);
    }
    float stroke, alpha;
    TerrainStroke(gFrame.sectionMaterial, i.wp, true, normalize(i.nrm), dwx, dwy, stroke, alpha);
    return MakeGBuffer(StrataColor(i.wp, along), i.nrm, gFrame.sectionMaterial, PIXEL_LIT, 0, alpha, stroke);
}
