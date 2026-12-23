// As threads do processo agora (23/12, leva 50): ver RenderThreads.cpp. Sem JUCE, como o ThreadCycles.cpp.

#include "ProcessThreads.h"

#ifdef _WIN32
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
 #include <tlhelp32.h>
#endif

namespace whynot::selftest
{

int processThreadCount() noexcept
{
   #ifdef _WIN32
    const HANDLE snap = CreateToolhelp32Snapshot (TH32CS_SNAPTHREAD, 0);

    if (snap == INVALID_HANDLE_VALUE)
        return 0;

    const DWORD self = GetCurrentProcessId();
    THREADENTRY32 e {};
    e.dwSize = sizeof (e);
    int n = 0;

    for (BOOL more = Thread32First (snap, &e); more; more = Thread32Next (snap, &e))
        n += e.th32OwnerProcessID == self ? 1 : 0;

    CloseHandle (snap);
    return n;
   #else
    return 0;
   #endif
}

void raiseThisThreadPriority() noexcept
{
   #ifdef _WIN32
    SetThreadPriority (GetCurrentThread(), THREAD_PRIORITY_HIGHEST);
   #endif
}

} // namespace whynot::selftest
