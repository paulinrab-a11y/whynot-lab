// Ver ProcessCounters.h. Sem JUCE, para o windows.h não brigar com ele (como o ThreadCycles.cpp).

#include "ProcessCounters.h"

#ifdef _WIN32
 #ifndef WIN32_LEAN_AND_MEAN
  #define WIN32_LEAN_AND_MEAN
 #endif
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
 #include <psapi.h>
 #include <tlhelp32.h>
#endif

namespace whynot::selftest
{

ProcessCounters processCounters() noexcept
{
    ProcessCounters c;

   #ifdef _WIN32
    const auto self = GetCurrentProcess();
    PROCESS_MEMORY_COUNTERS_EX memory {};

    if (GetProcessMemoryInfo (self, reinterpret_cast<PROCESS_MEMORY_COUNTERS*> (&memory), sizeof (memory)) != 0)
        c.privateMB = (double) memory.PrivateUsage / (1024.0 * 1024.0);

    DWORD handles = 0;

    if (GetProcessHandleCount (self, &handles) != 0)
        c.handles = (int) handles;

    c.gdi = (int) GetGuiResources (self, GR_GDIOBJECTS);
    c.user = (int) GetGuiResources (self, GR_USEROBJECTS);

    if (const auto snapshot = CreateToolhelp32Snapshot (TH32CS_SNAPTHREAD, 0); snapshot != INVALID_HANDLE_VALUE)
    {
        const auto pid = GetCurrentProcessId();
        THREADENTRY32 t {};
        t.dwSize = sizeof (t);

        for (BOOL more = Thread32First (snapshot, &t); more != FALSE; more = Thread32Next (snapshot, &t))
            if (t.th32OwnerProcessID == pid)
                ++c.threads;

        CloseHandle (snapshot);
    }
   #endif

    return c;
}

} // namespace whynot::selftest
