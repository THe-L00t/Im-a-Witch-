// Outline.hlsl — 외곽선: G버퍼(물체 번호·깊이·법선)에서 가장자리를 찾아 선을 긋는 화면 패스.
//
// 사용자 지시 (2026-12-12): "테두리 방식도 더 정확한거로 바꿔" — 역방향 껍질(정점을 법선으로 밀기)은 쓰지 않는다.
//   껍질은 각진 모서리에서 끊기고, 두께가 고르지 않고, 붙은 물체 사이에서 선이 묻혔다.
// 방식: 선의 위치와 두께를 픽셀 단위로 직접 정한다.
//   1) 물체 사이 선: 이웃 픽셀이 다른 물체·재질·종류이면 경계다. 선의 주인은 카메라에 가까운 쪽
//      (맞닿아 있으면 외곽선 재질 쪽)이고, 선은 주인의 바깥쪽 픽셀에 그린다 — 물체 자신의 픽셀은 덮지 않는다.
//      주인 재질에 MATERIAL_OUTLINE이 없으면 긋지 않는다 → 식물·지형·물에는 선이 없다.
//   2) 자기 몸에 가린 경계: 한 메시 안에서 앞 부위가 뒤 부위를 가리는 곳 (울타리 가로대와 기둥, 널빤지 틈).
//      1)과 같은 종류의 윤곽이므로 항상 긋는다.
//   3) 안쪽 모서리 선 (gFrame.outlineCrease, 사용자: "통일되게만 처리해. 표현 해보고 별로면 없애는 방향으로"):
//      같은 물체 안에서 평평한 면과 면이 꺾여 만나는 모서리. 모든 외곽선 재질에 같은 규칙·두께·색으로 긋는다.
//      모서리 양쪽 면이 화면에서 충분히 넓을 때만 긋는다 — 얇은 면(널빤지 옆면, 모자 챙)에서는
//      윤곽선과 붙어 이중선이 되기 때문이다.
//   두께 = 재질 outlineWidth(m) ÷ 그 거리의 픽셀 크기, kMinPx~kMaxPx로 자름.
//   선 가장자리는 경계까지의 거리로 덮임 비율을 계산해 계단을 줄인다.
// 출력: (선 색 × 덮임, 덮임) — 툰 결정 결과(HDR) 위에 미리 곱한 알파로 섞는다.
#include "Common.hlsli"

struct PVOut
{
    float4 pos : SV_Position;
    float2 uv  : TEXCOORD;
};

static const float kMinPx = 1.0;             // 선 두께 하한·상한 (픽셀)
static const float kMaxPx = 3.0;
static const float kMaxWorldWidth = 0.012;   // 재질 outlineWidth의 최댓값(m). 탐색 창 크기를 정하는 데만 쓴다
static const float kCreaseCos = 0.82;        // 안쪽 모서리: 이웃 면과 35° 넘게 꺾임
static const float kFlatCos = 0.978;         // 평평한 면: 바로 옆 픽셀과 12° 안쪽 (둥근 면의 가짜 선을 막는다)

float PixelSize(float dist) { return gFrame.pixelScale * dist; }   // 그 거리에서 한 픽셀의 세계 크기(m)

float LineWidthPx(GpuMaterial m, float dist)
{
    return clamp(m.outlineWidth / max(PixelSize(dist), 1e-6), kMinPx, kMaxPx);
}

float3 LineColor(GpuMaterial m)
{
    return m.outlineColor * lerp(gFrame.shadeColor, 1.0.xxx, gFrame.dayFactor);
}

