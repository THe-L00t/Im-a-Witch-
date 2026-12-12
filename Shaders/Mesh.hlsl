// Mesh.hlsl — 인스턴스 메시 (식물·건물·소품·인물). 정점·인스턴스·재질·뼈를 모두 바인드리스로 읽는다.
#include "Common.hlsli"

struct VSOut
{
    float4 pos : SV_Position;
    float3 wp  : WORLDPOS;
    float3 nrm : NORMAL;
    float3 col : COLOR;
    float3 lp  : LOCALPOS;    // 물체 좌표 (질감 노이즈 — 목업과 같이 물체에 붙어 움직임)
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

// 본 패스 = G버퍼. 명암·그림자·AO는 뒤의 가시성·툰 결정 패스(Lighting.hlsl)에서 한다.

// 얇은 것(잎·풀·꽃잎)과 일반 메시: 양면. 큐브 밖은 버린다.
GBufferOut PSMesh(VSOut i, bool front : SV_IsFrontFace)
{
    ClipToCube(i.wp);
    GpuMaterial m = LoadMaterial(gDraw.materialId);
    float3 base = BaseColor(m, i.lp, i.col);
    float3 N = normalize(i.nrm);
    if (m.flags & MATERIAL_EMISSIVE)
        return MakeGBuffer(base * m.emissive, N, gDraw.materialId, PIXEL_UNLIT);
    if (!front)
    {
        N = -N;
        base = lerp(base, m.backColor, m.backMix);   // 잎 뒷면은 옅은 색
    }
    // 3: 법선 — 풀·꽃·낙엽은 조명용 법선을 위로 섞어 큰 색 덩어리로
    N = normalize(N * (1.0 - m.normalUpBlend) + kUp * m.normalUpBlend);
    return MakeGBuffer(base, N, gDraw.materialId, PIXEL_LIT);
}

// 닫힌 고체(줄기·가지·집·바위·인물): 앞면이 큐브에 잘려 나간 자리로는 안쪽 뒷면이 보인다.
// 그 뒷면을 단면색으로 칠해 잘린 면을 채운다 (모델링 규칙 6: 큐브와의 교집합으로 단면 채움).
GBufferOut PSMeshSolid(VSOut i, bool front : SV_IsFrontFace)
{
    ClipToCube(i.wp);
    GpuMaterial m = LoadMaterial(gDraw.materialId);
    if (front)
    {
        float3 base = BaseColor(m, i.lp, i.col);
        if (m.flags & MATERIAL_EMISSIVE)
            return MakeGBuffer(base * m.emissive, i.nrm, gDraw.materialId, PIXEL_UNLIT);
        return MakeGBuffer(base, i.nrm, gDraw.materialId, PIXEL_LIT);
    }
    return MakeGBuffer(m.sectionColor, CubeEntryNormal(i.wp), gDraw.materialId, PIXEL_SECTION);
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
    // 큐브 밖 부분·이웃 물체도 그림자를 드리운다 (그리지는 않음) — 숲에서 해 쪽 나무가 바닥을 가리는 것
}

// ── 외곽선 (6: 집·소품·인물만, 역방향 껍질, 선색 = 기본색을 어둡게) ──
VSOut VSOutline(uint vid : SV_VertexID, uint iid : SV_InstanceID)
{
    GpuMaterial m = LoadMaterial(gDraw.materialId);
    return Transform(vid, iid, m.outlineWidth);
}

GBufferOut PSOutline(VSOut i)
{
    ClipToCube(i.wp);
    GpuMaterial m = LoadMaterial(gDraw.materialId);
    float3 c = m.outlineColor * lerp(gFrame.shadeColor, 1.0.xxx, gFrame.dayFactor);
    return MakeGBuffer(c, i.nrm, gDraw.materialId, PIXEL_UNLIT);
}
