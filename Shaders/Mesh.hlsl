// Mesh.hlsl — 인스턴스 메시 (식물·건물·소품·인물). 정점·인스턴스·재질·뼈를 모두 바인드리스로 읽는다.
#include "Common.hlsli"

struct VSOut
{
    float4 pos : SV_Position;
    float3 wp  : WORLDPOS;
    float3 nrm : NORMAL;
    float3 col : COLOR;
    float2 uv  : TEXCOORD0;   // 텍스처 좌표 (아틀라스의 제 타일). 텍스처 없는 잎 재질은 u = 0 / 0.5(주맥) / 1, v = 잎밑 0 → 잎끝 1로 잎맥을 그린다
    float3 lp  : LOCALPOS;    // 물체 좌표 (질감 노이즈 — 목업과 같이 물체에 붙어 움직임)
    float3 ln  : LOCALNRM;    // 물체 좌표의 법선 (붓 자국의 방향을 정한다. 뼈대 캐릭터는 기본 자세의 법선)
    float3 flow : FLOW;       // 물체 좌표의 붓·결 방향 (없으면 0. 뼈대 캐릭터는 기본 자세의 방향)
    nointerpolation uint oid : OBJECTID;   // 물체 번호 (외곽선용, 14비트)
    nointerpolation float3 ioff : INSTOFF; // 개체마다 다른 무늬 어긋남 (같은 메시의 돌들이 같은 무늬가 되지 않게)
};

GpuVertex LoadVertex(uint vid)
{
    StructuredBuffer<GpuVertex> vb = ResourceDescriptorHeap[gFrame.vertexBufferIndex];
    return vb[gDraw.vertexOffset + vid];
}

void LoadRows(uint byteOffset, out float4 r0, out float4 r1, out float4 r2)
{
    ByteAddressBuffer b = ResourceDescriptorHeap[gFrame.instanceBufferIndex];
    r0 = asfloat(b.Load4(byteOffset));
    r1 = asfloat(b.Load4(byteOffset + 16));
    r2 = asfloat(b.Load4(byteOffset + 32));
}

float3 Apply(float4 r0, float4 r1, float4 r2, float4 p) { return float3(dot(r0, p), dot(r1, p), dot(r2, p)); }

// 뼈대 변형: 뼈 4개 가중 합 (정점 풀과 같은 번호의 스킨 버퍼)
void Skin(uint vid, inout float3 pos, inout float3 nrm)
{
    StructuredBuffer<uint2> sb = ResourceDescriptorHeap[gFrame.skinBufferIndex];
    uint2 s = sb[gDraw.vertexOffset + vid];
    float3 p = 0, n = 0;
    [unroll] for (uint k = 0; k < 4; ++k)
    {
        float w = float((s.y >> (k * 8)) & 255) / 255.0;
        if (w <= 0) continue;
        uint j = (s.x >> (k * 8)) & 255;
        float4 r0, r1, r2;
        LoadRows(gDraw.bonesByteOffset + j * BONE_STRIDE, r0, r1, r2);
        p += Apply(r0, r1, r2, float4(pos, 1)) * w;
        n += Apply(r0, r1, r2, float4(nrm, 0)) * w;
    }
    pos = p;
    nrm = n;
}

