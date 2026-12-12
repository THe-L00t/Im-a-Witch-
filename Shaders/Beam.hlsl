// Beam.hlsl — 숲의 빛 기둥 (애니풍 갓레이).
// 수관 틈 모양(볼록 다각형)을 해 방향으로 늘인 기둥 메시. 경계 = 메시 모서리 → 노이즈 없는 직선.
// 색은 납작하게 더한다 (속 기둥 + 겉 기둥 = 2단). 위쪽 끝만 세기가 줄어들고 옆 경계는 또렷하다.
#include "Common.hlsli"

struct BVOut
{
    float4 pos   : SV_Position;
    float3 wp    : WORLDPOS;
    float  alpha : ALPHA;
};

BVOut VSBeam(uint vid : SV_VertexID)
{
    ByteAddressBuffer b = ResourceDescriptorHeap[gFrame.instanceBufferIndex];
    float4 v = asfloat(b.Load4(gDraw.instanceByteOffset + vid * BEAM_VERTEX_STRIDE));
    BVOut o;
    o.wp = v.xyz;
    o.alpha = v.w;
    o.pos = mul(float4(o.wp, 1), gFrame.viewProj);
    return o;
}

float4 PSBeam(BVOut i) : SV_Target
{
    ClipToCube(i.wp);
    float3 c = float3(1.0, 0.9, 0.7) * gFrame.litColor * (0.07 * i.alpha * gFrame.beamStrength);
    return float4(c, 0);   // 알파 0: 하늘 표시(알파)는 건드리지 않음
}
