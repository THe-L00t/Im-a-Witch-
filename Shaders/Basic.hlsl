// Basic.hlsl — 뼈대 확인용 기본 셰이더 (반 램버트 + 환경광). 툰 셰이더(s1)는 다음 단계에서 이식한다.
// 행렬은 CPU에서 전치해 올린다 → mul(벡터, 행렬).

cbuffer FrameConstants : register(b0)
{
    float4x4 gViewProj;
    float3   gLightDir;    // 빛이 나아가는 방향 (정규화)
    float    gTime;
    float3   gLightColor;
    float    _pad0;
    float3   gAmbient;
    float    _pad1;
};

cbuffer ObjectConstants : register(b1)
{
    float4x4 gWorld;
    float4   gTint;
};

struct VSIn
{
    float3 pos : POSITION;
    float3 nrm : NORMAL;
    float3 col : COLOR;
};

struct VSOut
{
    float4 pos : SV_Position;
    float3 nrm : NORMAL;
    float3 col : COLOR;
};

VSOut VSMain(VSIn i)
{
    VSOut o;
    float4 wp = mul(float4(i.pos, 1.0f), gWorld);
    o.pos = mul(wp, gViewProj);
    o.nrm = mul(i.nrm, (float3x3)gWorld);
    o.col = i.col * gTint.rgb;
    return o;
}

float4 PSMain(VSOut i) : SV_Target
{
    float3 n = normalize(i.nrm);
    float ndl = dot(n, -gLightDir) * 0.5f + 0.5f; // 반 램버트
    float3 c = i.col * (gAmbient + gLightColor * ndl * ndl);
    return float4(c, 1.0f);                        // sRGB 렌더 타깃이 감마를 처리
}
