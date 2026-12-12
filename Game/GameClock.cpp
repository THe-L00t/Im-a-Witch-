#include "GameClock.h"

#include <algorithm>
#include <cmath>

using namespace DirectX;

namespace witch
{
    namespace
    {
        float Smooth(float a, float b, float x)
        {
            float t = std::clamp((x - a) / (b - a), 0.0f, 1.0f);
            return t * t * (3.0f - 2.0f * t);
        }
        XMFLOAT3 Lerp(const XMFLOAT3& a, const XMFLOAT3& b, float t)
        {
            return { a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t };
        }
    }

    void GameClock::SetHour(float hour)
    {
        m_totalHours = std::floor(m_totalHours / 24.0) * 24.0 + std::fmod(std::max(hour, 0.0f), 24.0f);
    }

    void GameClock::Advance(float realSeconds, float speed)
    {
        m_totalHours += double(realSeconds) * speed * 24.0 / double(secondsPerDay);
    }

    float GameClock::Hour() const { return float(std::fmod(m_totalHours, 24.0)); }
    int   GameClock::Day() const  { return int(m_totalHours / 24.0); }

    Lighting GameClock::ComputeLighting() const
    {
        const float h = Hour();
        // 해 길: 6시 동(+x)에서 떠 정오에 북(+z) 하늘 최고 48°, 18시 서(-x).
        // 10시 40분 무렵 = 셰이딩목업 s1의 해 (앙각 45°, 북북동에서 비춤).
        const float t = (h - 6.0f) / 12.0f;                        // 0..1 낮
        const float az = t * XM_PI;
        const float elevRad = XMConvertToRadians(48.0f) * std::sin(t * XM_PI);
        XMFLOAT3 toSun, toMoon;
        XMStoreFloat3(&toSun, XMVector3Normalize(XMVectorSet(std::cos(az) * std::cos(elevRad), std::sin(elevRad), std::sin(az) * std::cos(elevRad), 0)));
        const float tm = t - 1.0f;                                 // 밤: 달이 같은 길로
        const float mElev = XMConvertToRadians(40.0f) * std::sin(tm * XM_PI);
        XMStoreFloat3(&toMoon, XMVector3Normalize(XMVectorSet(std::cos(tm * XM_PI) * std::cos(mElev), std::fabs(std::sin(mElev)) + 0.15f,
                                                              std::sin(tm * XM_PI) * std::cos(mElev), 0)));
        const float elev = toSun.y;
        const float day = Smooth(-0.06f, 0.14f, elev);
        const float dusk = 1.0f - Smooth(0.05f, 0.35f, elev);      // 해가 낮을수록 1

        Lighting L;
        const bool sunUp = elev > -0.02f;
        const XMFLOAT3 dir = sunUp ? toSun : toMoon;
        L.lightDir = { -dir.x, -dir.y, -dir.z };

        // 빛값 = intensity × ndl × 그림자 + ambient, 경계 0.40 (lib4.py toon)
        //   낮: 태양 4.3 / π × 휘도(1, 0.9, 0.76) ≈ 1.25, 환경광 0.38 × 휘도(#BCC9E6) ≈ 0.22 (scene stage())
        L.lightIntensity = sunUp ? 1.25f * Smooth(-0.02f, 0.12f, elev) + 0.3f * (1 - Smooth(-0.02f, 0.12f, elev)) : 0.9f;
        L.ambient = 0.22f * (0.6f + 0.4f * day);
        L.litColor = Lerp({ 0.62f, 0.70f, 0.98f }, Lerp({ 1.07f, 1.0f, 0.90f }, { 1.12f, 0.86f, 0.70f }, dusk * day), day);   // 낮 = 목업 LIT
        L.shadeColor = Lerp({ 0.40f, 0.44f, 0.66f }, Lerp({ 1.0f, 1.0f, 1.0f }, { 0.92f, 0.84f, 0.92f }, dusk), day);

        // 환경광 (회화풍 툰): 위를 보는 면은 하늘빛(차가움), 아래를 보는 면은 지면에서 되비친 빛(따뜻함).
        //   낮: 하늘 (0.86, 0.91, 1.00) × 0.80, 지면 (1.00, 0.92, 0.80) × 0.55. 해질녘: 하늘이 모브로, 지면이 주황으로.
        //   색은 옅게 둔다 (진하면 그늘의 빨강이 분홍으로 뜬다). 차가운 그늘은 재질의 색상 이동이 맡는다.
        //   밤은 shadeColor가 곱해져 어둡고 푸르게 된다. 해가 없으면 지면에서 되비치는 빛도 줄인다.
        L.ambientSky = Lerp({ 0.688f, 0.728f, 0.80f }, { 0.72f, 0.64f, 0.70f }, dusk * day);
        L.ambientGround = Lerp({ 0.55f, 0.506f, 0.44f }, { 0.54f, 0.43f, 0.34f }, dusk * day);
        const float bounce = 0.4f + 0.6f * day;
        L.ambientGround = { L.ambientGround.x * bounce, L.ambientGround.y * bounce, L.ambientGround.z * bounce };

        // 하늘: 낮 = 목업 world 램프(아래 #F1E4D6, 0.45 #CCD8EE, 위 #86A6DC). 황혼·밤 = 기획안 7.1 팔레트
        // 낮 하늘은 팔레트 색: 아래 = 고서 양피지 #E3CDB8, 가운데 = 맑은 하늘과 안개 하늘 사이 #AABADA, 위 = 맑은 하늘 #91B2F7
        // (이전: 목업 world 램프 #F1E4D6 / #CCD8EE / #86A6DC)
        const XMFLOAT3 dayB = SrgbToLinear(0xE3CDB8), dayM = SrgbToLinear(0xAABADA), dayT = SrgbToLinear(0x91B2F7);
        const XMFLOAT3 duskB = SrgbToLinear(0xE7B79A), duskM = SrgbToLinear(0xB89A9E), duskT = SrgbToLinear(0x947B7B);   // 황혼 모브
        const XMFLOAT3 nightB = SrgbToLinear(0x4A4F72), nightM = SrgbToLinear(0x3A4268), nightT = SrgbToLinear(0x31395D); // 달밤 남색
        L.skyBottom = Lerp(nightB, Lerp(dayB, duskB, dusk), day);
        L.skyMid = Lerp(nightM, Lerp(dayM, duskM, dusk), day);
        L.skyTop = Lerp(nightT, Lerp(dayT, duskT, dusk), day);
        L.dayFactor = day;
        return L;
    }
}
