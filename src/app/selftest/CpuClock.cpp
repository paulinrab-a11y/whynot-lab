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
#else
 #include <sys/resource.h>
 #include <unistd.h>
#endif

#if defined(__APPLE__)
 #include <mach/mach.h>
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
   #else
    // (24/12) como o GetProcessTimes: usuário + sistema, somando todas as threads do processo
    if (rusage u {}; getrusage (RUSAGE_SELF, &u) == 0)
        return 1000.0 * (double) (u.ru_utime.tv_sec + u.ru_stime.tv_sec) + (double) (u.ru_utime.tv_usec + u.ru_stime.tv_usec) / 1000.0;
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
   #elif defined(__APPLE__)
    // (24/12) como o GetSystemTimes: os ticks ocupados de todos os núcleos (usuário, sistema e nice), em ms
    static const mach_port_t host = mach_host_self();
    static const double msPerTick = 1000.0 / (double) juce::jmax (1L, sysconf (_SC_CLK_TCK));
    host_cpu_load_info_data_t load {};
    mach_msg_type_number_t count = HOST_CPU_LOAD_INFO_COUNT;

    if (host_statistics (host, HOST_CPU_LOAD_INFO, (host_info_t) &load, &count) == KERN_SUCCESS)
        return msPerTick * ((double) load.cpu_ticks[CPU_STATE_USER] + (double) load.cpu_ticks[CPU_STATE_SYSTEM]
                            + (double) load.cpu_ticks[CPU_STATE_NICE]);
   #endif
    return 0.0;
}

} // namespace whynot::selftest