VSOut Transform(uint vid, uint iid)
{
    GpuVertex v = LoadVertex(vid);
    float3 pos = v.position, nrm = v.normal;
    if (gDraw.flags & DRAW_SKINNED)
        Skin(vid, pos, nrm);

    float4 r0, r1, r2;
    LoadRows(gDraw.instanceByteOffset + iid * INSTANCE_STRIDE, r0, r1, r2);
    float3 n;
    if (gDraw.flags & DRAW_SWAY)   // 전단이 든 행렬: 법선 = 여인수 행렬 × 법선 (역전치와 방향이 같다)
        n = normalize(float3(dot(cross(r1.xyz, r2.xyz), nrm), dot(cross(r2.xyz, r0.xyz), nrm), dot(cross(r0.xyz, r1.xyz), nrm)));
    else
        n = normalize(Apply(r0, r1, r2, float4(nrm, 0)));

    VSOut o;
    o.wp = Apply(r0, r1, r2, float4(pos, 1));
    o.nrm = n;
    o.col = UnpackColor(v.color);
    o.uv = v.uv;
    o.lp = v.position;
    o.ln = v.normal;
    o.flow = UnpackFlow(v.flow);
    // 물체 번호: 프레임 업로드 영역 안의 인스턴스 순번을 섞어 14비트로 (0은 지형·물). 뼈대 캐릭터의 부위들은 같은 번호를 쓴다.
    o.oid = max(((gDraw.instanceByteOffset / INSTANCE_STRIDE + iid) * 2654435761u) >> 18, 1u);
    // 무늬 어긋남: 개체 위치로 만든 값. 뼈대 캐릭터는 0 — 걸어 다녀도 무늬가 몸에서 흐르지 않게.
    // 바람에 도는 가지 묶음(DRAW_REST_ORIGIN)은 서 있는 자세의 원점을 따로 받아 쓴다. 이번 프레임 행렬의 원점은 붙는 점을 축으로
    // 돌면서 매 프레임 조금씩 바뀌는데, 그 값으로 난수를 뽑으면 껍질 얼룩과 잎 무늬가 프레임마다 통째로 바뀐다 (2026-12-14에 고침).
    float3 origin = float3(r0.w, r1.w, r2.w);
    if (gDraw.flags & DRAW_REST_ORIGIN)
    {
        ByteAddressBuffer ob = ResourceDescriptorHeap[gFrame.instanceBufferIndex];
        origin = asfloat(ob.Load3(gDraw.originByteOffset + iid * ORIGIN_STRIDE));
    }
    o.ioff = (gDraw.flags & DRAW_SKINNED) ? 0.0.xxx
           : frac(sin(float3(dot(origin, float3(12.9898, 78.233, 37.719)), dot(origin, float3(39.346, 11.135, 83.155)),
                             dot(origin, float3(73.156, 52.235, 9.151)))) * 43758.5453) * 37.0;
    o.pos = mul(float4(o.wp, 1), gFrame.viewProj);
    return o;
}

VSOut VSMesh(uint vid : SV_VertexID, uint iid : SV_InstanceID)
{
    return Transform(vid, iid);
}

// 질감: 불규칙 색면 (나무·돌·벽·지붕). 물체 좌표에 붙고, 개체마다 어긋나 있다.
//   - 좌표를 다른 노이즈로 한 번 뒤튼다 → 윤곽이 불규칙해진다.
//   - 두 색이 부드러운 3단 얼룩으로 섞인다 (예전에는 0.46 / 0.58에서 딱 끊었다).
//   - 셋째 색이 드문드문 큰 얼룩으로 얹힌다 (돌의 이끼빛, 나무의 바랜 빛).
//   경계 폭은 재질 값이되 화면에서 1픽셀보다 좁아지지 않게 한다.
//   - 결(grain): 정점에 결 방향이 있으면 얼룩을 그 방향으로 길쭉하게 한다 (세운 기둥도 눕힌 널도 제 길이 방향으로 결이 난다).
//     결 방향이 없는 조각은 재질의 noiseStretch(물체 축 기준)를 쓴다.
float3 BaseColor(GpuMaterial m, float3 lp, float3 flow, float3 ioff, float3 vcol)
{
    float3 c = m.baseColor;
    if (m.texMode != TEX_FLAT)
    {
        float3 q = lp * m.noiseStretch;
        if (m.grain > 1.0 && dot(flow, flow) > 0.25)
        {
            const float3 f = normalize(flow);
            q = lp - f * (dot(lp, f) * (1.0 - 1.0 / m.grain));
        }
        q = (q + ioff) * m.noiseScale;
        if (m.texMode == TEX_NOISE3)
        {
            q += m.warp * (float3(GradNoise3(q * 0.7 + 3.1), GradNoise3(q * 0.7 + 19.7), GradNoise3(q * 0.7 + 41.3)) - 0.5) * 2.0;
            float n = GradFbm3(q * 0.6);
            float soft = max(m.patchSoftness, 0.7 * fwidth(n));
            float w = 0.5 * smoothstep(0.46 - soft, 0.46 + soft, n) + 0.5 * smoothstep(0.54 - soft, 0.54 + soft, n);
            c = lerp(m.baseColor, m.baseColor2, w);
            if (m.accent > 0)
            {
                float n3 = GradFbm3(q * 0.27 + 57.0);
                float soft3 = max(m.patchSoftness, 0.7 * fwidth(n3));
                c = lerp(c, m.baseColor3, smoothstep(0.57 - soft3, 0.57 + soft3, n3) * m.accent);
            }
        }
        else
            c = lerp(m.baseColor, m.baseColor2, Ramp(0.40, 0.65, Fbm3(q, 2)));
    }
    return c * vcol;
}

