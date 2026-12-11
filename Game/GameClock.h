// GameClock.h — 게임 시간 (기획안 4.1·4.2.1): 24시간 ≈ 10분(잠정), 한 계절 약 14일.
// 낮(따뜻한 오후광)·밤(달빛) 조명도 여기서 정한다.
#pragma once

#include "../Engine/Render/Renderer.h"

namespace witch
{
    class GameClock
    {
    public:
        float secondsPerDay = 600.0f;   // 잠정: 실제 10분 = 게임 24시간
        int   daysPerSeason = 14;
        int   seasonCount = 4;          // 계절 종류·지역 구성은 사용자가 정해 옴 (기획안 A4) — 자리만

        void  SetHour(float hour);
        void  Advance(float realSeconds, float speed = 1.0f);

        float Hour() const;             // 0~24
        int   Day() const;              // 0부터
        int   DayOfSeason() const { return Day() % daysPerSeason; }
        int   SeasonIndex() const { return (Day() / daysPerSeason) % seasonCount; }

        Lighting ComputeLighting() const;

    private:
        double m_totalHours = 9.0;      // 첫날 아침 9시
    };
}
