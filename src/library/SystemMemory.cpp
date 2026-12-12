#include "SystemMemory.h"

#if defined(_WIN32)
 #ifndef WIN32_LEAN_AND_MEAN
  #define WIN32_LEAN_AND_MEAN
 #endif
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
 #include <psapi.h>
#elif defined(__APPLE__)
 #include <mach/mach.h>
#endif

namespace whynot::library
{

int availableMemoryMB() noexcept
{
   #if defined(_WIN32)
    MEMORYSTATUSEX status {};
    status.dwLength = sizeof (status);

    if (GlobalMemoryStatusEx (&status) != 0)
        return (int) (status.ullAvailPhys / (1024ull * 1024ull));
   #elif defined(__APPLE__)
    // livre + inativa: a inativa o macOS devolve na hora, é o que o Monitor de Atividade conta como disponível
    static const mach_port_t host = mach_host_self();
    vm_statistics64_data_t vm {};
    mach_msg_type_number_t count = HOST_VM_INFO64_COUNT;

    if (host_statistics64 (host, HOST_VM_INFO64, reinterpret_cast<host_info64_t> (&vm), &count) == KERN_SUCCESS)
        return (int) (((unsigned long long) vm.free_count + vm.inactive_count) * (unsigned long long) vm_page_size / (1024ull * 1024ull));
   #endif

    return -1;
}

int processMemoryMB() noexcept
{
   #if defined(_WIN32)
    PROCESS_MEMORY_COUNTERS_EX counters {};
    counters.cb = sizeof (counters);

    if (GetProcessMemoryInfo (GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*> (&counters), sizeof (counters)) != 0)
        return (int) (counters.PrivateUsage / (1024ull * 1024ull));
   #elif defined(__APPLE__)
    mach_task_basic_info_data_t info {};
    mach_msg_type_number_t count = MACH_TASK_BASIC_INFO_COUNT;

    if (task_info (mach_task_self(), MACH_TASK_BASIC_INFO, reinterpret_cast<task_info_t> (&info), &count) == KERN_SUCCESS)
        return (int) (info.resident_size / (1024ull * 1024ull));
   #endif

    return -1;
}

} // namespace whynot::library