// 기본색 텍스처 (재질 albedoTexture). 색 = 재질 기본색 × 정점색 × 텍스처.
//   식물의 잎맥·가장자리 색·무늬, 인물·소품에 그려 넣은 세부가 여기서 온다 (기획안 10장, 모델링 규칙 3.1: UV는 아틀라스의 제 타일을 가리킨다).
//   텍스처에는 고유색만 담는다. 붓 면이 있어도 텍스처는 픽셀마다 그대로 읽는다 — 칸마다 한 색으로 묶는 것은 재질 얼룩뿐이다.
//   dx·dy = UV의 화면 미분. 흐름 제어 밖(픽셀 셰이더 머리)에서 구해 넘긴다.
float3 AlbedoTexture(GpuMaterial m, float2 uv, float2 dx, float2 dy)
{
    if (m.albedoTexture == 0)
        return 1.0.xxx;
    Texture2D<float4> t = ResourceDescriptorHeap[m.albedoTexture - 1];
    return t.SampleGrad(gAnisoWrap, uv, dx, dy).rgb;
}

// 식물(얇은 재질)의 잎맥과 개체별 색 변이. 잎맥은 텍스처가 없는 재질을 위한 것이다 (텍스처가 있으면 재질 veinStrength = 0).
//   변이: 개체마다 밝기 ±3%, 채도 ±4%. 종 사이의 색 차이보다 작게 둔다 (풀 3종은 색상각이 1~2°밖에 다르지 않아 색상은 건드리지 않는다).
//   잎맥: 띠 메시의 UV로 그린다. 주맥(가운데 선) + 주맥에서 비스듬히 뻗는 측맥. 잎맥은 밝고 채도 낮게, 가장자리는 살짝 진하게.
//         잎이 화면에서 좁아지면(약 12픽셀 아래) 서서히 지운다 — 좁은 잎에 선을 그리면 자글거린다.
//         기본 시점에서는 1픽셀이 약 1cm라 잎맥이 보이지 않고, 당겨 볼 때만 나타난다.
float3 PlantDetail(GpuMaterial m, float3 base, float2 uv, float3 ioff)
{
    if (m.variation > 0)
    {
        float2 h = frac(ioff.xy / 37.0 + ioff.z * 0.173) - 0.5;
        base *= 1.0 + h.x * 0.06 * m.variation;
        float l = dot(base, kLuma);
        base = max(lerp(l.xxx, base, 1.0 + h.y * 0.08 * m.variation), 0);
    }
    if (m.veinStrength > 0)
    {
        float u = abs(uv.x * 2.0 - 1.0);        // 0 = 주맥, 1 = 가장자리
        float au = fwidth(uv.x) * 2.0;           // 화면 한 픽셀이 잎 반폭에서 차지하는 비율
        float show = saturate((0.25 - au) / 0.12) * m.veinStrength;
        if (show > 0)
        {
            float vein = 1.0 - smoothstep(0.04, 0.04 + max(au, 0.03), u);
            if (m.veinCount > 0)
            {
                float s = uv.y * m.veinCount - u * 1.1;   // 측맥은 바깥으로 갈수록 잎끝 쪽으로 기운다
                float sec = (1.0 - smoothstep(0.07, 0.07 + fwidth(s), abs(frac(s) - 0.5))) * (1.0 - u);
                vein = max(vein, sec * 0.6);
            }
            float l = dot(base, kLuma);
            base = lerp(base, lerp(l.xxx, base, 0.8) * 1.22 + 0.01, vein * show);
            base *= 1.0 - 0.06 * smoothstep(0.75, 1.0, u) * show;
        }
    }
    return base;
}

