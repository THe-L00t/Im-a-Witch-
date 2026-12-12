// GameClock.h — 게임 시간과 밤낮 (기획안 4.1·4.2.1): 24시간 ≈ 10분(잠정), 한 계절 약 14일.
//
// 하루는 새벽 → 낮 → 해질녘 → 밤으로 흐른다 (DayPhase).
//   해는 sunriseHour에 동쪽(+x)에서 떠 북쪽 하늘을 지나 sunsetHour에 서쪽(-x)으로 진다.
//   달은 해가 질 때 동쪽에서 떠 같은 길을 지나 해가 뜰 때 서쪽으로 진다.
//   해가 지평선 아래로 내려가면 직사광이 0까지 줄고(어스름), 이어서 달빛이 올라온다.
//   빛의 방향이 해 → 달로 넘어가는 순간에는 직사광이 없어서 화면이 튀지 않는다 (새벽은 그 반대 순서).
//
// 밤낮의 값(시각·세기·색)은 전부 DayNightTuning에 모아 두었다 — 게임에 맞게 고칠 곳은 거기 하나다.
#pragma once

#include "../Engine/Render/Renderer.h"

namespace witch
{
    enum class DayPhase { Dawn, Day, Dusk, Night };
    const wchar_t* DayPhaseName(DayPhase phase);   // 새벽 / 낮 / 해질녘 / 밤

    // 밤낮의 조절값. "해 높이"는 해 방향의 위쪽 성분(사인값)이다: 0 = 지평선, 0.1 ≈ 5.7°, 음수 = 지평선 아래.
    struct DayNightTuning
    {
        // ── 시각 (게임 시간)
        float sunriseHour = 6.0f;       // 해가 지평선에 걸리는 시각 (뜰 때)
        float sunsetHour = 18.0f;       //                           (질 때)
        float glowHours = 1.5f;         // 단계 구분: 해가 뜬 뒤 / 지기 전 이만큼이 새벽 / 해질녘
        float dimHours = 0.5f;          // 단계 구분: 해가 뜨기 전 / 진 뒤 이만큼이 새벽 / 해질녘 (그 밖의 해 없는 시간 = 밤)

        // ── 해와 달의 길
        float sunPeakDeg = 48.0f;       // 한낮의 해 높이 (10시 40분 무렵 = 셰이딩목업 s1의 해: 앙각 45°, 북북동)
        float moonPeakDeg = 40.0f;      // 한밤의 달 높이
        float moonLift = 0.15f;         // 달은 뜨고 질 때도 이만큼 떠 있다 (그림자가 끝없이 길어지지 않게)

        // ── 직사광의 세기. 빛값 = 세기 × ndl × 그림자 + 환경광, 명암 경계 0.40 (lib4.py toon)
        float sunIntensity = 1.25f;     // 낮: 태양 4.3 / π × 휘도(1, 0.9, 0.76)
        float sunLowIntensity = 0.30f;  // 해가 지평선에 걸렸을 때
        float sunRampFrom = -0.02f;     // 해 높이가 여기서부터
        float sunFullAt = 0.12f;        //   여기까지 오르는 동안 sunLowIntensity → sunIntensity
        float moonIntensity = 0.90f;    // 밤
        // ── 빛 단계에 얹히는 직사광의 양 (환경광 대비). 밤은 낮보다 적다:
        //    아케인의 밤은 전체가 어둡고, 밝은 곳은 달빛이 아니라 등불·창 같은 따뜻한 빛이다 (조사 문서 §2.6).
        //    달빛이 낮의 햇빛만큼 얹히면 잔디가 낮처럼 밝은 초록이 된다 (이전 값 0.50에서 달빛 받는 풀의 밝기 L 0.57).
        float sunEnergy = 0.50f;        // 낮
        float moonEnergy = 0.18f;       // 밤
        float handoverAt = -0.04f;      // 해 높이가 여기까지 내려가면 직사광 0. 빛의 방향이 해 ↔ 달로 넘어가는 곳
        float moonFullAt = -0.10f;      // 해 높이가 여기까지 내려가면 달빛이 다 올라온다

        // ── 낮·노을·밤을 섞는 기준 (해 높이)
        float darkAt = -0.06f;          // 이보다 낮으면 밤의 색
        float brightAt = 0.14f;         // 이보다 높으면 낮의 색
        float glowFrom = 0.35f;         // 이 아래로 내려오면 노을빛이 섞이기 시작하고
        float glowFullAt = 0.05f;       //   여기서 가장 짙다