// ── 손 선 (아케인풍 칠, gFrame.handLine) ────────────────────────
// 아케인의 선은 자 없이 손으로 그어 조금 흔들리고, 굵기가 고르지 않다 (조사 문서 §2.4).
//   굵기를 선을 따라 흔든다: 세계 좌표에 붙은 느린 무늬라 프레임마다 떨리지 않는다. 0.6 ~ 1.15배, 무늬 한 굽이가 20cm쯤
//   (촘촘하게 흔들면 점선처럼 보인다).
//   빛 받는 쪽의 선은 가늘게 한다 (그림에서 빛 쪽 윤곽은 흐려지고 그늘 쪽 윤곽은 남는다).
float LineWobble(float3 P)
{
    return lerp(1.0, 0.60 + 0.55 * ValueNoise3(P * 4.5), gFrame.handLine);
}
float SunLit(int2 q, float3 N)   // 그 픽셀이 햇빛을 받는 정도 (0 그늘 ~ 1)
{
    Texture2D<float4> vis = ResourceDescriptorHeap[gFrame.visIndex];
    return saturate(dot(N, -gFrame.sunDir)) * vis.Load(int3(q, 0)).r * gFrame.directLight;   // 직사광이 없으면 빛 받는 쪽도 없다
}
float LineThin(float lit)
{
    return lerp(1.0, 0.55, gFrame.handLine * smoothstep(0.25, 0.7, lit));
}