// 뼈대 캐릭터의 붓결: 물체 좌표(기본 자세)로 계산해 G버퍼 알파에 0 ~ 0.9로 담는다. 그 밖은 1 (툰 결정 패스가 계산).
float LocalBrush(GpuMaterial m, float3 lp)
{
    if (!(gDraw.flags & DRAW_SKINNED) || m.brushAmount <= 0)
        return 1.0;
    return (BrushField(lp * m.brushScale) * 0.5 + 0.5) * 0.9;
}

// 붓 면 (아케인풍 칠): 물체 좌표에 깔린 붓 자국 칸. 형태를 따라 길쭉하다 (Common.hlsli StrokeAxis).
// 재질에 붓 면이 없거나(식물·물) 꺼져 있으면 stroke = 0이고 alpha는 이전과 같은 붓결 값이다.
// center = 그 칸 중심의 물체 좌표. 기본색을 칸 중심에서 한 번만 읽으면 칸 전체가 한 가지 색이 된다 (한 번의 붓질 = 한 색).
// 붓 자국 그림이 켜져 있으면 칸마다 실제 붓 자국을 찍는다 (Common.hlsli StrokePaint). 그때 alpha = 그 자리 물감의 두께.
// dlx·dly = 물체 좌표의 화면 미분 (그림의 밉을 고른다. 픽셀 셰이더 머리에서 구해 넘긴다).
static const float kStrokeLong = 2.4;   // 붓 자국의 길이 ÷ 폭
void MeshStroke(GpuMaterial m, float3 lp, float3 ln, float3 flow, float3 ioff, float3 dlx, float3 dly, out float stroke, out float alpha, out float3 center)
{
    stroke = 0;
    alpha = LocalBrush(m, lp);
    center = lp;
    if (m.strokeScale > 0 && gFrame.strokeStrength > 0)
    {
        float3 u;
        float s;
        const float3 n = normalize(ln);
        StrokeAxis(n, flow, kStrokeLong, u, s);
        const float3 q = (StrokeSquash(lp, u, s) + ioff) * m.strokeScale;
        float h, e;
        float3 c;
        if (gFrame.strokeTexture > 0)
        {
            // 붓이 지나가는 방향 = 칸을 늘인 축. 늘이지 않은 칸(위·아래를 보는 면에 방향이 없을 때)에는 방향이 없으므로
            // 물체의 x축을 면에 눕힌 것을 기준으로 삼고, 칸마다 아무 쪽으로나 돌려 찍는다 (톡톡 찍은 붓질).
            const float lay = saturate((1.0 - s) / (1.0 - 1.0 / kStrokeLong));   // 1 = 다 늘인 칸, 0 = 늘이지 않은 칸
            float3 t1 = u;
            if (lay < 0.05)
            {
                t1 = float3(1, 0, 0) - n * n.x;
                if (dot(t1, t1) < 0.05)
                    t1 = float3(0, 0, 1) - n * n.z;
                t1 = normalize(t1);
            }
            const float3 t2 = normalize(cross(n, t1));
            // 그림 한 장이 물체 위에서 길이:폭 = kStampAspect가 되게 칸 좌표의 크기를 정한다 (칸 좌표는 늘인 축으로 s배 줄어 있다).
            // 늘이지 않은 칸에서는 폭을 줄인다 — 그대로면 길이가 칸 넷을 넘어 가까운 칸 셋 밖으로 나간다.
            const float wide = kStampWide * lerp(0.55, 1.0, lay);
            StrokePaint(q, t1, t2, float2(kStampAspect * wide * s, wide), lerp(6.2832, kStampTurn, lay),
                        StrokeSquash(dlx, u, s) * m.strokeScale, StrokeSquash(dly, u, s) * m.strokeScale, h, e, c);
        }
        else
            StrokeCell(q, h, e, c);
        stroke = max(h, 1.0 / 255.0);
        alpha = e * 0.9;
        center = StrokeUnsquash(c / m.strokeScale - ioff, u, s);
    }
}