        // ── 환경광의 양 (빛값에 들어가는 몫). 낮: 0.38 × 휘도(#BCC9E6)
        float ambient = 0.22f;
        float ambientNightScale = 0.6f; // 밤에는 이 비율로

        // ── 빛 받는 면에 곱하는 색 (낮 = 목업 LIT)
        DirectX::XMFLOAT3 litDay{ 1.07f, 1.0f, 0.90f }, litGlow{ 1.12f, 0.86f, 0.70f }, litNight{ 0.62f, 0.70f, 0.98f };
        // ── 환경광에 곱하는 색 (그늘 쪽)
        DirectX::XMFLOAT3 shadeDay{ 1.0f, 1.0f, 1.0f }, shadeGlow{ 0.92f, 0.84f, 0.92f }, shadeNight{ 0.27f, 0.31f, 0.54f };   // 밤의 환경광: 팔레트의 달밤 남색 쪽으로 어둡게 (이전 0.40, 0.44, 0.66)
        // ── 환경광의 색 (세기 포함). 위를 보는 면은 하늘빛(차가움), 아래를 보는 면은 지면에서 되비친 빛(따뜻함).
        //    낮: 하늘 (0.86, 0.91, 1.00) × 0.80, 지면 (1.00, 0.92, 0.80) × 0.55. 노을: 하늘이 모브로, 지면이 주황으로.
        //    색은 옅게 둔다 (진하면 그늘의 빨강이 분홍으로 뜬다). 밤은 shadeNight가 곱해져 어둡고 푸르게 된다.
        DirectX::XMFLOAT3 ambientSkyDay{ 0.688f, 0.728f, 0.80f }, ambientSkyGlow{ 0.72f, 0.64f, 0.70f };
        DirectX::XMFLOAT3 ambientGroundDay{ 0.55f, 0.506f, 0.44f }, ambientGroundGlow{ 0.54f, 0.43f, 0.34f };
        float groundBounceNight = 0.4f; // 해가 없으면 지면에서 되비치는 빛을 이 비율로 줄인다

        // ── 하늘 (아래 / 가운데 / 위, sRGB 16진수). 기획안 7.1 팔레트
        uint32_t skyDay[3]   = { 0xE3CDB8, 0xAABADA, 0x91B2F7 };   // 고서 양피지 / 맑은 하늘과 안개 하늘 사이 / 맑은 하늘
        uint32_t skyGlow[3]  = { 0xE7B79A, 0xB89A9E, 0x947B7B };   // 황혼 모브
        uint32_t skyNight[3] = { 0x4A4F72, 0x3A4268, 0x31395D };   // 달밤 남색

        // ── 별: 낮의 색이 이만큼 섞이기 전까지 보인다 (0 = 완전한 밤에만)
        float starsUntilDay = 0.5f;
    };

    class GameClock
    {
    public:
        float secondsPerDay = 600.0f;   // 잠정: 실제 10분 = 게임 24시간
        int   daysPerSeason = 14;
        int   seasonCount = 4;          // 계절 종류·지역 구성은 사용자가 정해 옴 (기획안 A4) — 자리만
        DayNightTuning tuning;

        void  SetHour(float hour);      // 오늘의 그 시각으로 (날짜는 그대로)
        void  AddHours(float hours);    // 시각을 앞뒤로 옮긴다 (날짜도 따라 넘어간다)
        void  Advance(float realSeconds, float speed = 1.0f);

        float Hour() const;             // 0~24
        int   Day() const;              // 0부터
        int   DayOfSeason() const { return Day() % daysPerSeason; }
        int   SeasonIndex() const { return (Day() / daysPerSeason) % seasonCount; }

        DayPhase Phase() const;
        bool  IsNight() const { return Phase() == DayPhase::Night; }
        float SunHeight() const;        // 해 높이 (사인값, 위 설명)

        Lighting ComputeLighting() const;

    private:
        // 해·달이 있는 쪽을 가리키는 방향
        void  Bodies(DirectX::XMFLOAT3& toSun, DirectX::XMFLOAT3& toMoon) const;

        double m_totalHours = 9.0;      // 첫날 아침 9시
    };
}
