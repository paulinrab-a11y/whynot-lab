#include "CpuClock.h"

#include <JuceHeader.h>

#if defined(_WIN32)
 #ifndef WIN32_LEAN_AND_MEAN
  #define WIN32_LEAN_AND_MEAN
 #endif
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
 #include <intrin.h>
#endif

namespace whynot::selftest
{

double threadCpuMs()
{
   #if defined(_WIN32)
    // os ciclos de QueryThreadCycleTime andam no passo do TSC: a conversão sai de 20 ms de TSC contra o QueryPerformanceCounter
    static const double ticksPerMs = []
    {
        LARGE_INTEGER f, q0, q1;
        QueryPerformanceFrequency (&f);
        QueryPerformanceCounter (&q0);
        const auto c0 = __rdtsc();

        do { QueryPerformanceCounter (&q1); } while ((double) (q1.QuadPart - q0.QuadPart) < 0.02 * (double) f.QuadPart);

        return (double) (__rdtsc() - c0) / (1000.0 * (double) (q1.QuadPart - q0.QuadPart) / (double) f.QuadPart);
    }();

    ULONG64 cycles = 0;

    if (ticksPerMs > 0.0 && QueryThreadCycleTime (GetCurrentThread(), &cycles))
        return (double) cycles / ticksPerMs;
   #endif
    return juce::Time::getMillisecondCounterHiRes();
}

double processCpuMs()
{
   #if defined(_WIN32)
    FILETIME created, exited, kernel, user;

    if (GetProcessTimes (GetCurrentProcess(), &created, &exited, &kernel, &user))
    {
        const auto ticks = [] (const FILETIME& t) { return (double) (((ULONGLONG) t.dwHighDateTime << 32) | t.dwLowDateTime); };
        return (ticks (kernel) + ticks (user)) / 10000.0;
    }
   #endif
    return juce::Time::getMillisecondCounterHiRes();
}

double machineBusyMs()
{
   #if defined(_WIN32)
    FILETIME idle, kernel, user;   // o kernel já inclui o ocioso

    if (GetSystemTimes (&idle, &kernel, &user))
    {
        const auto ticks = [] (const FILETIME& t) { return (double) (((ULONGLONG) t.dwHighDateTime << 32) | t.dwLowDateTime); };
        return (ticks (kernel) + ticks (user) - ticks (idle)) / 10000.0;
    }
   #endif
    return 0.0;
}

} // namespace whynot::selftest
