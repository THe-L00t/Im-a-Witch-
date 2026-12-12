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
        void   SkipElapsed();          // 지금까지 흐른 시간을 버린다 (불러오기처럼 오래 걸린 일 뒤에. 다음 Tick에 들어가지 않는다)
        double Total() const { return m_total; }

    private:
        int64_t m_frequency = 1;
        int64_t m_last = 0;
        double  m_total = 0.0;
    };
}
