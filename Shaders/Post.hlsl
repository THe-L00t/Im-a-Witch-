// Post.hlsl — 툰 결정 뒤 처리.
//   Composite: 하늘 그라데이션 → 표시 공간(sRGB 값)으로 잘라 저장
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

// ── 합성 ────────────────────────────────────────────────────────
float3 Sky(float2 uv)
{
    float y = 1.0 - uv.y;   // 0 아래, 1 위 (목업 world: Window Y 램프 0 / 0.45 / 1)
    return y < 0.45 ? lerp(gFrame.skyBottom, gFrame.skyMid, y / 0.45)
                    : lerp(gFrame.skyMid, gFrame.skyTop, (y - 0.45) / 0.55);
}

float4 PSComposite(PVOut i) : SV_Target
{
    float4 src = Tex(gFrame.hdrIndex).Load(int3(i.pos.xy, 0));
    // 알파 = 덮임 (지형·물체 1, 하늘 0, 하늘 위에 그은 외곽선은 그 사이) → 하늘은 덮이지 않은 만큼만 보인다.
    // 하늘 픽셀에 더해진 빛 기둥(알파 0)은 그대로 더해진다.
    float3 c = src.rgb + Sky(i.uv) * (1.0 - saturate(src.a));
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
    if (gFrame.debugView >= 1 && gFrame.debugView <= 3)
    {
        float2 v = Tex(gFrame.visIndex).Load(int3(i.pos.xy, 0)).rg;
        float d = gFrame.debugView == 1 ? v.g : gFrame.debugView == 2 ? Ramp(0.52, 0.42, v.g) : v.r;
        return float4(d.xxx, 1);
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
