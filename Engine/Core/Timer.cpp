#include "Timer.h"
#include "Common.h"

namespace witch
{
    Timer::Timer()
    {
        LARGE_INTEGER f;
        QueryPerformanceFrequency(&f);
        m_frequency = f.QuadPart;
        Reset();
    }

    void Timer::Reset()
    {
        LARGE_INTEGER now;
        QueryPerformanceCounter(&now);
        m_last = now.QuadPart;
        m_total = 0.0;
    }

    void Timer::SkipElapsed()
    {
        LARGE_INTEGER now;
        QueryPerformanceCounter(&now);
        m_last = now.QuadPart;
    }

    float Timer::Tick()
    {
        LARGE_INTEGER now;
        QueryPerformanceCounter(&now);
        double dt = static_cast<double>(now.QuadPart - m_last) / static_cast<double>(m_frequency);
        m_last = now.QuadPart;
        if (dt > 0.1) dt = 0.1;
        if (dt < 0.0) dt = 0.0;
        m_total += dt;
        return static_cast<float>(dt);
    }
}
