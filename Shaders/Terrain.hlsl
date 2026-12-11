// Terrain.hlsl — 하이트맵 지형 윗면, 수면, 큐브 옆면 단면 벽 (기획안 9장: 옆면에 흙층·돌이 보인다).
// 정점 버퍼 없음: 정점 번호로 위치를 계산하고 높이는 높이맵 텍스처에서 읽는다.
// 색은 셰이딩목업 scene_s1.py 의 b_ground(지면 색 지도 + 옆면 층) / water 재질을 옮김.
#include "Common.hlsli"

static const float3 kTintGround = float3(0.60, 0.64, 0.86);   // scene_s1 ground tint
static const float3 kTintWater = float3(0.62, 0.70, 0.90);    // lib4 TINT water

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

// 옆면·가파른 비탈의 흙층 (b_ground 'side': 높이 + 노이즈로 끊은 6색 CONSTANT 램프 + 자갈)
float3 StrataColor(float3 wp, float along)
{
    float zz = wp.y + (Fbm3(wp * 1.6, 3) - 0.5) * 2.0 * 0.35;
    float f = saturate((zz - gFrame.cubeMin.y) / 2.75);
    float3 c = f < 0.22 ? Hex(0x6E675F) : f < 0.42 ? Hex(0x8E7B66) : f < 0.62 ? Hex(0x9A7258)
             : f < 0.80 ? Hex(0x6B4A39) : f < 0.86 ? Hex(0x55392C) : Hex(0x4A3328);
    float peb = Ramp(0.09, 0.06, CellDistance(float2(along, wp.y) * 7.0));
    return lerp(c, Hex(0xB8AA98), peb);
}

MainOut PSTerrain(TVOut i)
{
    ClipToCube(i.wp);
    float3 N = normalize(i.nrm);
    float4 g = GroundColor(i.wp.xz);
    bool top = N.y > 0.6;
    if (gFrame.debugView == 3) { MainOut d; d.color = float4(g.aaa * g.aaa, 1); d.deep = 0; return d; }
    float3 base = top ? g.rgb : StrataColor(i.wp, i.wp.x + i.wp.z);
    // 풀에 덮인 땅은 풀 그늘 안 (긴 풀 초지일수록)
    float sh = SampleShadow(i.wp, N) * (top ? Ramp(0.35, 0.6, g.a) : 1.0);
    ToonOut t = ToonShadeEx(base, kTintGround, N, i.wp, 0, sh);
    if (top) t.color = lerp(t.color, t.deep, Ramp(0.52, 0.42, g.a) * 0.4);   // 풀에 덮인 땅 (ground aostr 0.4)
    return MakeOut(t, 0.4);
}

// ── 수면 ────────────────────────────────────────────────────────
// 수면 높이 지도로 격자를 띄우고, 물이 지형보다 낮은 곳은 버린다.
TVOut VSWater(uint vid : SV_VertexID)
{
    float2 xz = GridXZ(vid);
    TVOut o;
    o.wp = float3(xz.x, WaterLevel(xz), xz.y);
    o.nrm = kUp;
    o.pos = mul(float4(o.wp, 1), gFrame.viewProj);
    return o;
}

float3 WaterBase(float3 wp)
{
    // b_noise_s('#79A6CC', '#9CC0DE', 1.2, 늘림 (1,3,1)) — 흐름 방향으로 길게 늘어난 얼룩
    float2 along = normalize(float2(1, 1));
    float2 q = float2(dot(wp.xz, along) * 0.30, dot(wp.xz, float2(-along.y, along.x)) * 0.77);
    float n = Ramp(0.40, 0.65, Fbm3(float3(q * 2.2, gFrame.time * 0.03), 2));
    return lerp(Hex(0x79A6CC), Hex(0x9CC0DE), n);
}

MainOut PSWater(TVOut i)
{
    ClipToCube(i.wp);
    if (i.wp.y <= TerrainHeight(i.wp.xz) + 0.002)
        discard;
    // 끊긴 점 하이라이트: 잔물결 법선
    float2 r = float2(ValueNoise(i.wp.xz * 9.0 + gFrame.time * 0.4), ValueNoise(i.wp.xz * 9.0 + 31.0 - gFrame.time * 0.3)) - 0.5;
    float3 N = normalize(float3(r.x * 0.12, 1, r.y * 0.12));
    ToonOut t = ToonShadeEx(WaterBase(i.wp), kTintWater, kUp, i.wp, 0);
    float3 V = normalize(gFrame.cameraPos - i.wp);
    float s = Ramp(0.9985, 0.9990, dot(reflect(-V, N), -gFrame.sunDir)) * t.lit;
    t.color = lerp(t.color, float3(1.6, 1.55, 1.4), s);
    return MakeOut(t, 0);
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

MainOut PSSection(SVOut i)
{
    float along = i.wp.x + i.wp.z;
    if (i.wp.y > i.surfaceY + 0.001)
    {
        // 물 단면: 위는 밝고 아래로 갈수록 짙은 물색
        float d = saturate((WaterLevel(i.wp.xz) - i.wp.y) / 0.5);
        float3 w = lerp(Hex(0x9CC0DE), Hex(0x6F9BC4), d);
        return MakeOut(ToonShadeEx(w, kTintWater, i.nrm, i.wp, 0, 1), 0);
    }
    return MakeOut(ToonShadeEx(StrataColor(i.wp, along), kTintGround, i.nrm, i.wp, 0), 0.4);
}