float4 PSEdge(PVOut i) : SV_Target
{
    if (gFrame.debugView == 11)
        return 0;                      // 확인용: 외곽선 끔 (이 패스의 비용을 잴 때)
    const int2 px = int2(i.pos.xy);
    const int2 size = int2(gFrame.viewportSize);
    Texture2D<uint> gm = ResourceDescriptorHeap[gFrame.gMaterialIndex];
    Texture2D<float4> gn = ResourceDescriptorHeap[gFrame.gNormalIndex];

    const uint mc = gm.Load(int3(px, 0));
    const bool skyC = mc == 0;
    const float3 Pc = PixelWorld(px);
    const float distC = skyC ? 1e9 : length(Pc - gFrame.cameraPos);
    GpuMaterial matC = (GpuMaterial)0;
    bool flagC = false;
    if (!skyC)
    {
        matC = LoadMaterial((mc & 0xFFFF) - 1);
        flagC = (matC.flags & MATERIAL_OUTLINE) != 0;
    }

    float cover = 0;
    float3 color = 0;
    float lightCover = 0;              // 모서리의 빛 (아케인풍 칠): 어두운 선 아래에 깔린다
    float3 lightColor = 0;

    // ── 1) 물체 사이 선 ─────────────────────────────────────────
    // 탐색 창 = 이 화면에서 선이 가장 굵게 나올 때의 두께 + 1픽셀 (큐브의 카메라 쪽 끝 거리 기준)
    const float3 cubeCenter = float3((gFrame.cubeMin.x + gFrame.cubeMax.x) * 0.5, gFrame.cubeMin.y + gFrame.sectionDepth,
                                     (gFrame.cubeMin.z + gFrame.cubeMax.z) * 0.5);
    const float nearDist = max(1.0, length(gFrame.cameraPos - cubeCenter) - 0.75 * (gFrame.cubeMax.x - gFrame.cubeMin.x));
    const float wMax = clamp(kMaxWorldWidth / PixelSize(nearDist), kMinPx, kMaxPx);
    const int R = int(ceil(wMax)) + 1;
    [loop] for (int dy = -R; dy <= R; ++dy)
    {
        [loop] for (int dx = -R; dx <= R; ++dx)
        {
            const float d = length(float2(dx, dy));
            if (d < 0.5 || d > wMax + 1.0)
                continue;
            const int2 q = px + int2(dx, dy);
            if (any(q < 0) || any(q >= size))
                continue;
            const uint mq = gm.Load(int3(q, 0));
            if (mq == mc || mq == 0)
                continue;                               // 같은 영역, 또는 하늘 (하늘은 선의 주인이 못 된다)
            const GpuMaterial matQ = LoadMaterial((mq & 0xFFFF) - 1);
            if ((matQ.flags & MATERIAL_OUTLINE) == 0)
                continue;
            const float3 Pq = PixelWorld(q);
            const float distQ = length(Pq - gFrame.cameraPos);
            // 주인: 서로 떨어져 있으면 가까운 쪽, 맞닿아 있으면 외곽선 재질 쪽 (둘 다 외곽선 재질이면 번호 큰 쪽).
            // 단, 이 픽셀이 식물이고 조금이라도 앞에 있으면 긋지 않는다 — 물체 앞을 지나는 풀잎이 선을 가린다
            // (이게 없으면 기둥 밑동에서 풀잎마다 선 조각이 찍혀 자글거린다).
            const float gap = distC - distQ;
            const float tol = max(0.02, 3.0 * PixelSize(distQ));
            const bool plantInFront = !skyC && (matC.flags & MATERIAL_THIN) != 0 && gap < 0;
            const bool ownerQ = abs(gap) > tol ? gap > 0 : ((!flagC || mq > mc) && !plantInFront);
            if (!ownerQ)
                continue;
            float wq = LineWidthPx(matQ, distQ);
            if (gFrame.handLine > 0 && matQ.strokeScale > 0)   // 식물(버섯 등)의 선은 흔들지 않는다 — 식물은 형태를 그대로 둔다
                wq *= LineWobble(Pq) * LineThin(SunLit(q, normalize(gn.Load(int3(q, 0)).xyz)));
            const float cv = saturate(wq + 1.0 - d);
            if (cv > cover)
            {
                cover = cv;
                color = LineColor(matQ);
            }
        }
    }

    // ── 2) 자기 몸에 가린 경계, 3) 안쪽 모서리 선 ───────────────
    // 외곽선 재질의 픽셀에서만. 8방향으로 한 칸씩 나아가며 같은 영역 안의 첫 경계를 찾는다.
    if (flagC && cover < 1.0)
    {
        static const int2 kDir[8] = { int2(1, 0), int2(-1, 0), int2(0, 1), int2(0, -1), int2(1, 1), int2(-1, 1), int2(1, -1), int2(-1, -1) };
        const float W = LineWidthPx(matC, distC);
        const int steps = int(ceil(W)) + 1;
        const int strip = int(ceil(2.0 * W)) + 2;   // 안쪽 모서리: 양쪽 면이 이 픽셀 수만큼은 이어져야 긋는다
        const float3 Nc = normalize(gn.Load(int3(px, 0)).xyz);
        const float litC = SunLit(px, Nc);
        const bool styled = matC.strokeScale > 0;   // 아케인풍 칠을 받는 재질 (집·소품·인물). 식물(버섯 등)은 아니다
        const float Wd = (gFrame.handLine > 0 && styled) ? W * LineWobble(Pc) * LineThin(litC) : W;   // 그리는 굵기 (탐색 범위는 W 그대로)
        [loop] for (int k = 0; k < 8; ++k)
        {
            const int2 s = kDir[k];
            const float sl = length(float2(s));
            const float tolFold = max(0.004, 0.75 * PixelSize(distC) * sl);
            // a = 지금 칸, b = 다음 칸. prev = a 바로 뒤 칸의 법선 (평평한 면인지 보려고)
            int2 a = px;
            float3 Na = Nc, Pa = Pc;
            const int2 back = px - s;
            float3 Nprev = Na;
            if (all(back >= 0) && all(back < size) && gm.Load(int3(back, 0)) == mc)
                Nprev = normalize(gn.Load(int3(back, 0)).xyz);
            [loop] for (int j = 1; j <= steps; ++j)
            {
                const int2 b = px + s * j;
                if (any(b < 0) || any(b >= size) || gm.Load(int3(b, 0)) != mc)
                    break;                              // 영역 경계: 1)에서 다룬다
                const float3 Nb = normalize(gn.Load(int3(b, 0)).xyz);
                const float3 Pb = PixelWorld(b);

                bool mine = false, edge = false, lightEdge = false;
                // 자기 몸에 가린 경계: 두 점이 서로의 면에서 떨어져 있다 → 먼 쪽에 선
                if (abs(dot(Pb - Pa, Na)) > tolFold && abs(dot(Pb - Pa, Nb)) > tolFold)
                {
                    edge = true;
                    mine = length(Pa - gFrame.cameraPos) > length(Pb - gFrame.cameraPos);
                }
                // 접힌 모서리: 법선이 꺾이고 양쪽이 각각 평평하다 → 더 비스듬히 보이는 면 쪽에 선
                else if ((gFrame.outlineCrease != 0 || (gFrame.edgeLight > 0 && styled)) && dot(Na, Nb) < kCreaseCos && dot(Na, Nprev) > kFlatCos)
                {
                    // 모서리의 빛 (아케인풍 칠, gFrame.edgeLight): 볼록한 모서리에 빛이 닿으면 어두운 선 대신 밝은 붓 자국을 긋는다.
                    // 손으로 그린 텍스처에서 모서리의 밝은 선이 두께와 형태를 읽히게 한다 (조사 문서 §2.4).
                    //   볼록 = 모서리를 건너며 법선이 나아가는 쪽으로 벌어진다. 오목한 모서리와 그늘 속 모서리는 어두운 선 그대로.
                    //   새 빛을 만들지 않는다: 그 자리가 실제로 햇빛을 받을 때만, 그 면의 빛 색으로 긋는다.
                    //   어두운 선과 달리 얇은 면(울타리 기둥, 널빤지 옆면)의 모서리에도 긋는다 — 밝은 선은 윤곽선과 겹쳐도 이중선이 되지 않는다.
                    const float litB = SunLit(b, Nb);
                    if (gFrame.edgeLight > 0 && styled && dot(Nb - Na, Pb - Pa) > 0 && max(litC, litB) > 0.25)
                    {
                        lightEdge = true;
                        mine = litC >= litB;                // 더 밝은 면 쪽에 긋는다
                    }
                    else if (gFrame.outlineCrease != 0)
                    {
                        // 양쪽 면이 각각 같은 영역·같은 법선으로 strip픽셀 이어지는지 (b 쪽은 앞으로, a 쪽은 뒤로)
                        bool wide = true;
                        [loop] for (int t = 1; t <= strip; ++t)
                        {
                            const int2 f = b + s * t, r = a - s * t;
                            if (any(f < 0) || any(f >= size) || any(r < 0) || any(r >= size) ||
                                gm.Load(int3(f, 0)) != mc || gm.Load(int3(r, 0)) != mc ||
                                dot(normalize(gn.Load(int3(f, 0)).xyz), Nb) < kFlatCos ||
                                dot(normalize(gn.Load(int3(r, 0)).xyz), Na) < kFlatCos)
                            {
                                wide = false;
                                break;
                            }
                        }
                        if (wide)
                        {
                            edge = true;
                            const float fa = abs(dot(Na, normalize(gFrame.cameraPos - Pa)));
                            const float fb = abs(dot(Nb, normalize(gFrame.cameraPos - Pb)));
                            mine = fa < fb;
                        }
                    }
                }
                if (lightEdge)
                {
                    if (mine)
                    {
                        // 붓 자국처럼 군데군데 끊고, 굵기도 흔든다. 어두운 선보다 가늘다.
                        const float present = smoothstep(0.30, 0.48, ValueNoise3(Pc * 5.0 + 17.0));
                        const float wl = 0.75 * W * (0.6 + 0.6 * ValueNoise3(Pc * 11.0 + 5.0));
                        const float cv = saturate(wl + 1.0 - j * sl) * present * gFrame.edgeLight * smoothstep(0.25, 0.6, litC);
                        if (cv > lightCover)
                        {
                            Texture2D<float4> galb = ResourceDescriptorHeap[gFrame.gAlbedoIndex];
                            const float3 light = gFrame.ambientSky * gFrame.shadeColor * 0.8 + gFrame.litColor * gFrame.sunEnergy;
                            lightCover = cv;
                            lightColor = lerp(galb.Load(int3(px, 0)).rgb, 1.0.xxx, 0.15) * light * 1.40;   // 그 면의 빛 색보다 밝고 조금 옅게
                        }
                    }
                    break;
                }
                if (edge)
                {
                    if (mine)
                    {
                        const float cv = saturate(Wd + 1.0 - j * sl);
                        if (cv > cover)
                        {
                            cover = cv;
                            color = LineColor(matC);
                        }
                    }
                    break;
                }
                Nprev = Na;
                a = b;
                Na = Nb;
                Pa = Pb;
            }
        }
    }

    if (gFrame.debugView == 10)
        return float4(cover, lightCover, cover, 1);   // 확인용: 선 마스크 (초록 = 모서리의 빛)
    // 어두운 선이 위, 모서리의 빛이 아래
    const float la = lightCover * (1.0 - cover);
    return float4(color * cover + lightColor * la, cover + la);
}
