// Timer.h — QueryPerformanceCounter 기반 프레임 타이머.
#pragma once

#include <cstdint>

namespace witch
{
    class Timer
    {
    public:
        Timer();
        void   Reset();
        float  Tick();                 // 지난 Tick 이후 초. 멈춤·디버거 대비 0.1초로 자름.
        double Total() const { return m_total; }

    private:
        int64_t m_frequency = 1;
        int64_t m_last = 0;
        double  m_total = 0.0;
    };
}
