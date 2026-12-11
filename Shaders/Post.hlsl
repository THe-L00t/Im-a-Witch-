// Post.hlsl — 본 패스 뒤 처리.
//   AO       : 화면공간 AO (목업의 AO 노드 대신). 연속 감쇠로 쓰지 않고 합성에서 임계 띠로만 쓴다 (셰이딩 규칙 4).
//   Composite: 하늘 그라데이션 + AO 띠(0.42~0.52 → 깊은 그늘색) → 표시 공간(sRGB 값)으로 잘라 저장
//   Bright   : 블룸 밝은 부분 (1/4 해상도)
//   Blur     : 가우스 (가로·세로)
//   Final    : post_s1.py grade() 그대로 — 블룸 0.3, 분할톤, 리프트, 비네트
// post_s1.py는 PNG(표시 공간 0~1)에 보정을 걸었으므로 여기서도 표시 공간 값으로 계산한다.
#include "Common.hlsli"

struct PVOut
{
    float4 pos : SV_Position;
    float2 uv  : TEXCOORD;
};

PVOut VSFullscreen(uint vid : SV_VertexID)
{
    PVOut o;
    o.uv = float2((vid << 1) & 2, vid & 2);
    o.pos = float4(o.uv * float2(2, -2) + float2(-1, 1), 0, 1);
    return o;
}

Texture2D<float4> Tex(uint index) { return ResourceDescriptorHeap[index]; }

float3 WorldFromDepth(float2 uv, float depth)
{
    float4 ndc = float4(uv.x * 2 - 1, 1 - uv.y * 2, depth, 1);
    float4 w = mul(ndc, gFrame.invViewProj);
    return w.xyz / w.w;
}

float LoadDepth(int2 px)
{
    Texture2D<float> d = ResourceDescriptorHeap[gFrame.depthIndex];
    return d.Load(int3(clamp(px, int2(0, 0), int2(gFrame.viewportSize) - 1), 0));
}

// ── AO ──────────────────────────────────────────────────────────
float PSAO(PVOut i) : SV_Target
{
    int2 px = int2(i.pos.xy);
    float d = LoadDepth(px);
    if (d >= 1.0)
        return 1;
    float2 inv = 1.0 / gFrame.viewportSize;
    float3 P = WorldFromDepth((px + 0.5) * inv, d);

    // 법선: 가까운 쪽 이웃으로 미분 (경계에서 튀지 않게)
    float3 Pr = WorldFromDepth((px + int2(1, 0) + 0.5) * inv, LoadDepth(px + int2(1, 0)));
    float3 Pl = WorldFromDepth((px - int2(1, 0) + 0.5) * inv, LoadDepth(px - int2(1, 0)));
    float3 Pu = WorldFromDepth((px + int2(0, 1) + 0.5) * inv, LoadDepth(px + int2(0, 1)));
    float3 Pd = WorldFromDepth((px - int2(0, 1) + 0.5) * inv, LoadDepth(px - int2(0, 1)));
    float3 dx = length(Pr - P) < length(P - Pl) ? Pr - P : P - Pl;
    float3 dy = length(Pu - P) < length(P - Pd) ? Pu - P : P - Pd;
    float3 N = normalize(cross(dy, dx));
    if (dot(N, gFrame.cameraPos - P) < 0) N = -N;

    float3 T = normalize(abs(N.y) < 0.9 ? cross(N, kUp) : cross(N, float3(1, 0, 0)));
    float3 B = cross(N, T);
    float rot = frac(52.9829189 * frac(dot(float2(px), float2(0.06711056, 0.00583715)))) * 6.2831853;

    const int kSamples = 12;
    float R = gFrame.aoRadius;
    float occ = 0;
    [loop] for (int k = 0; k < kSamples; ++k)
    {
        float fk = (k + 0.5) / kSamples;
        float a = rot + k * 2.39996;                        // 황금각
        float r = sqrt(fk);
        float3 h = T * (cos(a) * r) + B * (sin(a) * r) + N * sqrt(1 - fk);   // 코사인 가중 반구
        float3 S = P + h * (R * lerp(0.25, 1.0, frac(fk * 7.31 + rot)));
        float4 c = mul(float4(S, 1), gFrame.viewProj);
        float2 suv = c.xy / c.w * float2(0.5, -0.5) + 0.5;
        if (any(suv < 0) || any(suv > 1)) continue;
        float sd = LoadDepth(int2(suv * gFrame.viewportSize));
        float3 Q = WorldFromDepth(suv, sd);
        float distS = length(S - gFrame.cameraPos), distQ = length(Q - gFrame.cameraPos);
        float blocked = distQ < distS - 0.01 ? 1.0 : 0.0;
        blocked *= saturate(1.0 - (length(Q - P) - R) / R);  // 너무 먼 가림은 덜 셈
        occ += blocked;
    }
    return 1.0 - occ / kSamples;
}

