// Os ciclos de CPU da thread que chama (30/12, leva 32): ver TimingKit.h. Sem JUCE, para o windows.h não brigar com ele.

#ifdef _WIN32
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
#else
 #include <ctime>
#endif

namespace whynot::selftest
{

double threadCycles() noexcept
{
   #ifdef _WIN32
    ULONG64 cycles = 0;
    QueryThreadCycleTime (GetCurrentThread(), &cycles);
    return (double) cycles;
   #else
    timespec t {};
    clock_gettime (CLOCK_THREAD_CPUTIME_ID, &t);
    return (double) t.tv_sec * 1.0e9 + (double) t.tv_nsec;
   #endif
}

} // namespace whynot::selftest
