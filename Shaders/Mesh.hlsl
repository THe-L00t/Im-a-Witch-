// Mesh.hlsl — 인스턴스 메시 (식물·건물·소품·인물). 정점·인스턴스·재질·뼈를 모두 바인드리스로 읽는다.
#include "Common.hlsli"

struct VSOut
{
    float4 pos : SV_Position;
    float3 wp  : WORLDPOS;
    float3 nrm : NORMAL;
    float3 col : COLOR;
    float3 lp  : LOCALPOS;    // 물체 좌표 (질감 노이즈 — 목업과 같이 물체에 붙어 움직임)
    float  ao  : AO;          // 정점 AO (정점색 알파: 풀 포기 속 가림 등, 1 = 트임)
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

VSOut Transform(uint vid, uint iid, float inflate)
{
    GpuVertex v = LoadVertex(vid);
    float3 pos = v.position, nrm = v.normal;
    if (gDraw.flags & DRAW_SKINNED)
        Skin(vid, pos, nrm);

    float4 r0, r1, r2;
    LoadRows(gDraw.instanceByteOffset + iid * INSTANCE_STRIDE, r0, r1, r2);
    float3 n = normalize(Apply(r0, r1, r2, float4(nrm, 0)));

    VSOut o;
    o.wp = Apply(r0, r1, r2, float4(pos, 1)) + n * inflate;
    o.nrm = n;
    o.col = UnpackColor(v.color);
    o.ao = float(v.color >> 24) / 255.0;
    o.lp = v.position;
    o.pos = mul(float4(o.wp, 1), gFrame.viewProj);
    return o;
}

VSOut VSMesh(uint vid : SV_VertexID, uint iid : SV_InstanceID)
{
    return Transform(vid, iid, 0);
}

// 7: 질감 — 노이즈를 3단 색면으로 끊는다 (lib4.py b_noise: 0 / 0.46 / 0.58 CONSTANT), 물은 부드럽게 (b_noise_s)
float3 BaseColor(GpuMaterial m, float3 lp, float3 vcol)
{
    float3 c = m.baseColor;
    if (m.texMode != TEX_FLAT)
    {
        float3 q = lp * m.noiseStretch * m.noiseScale;
        float n;
        if (m.texMode == TEX_NOISE3)
        {
            n = Fbm3(q * 0.6, 2);
            n = n < 0.46 ? 0.0 : n < 0.58 ? 0.5 : 1.0;
        }
        else
            n = Ramp(0.40, 0.65, Fbm3(q, 2));
        c = lerp(m.baseColor, m.baseColor2, n);
    }
    return c * vcol;
}

float3 CutHighlight(GpuMaterial m, float3 c, float3 N, float3 wp, float lit)
{
    if (m.specThreshold <= 0)
        return c;
    float3 V = normalize(gFrame.cameraPos - wp);
    float3 R = reflect(-V, N);
    float s = Ramp(m.specThreshold, m.specThreshold + 0.004, dot(R, -gFrame.sunDir)) * lit;
    return lerp(c, float3(1.6, 1.55, 1.4) * gFrame.litColor / float3(1.07, 1.0, 0.90), s);
}

// 얇은 것(잎·풀·꽃잎)과 일반 메시: 양면. 큐브 밖은 버린다.
MainOut PSMesh(VSOut i, bool front : SV_IsFrontFace)
{
    ClipToCube(i.wp);
    GpuMaterial m = LoadMaterial(gDraw.materialId);
    float3 base = BaseColor(m, i.lp, i.col);
    if (m.flags & MATERIAL_EMISSIVE)
    {
        MainOut e;
        e.color = float4(base * m.emissive, 1);
        e.deep = float4(base * m.emissive, 0);
        return e;
    }
    float3 N = normalize(i.nrm);
    if (!front)
    {
        N = -N;
        base = lerp(base, m.backColor, m.backMix);   // 잎 뒷면은 옅은 색
    }
    // 3: 법선 — 풀·꽃·낙엽은 조명용 법선을 위로 섞어 큰 색 덩어리로
    N = normalize(N * (1.0 - m.normalUpBlend) + kUp * m.normalUpBlend);
    // 풀 포기 속(정점 AO 낮은 곳)은 위 잎의 그림자 안 — 그림자 맵 텍셀(약 1cm)보다 가는 풀잎끼리의 그림자 대신
    float sh = SampleShadow(i.wp, N) * Ramp(0.5, 0.65, i.ao);
    ToonOut t = ToonShadeEx(base, m.shadowTint, N, i.wp, m.rimStrength, sh);
    t.color = CutHighlight(m, t.color, N, i.wp, t.lit);
    t.color = lerp(t.color, t.deep, Ramp(0.52, 0.42, i.ao) * m.aoStrength);   // 4: AO 띠 (정점 AO)
    return MakeOut(t, m.aoStrength);
}

// 닫힌 고체(줄기·가지·집·바위·인물): 앞면이 큐브에 잘려 나간 자리로는 안쪽 뒷면이 보인다.
// 그 뒷면을 단면색으로 칠해 잘린 면을 채운다 (모델링 규칙 6: 큐브와의 교집합으로 단면 채움).
MainOut PSMeshSolid(VSOut i, bool front : SV_IsFrontFace)
{
    ClipToCube(i.wp);
    GpuMaterial m = LoadMaterial(gDraw.materialId);
    if (front)
    {
        float3 N = normalize(i.nrm);
        ToonOut t = ToonShadeEx(BaseColor(m, i.lp, i.col), m.shadowTint, N, i.wp, m.rimStrength);
        t.color = CutHighlight(m, t.color, N, i.wp, t.lit);
        return MakeOut(t, m.aoStrength);
    }
    float3 N = CubeEntryNormal(i.wp);
    return MakeOut(ToonShadeEx(m.sectionColor, m.shadowTint, N, i.wp, 0), 0);
}

// ── 그림자 ──
VSOut VSShadow(uint vid : SV_VertexID, uint iid : SV_InstanceID)
{
    VSOut o = Transform(vid, iid, 0);
    o.pos = mul(float4(o.wp, 1), gFrame.lightViewProj);
    return o;
}

void PSShadow(VSOut i)
{
    ClipToCube(i.wp);   // 큐브 안에 있는 것만 그림자를 드리운다
}

// ── 외곽선 (6: 집·소품·인물만, 역방향 껍질, 선색 = 기본색을 어둡게) ──
VSOut VSOutline(uint vid : SV_VertexID, uint iid : SV_InstanceID)
{
    GpuMaterial m = LoadMaterial(gDraw.materialId);
    return Transform(vid, iid, m.outlineWidth);
}

MainOut PSOutline(VSOut i)
{
    ClipToCube(i.wp);
    GpuMaterial m = LoadMaterial(gDraw.materialId);
    float3 c = m.outlineColor * lerp(gFrame.shadeColor, 1.0.xxx, gFrame.dayFactor);
    MainOut o;
    o.color = float4(c, 1);
    o.deep = float4(c, 0);
    return o;
}