// ── 합성 ────────────────────────────────────────────────────────
float3 Sky(float2 uv)
{
    float y = 1.0 - uv.y;   // 0 아래, 1 위 (목업 world: Window Y 램프 0 / 0.45 / 1)
    return y < 0.45 ? lerp(gFrame.skyBottom, gFrame.skyMid, y / 0.45)
                    : lerp(gFrame.skyMid, gFrame.skyTop, (y - 0.45) / 0.55);
}

float4 PSComposite(PVOut i) : SV_Target
{
    int3 px = int3(i.pos.xy, 0);
    float4 src = Tex(gFrame.hdrIndex).Load(px);
    float3 c;
    if (src.a <= 0.5)
        c = Sky(i.uv);
    else
    {
        c = src.rgb;
        float4 deep = Tex(gFrame.deepIndex).Load(px);
        if (deep.a > 0)
        {
            Texture2D<float> aoTex = ResourceDescriptorHeap[gFrame.aoIndex];
            float ao = 0;
            [unroll] for (int y = -1; y <= 1; ++y)
                [unroll] for (int x = -1; x <= 1; ++x)
                    ao += aoTex.Load(int3(clamp(px.xy + int2(x, y) * 2, int2(0, 0), int2(gFrame.viewportSize) - 1), 0));
            ao /= 9;
            float band = Ramp(0.52, 0.42, ao);              // AO 0.42 이하 = 깊은 그늘색, 0.52 이상 = 그대로
            c = lerp(c, deep.rgb, band * deep.a);
        }
    }
    return float4(saturate(LinearToSrgb(c)), 1);
}

// ── 블룸 ────────────────────────────────────────────────────────
float4 PSBright(PVOut i) : SV_Target
{
    Texture2D<float4> d = Tex(gFrame.displayIndex);
    float2 t = 1.0 / gFrame.viewportSize;
    float3 sum = 0;
    [unroll] for (int y = 0; y < 2; ++y)
        [unroll] for (int x = 0; x < 2; ++x)
        {
            float3 a = d.SampleLevel(gLinearClamp, i.uv + (float2(x, y) - 0.5) * 2 * t, 0).rgb;
            sum += saturate((a - 0.82) / 0.18) * a;
        }
    return float4(sum * 0.25, 1);
}

float4 PSBlur(PVOut i) : SV_Target
{
    Texture2D<float4> s = Tex(gDraw.materialId);           // 원본 번호
    float2 dir = (gDraw.pass == 0 ? float2(1, 0) : float2(0, 1)) * gFrame.bloomTexel;
    float sigma = gFrame.bloomSigma;
    int radius = int(ceil(sigma * 3));
    float3 sum = 0;
    float wsum = 0;
    [loop] for (int k = -radius; k <= radius; ++k)
    {
        float w = exp(-0.5 * k * k / (sigma * sigma));
        sum += s.SampleLevel(gLinearClamp, i.uv + dir * k, 0).rgb * w;
        wsum += w;
    }
    return float4(sum / wsum, 1);
}

float4 PSFinal(PVOut i) : SV_Target
{
    if (gFrame.debugView == 1 || gFrame.debugView == 2)
    {
        Texture2D<float> aoTex = ResourceDescriptorHeap[gFrame.aoIndex];
        float ao = aoTex.Load(int3(i.pos.xy, 0));
        return float4((gFrame.debugView == 1 ? ao : Ramp(0.52, 0.42, ao)).xxx, 1);
    }
    float3 a = Tex(gFrame.displayIndex).Load(int3(i.pos.xy, 0)).rgb;
    float lum = (a.r + a.g + a.b) / 3.0;
    a += Tex(gFrame.bloomIndex).SampleLevel(gLinearClamp, i.uv, 0).rgb * 0.3;
    a = a * (1 - lum) * float3(0.97, 0.95, 1.05) + a * lum * float3(1.05, 1.01, 0.93);   // 분할톤
    a = 0.03 + a * 0.98;                                                                  // 리프트
    float2 q = (i.uv - 0.5) * 2;
    a *= 1 - 0.14 * saturate(length(q) - 0.55);                                           // 비네트
    return float4(SrgbToLinear(saturate(a)), 1);   // 백버퍼 RTV가 sRGB라 다시 선형으로
}
