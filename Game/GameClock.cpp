#include "GameClock.h"

#include <algorithm>
#include <cmath>

using namespace DirectX;

namespace witch
{
    namespace
    {
        // a에서 0, b에서 1 (a > b여도 된다)
        float Smooth(float a, float b, float x)
        {
            float t = std::clamp((x - a) / (b - a), 0.0f, 1.0f);
            return t * t * (3.0f - 2.0f * t);
        }
        XMFLOAT3 Lerp(const XMFLOAT3& a, const XMFLOAT3& b, float t)
        {
            return { a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t };
        }
        // 밤 → (낮 ↔ 노을) 세 색 섞기
        XMFLOAT3 Mix3(const XMFLOAT3& night, const XMFLOAT3& dayColor, const XMFLOAT3& glow, float day, float glowAmount)
        {
            return Lerp(night, Lerp(dayColor, glow, glowAmount), day);
        }
    }

    const wchar_t* DayPhaseName(DayPhase phase)
    {
        switch (phase)
        {
        case DayPhase::Dawn: return L"새벽";
        case DayPhase::Day:  return L"낮";
        case DayPhase::Dusk: return L"해질녘";
        default:             return L"밤";
        }
    }

    void GameClock::SetHour(float hour)
    {
        m_totalHours = std::floor(m_totalHours / 24.0) * 24.0 + std::fmod(std::max(hour, 0.0f), 24.0f);
    }

    void GameClock::AddHours(float hours)
    {
        m_totalHours = std::max(m_totalHours + double(hours), 0.0);
    }

    void GameClock::Advance(float realSeconds, float speed)
    {
        m_totalHours += double(realSeconds) * speed * 24.0 / double(secondsPerDay);
    }

    float GameClock::Hour() const { return float(std::fmod(m_totalHours, 24.0)); }
    int   GameClock::Day() const  { return int(m_totalHours / 24.0); }

    DayPhase GameClock::Phase() const
    {
        const DayNightTuning& k = tuning;
        const float h = Hour();
        if (h >= k.sunriseHour - k.dimHours && h < k.sunriseHour + k.glowHours) return DayPhase::Dawn;
        if (h >= k.sunriseHour + k.glowHours && h < k.sunsetHour - k.glowHours) return DayPhase::Day;
        if (h >= k.sunsetHour - k.glowHours && h < k.sunsetHour + k.dimHours)   return DayPhase::Dusk;
        return DayPhase::Night;
    }

    void GameClock::Bodies(XMFLOAT3& toSun, XMFLOAT3& toMoon) const
    {
        const DayNightTuning& k = tuning;
        const float h = Hour();
        // t: 0 = 해돋이, 1 = 해넘이, 1~2 = 밤 (2 = 다음 해돋이)
        const float dayLen = k.sunsetHour - k.sunriseHour, nightLen = 24.0f - dayLen;
        const float t = (h >= k.sunriseHour && h < k.sunsetHour)
                      ? (h - k.sunriseHour) / dayLen
                      : 1.0f + (h >= k.sunsetHour ? h - k.sunsetHour : h + 24.0f - k.sunsetHour) / nightLen;
        // 해: 동(+x)에서 떠 한낮에 북(+z) 하늘 가장 높은 곳, 서(-x)로 진다. 밤에는 같은 원을 따라 지평선 아래를 돈다.
        const float az = t * XM_PI;
        const float elev = XMConvertToRadians(k.sunPeakDeg) * std::sin(t * XM_PI);
        XMStoreFloat3(&toSun, XMVector3Normalize(XMVectorSet(std::cos(az) * std::cos(elev), std::sin(elev), std::sin(az) * std::cos(elev), 0)));
        // 달: 해보다 반 바퀴 늦게 같은 길로
        const float tm = t - 1.0f;
        const float mElev = XMConvertToRadians(k.moonPeakDeg) * std::sin(tm * XM_PI);
        XMStoreFloat3(&toMoon, XMVector3Normalize(XMVectorSet(std::cos(tm * XM_PI) * std::cos(mElev), std::fabs(std::sin(mElev)) + k.moonLift,
                                                              std::sin(tm * XM_PI) * std::cos(mElev), 0)));
    }

    float GameClock::SunHeight() const
    {
        XMFLOAT3 toSun, toMoon;
        Bodies(toSun, toMoon);
        return toSun.y;
    }

    Lighting GameClock::ComputeLighting() const
    {
        const DayNightTuning& k = tuning;
        XMFLOAT3 toSun, toMoon;
        Bodies(toSun, toMoon);
        const float height = toSun.y;
        const float day = Smooth(k.darkAt, k.brightAt, height);                 // 0 밤 ~ 1 낮
        const float glow = 1.0f - Smooth(k.glowFullAt, k.glowFrom, height);     // 해가 낮을수록 1 (노을)

        Lighting L;
        // 직사광: 해가 handoverAt보다 높으면 해, 낮으면 달. 넘어가는 곳에서 둘 다 0이다.
        if (height > k.handoverAt)
        {
            const float ramp = Smooth(k.sunRampFrom, k.sunFullAt, height);
            const float present = Smooth(k.handoverAt, 0.0f, height);           // 지평선 아래에서 사라진다
            L.lightDir = { -toSun.x, -toSun.y, -toSun.z };
            L.lightIntensity = (k.sunIntensity * ramp + k.sunLowIntensity * (1 - ramp)) * present;
            L.directLight = present;
        }
        else
        {
            const float present = Smooth(k.handoverAt, k.moonFullAt, height);   // 해가 더 내려갈수록 올라온다
            L.lightDir = { -toMoon.x, -toMoon.y, -toMoon.z };
            L.lightIntensity = k.moonIntensity * present;
            L.directLight = present;
        }

        L.ambient = k.ambient * (k.ambientNightScale + (1.0f - k.ambientNightScale) * day);
        L.litColor = Mix3(k.litNight, k.litDay, k.litGlow, day, glow * day);
        L.sunEnergy = k.moonEnergy + (k.sunEnergy - k.moonEnergy) * day;
        L.shadeColor = Mix3(k.shadeNight, k.shadeDay, k.shadeGlow, day, glow);

        L.ambientSky = Lerp(k.ambientSkyDay, k.ambientSkyGlow, glow * day);
        L.ambientGround = Lerp(k.ambientGroundDay, k.ambientGroundGlow, glow * day);
        const float bounce = k.groundBounceNight + (1.0f - k.groundBounceNight) * day;
        L.ambientGround = { L.ambientGround.x * bounce, L.ambientGround.y * bounce, L.ambientGround.z * bounce };

        XMFLOAT3* sky[3] = { &L.skyBottom, &L.skyMid, &L.skyTop };
        for (int i = 0; i < 3; ++i)
            *sky[i] = Mix3(SrgbToLinear(k.skyNight[i]), SrgbToLinear(k.skyDay[i]), SrgbToLinear(k.skyGlow[i]), day, glow);
        L.dayFactor = day;
        L.starlight = 1.0f - Smooth(0.0f, std::max(k.starsUntilDay, 1e-3f), day);
        return L;
    }
}