// 본 패스 = G버퍼. 명암·그림자·AO는 뒤의 가시성·툰 결정 패스(Lighting.hlsl)에서 한다.

// 얇은 것(잎·풀·꽃잎)과 일반 메시: 양면. 큐브 밖은 버린다.
GBufferOut PSMesh(VSOut i, bool front : SV_IsFrontFace)
{
    ClipToCube(i.wp);
    GpuMaterial m = LoadMaterial(gDraw.materialId);
    const float3 tex = AlbedoTexture(m, i.uv, ddx(i.uv), ddy(i.uv));
    const float3 dlx = ddx(i.lp), dly = ddy(i.lp);
    float3 base = BaseColor(m, i.lp, i.flow, i.ioff, i.col) * tex;
    if (m.flags & MATERIAL_THIN)
        base = PlantDetail(m, base, i.uv, i.ioff);
    float3 N = normalize(i.nrm);
    if (m.flags & MATERIAL_EMISSIVE)
        return MakeGBuffer(base * m.emissive, N, gDraw.materialId, PIXEL_UNLIT, i.oid);
    if (!front)
    {
        N = -N;
        base = lerp(base, m.backColor, m.backMix);   // 잎 뒷면은 옅은 색
    }
    // 3: 법선 — 풀·꽃·낙엽은 조명용 법선을 위로 섞어 큰 색 덩어리로
    N = normalize(N * (1.0 - m.normalUpBlend) + kUp * m.normalUpBlend);
    float stroke, alpha;
    float3 center;
    MeshStroke(m, i.lp, front ? i.ln : -i.ln, i.flow, i.ioff, dlx, dly, stroke, alpha, center);
    if (stroke > 0)
        base = BaseColor(m, center, i.flow, i.ioff, i.col) * tex;
    return MakeGBuffer(base, N, gDraw.materialId, PIXEL_LIT, i.oid, alpha, stroke);
}

// 닫힌 고체(줄기·가지·집·바위·인물): 앞면이 큐브에 잘려 나간 자리로는 안쪽 뒷면이 보인다.
// 그 뒷면을 단면색으로 칠해 잘린 면을 채운다 (모델링 규칙 6: 큐브와의 교집합으로 단면 채움).
GBufferOut PSMeshSolid(VSOut i, bool front : SV_IsFrontFace)
{
    ClipToCube(i.wp);
    GpuMaterial m = LoadMaterial(gDraw.materialId);
    const float3 tex = AlbedoTexture(m, i.uv, ddx(i.uv), ddy(i.uv));
    const float3 dlx = ddx(i.lp), dly = ddy(i.lp);
    if (front)
    {
        float3 base = BaseColor(m, i.lp, i.flow, i.ioff, i.col) * tex;
        if (m.flags & MATERIAL_EMISSIVE)
            return MakeGBuffer(base * m.emissive, i.nrm, gDraw.materialId, PIXEL_UNLIT, i.oid);
        float stroke, alpha;
        float3 center;
        MeshStroke(m, i.lp, i.ln, i.flow, i.ioff, dlx, dly, stroke, alpha, center);
        if (stroke > 0)
            base = BaseColor(m, center, i.flow, i.ioff, i.col) * tex;
        return MakeGBuffer(base, i.nrm, gDraw.materialId, PIXEL_LIT, i.oid, alpha, stroke);
    }
    return MakeGBuffer(m.sectionColor, CubeEntryNormal(i.wp), gDraw.materialId, PIXEL_SECTION, i.oid);
}

// ── 그림자 ──
VSOut VSShadow(uint vid : SV_VertexID, uint iid : SV_InstanceID)
{
    VSOut o = Transform(vid, iid);
    o.pos = mul(float4(o.wp, 1), gFrame.lightViewProj);
    return o;
}

void PSShadow(VSOut i)
{
    // 큐브 밖 부분·이웃 물체도 그림자를 드리운다 (그리지는 않음) — 숲에서 해 쪽 나무가 바닥을 가리는 것
}

// 외곽선은 여기서 그리지 않는다. 툰 결정 뒤의 화면 패스가 G버퍼에서 가장자리를 찾아 긋는다 (Outline.hlsl).
