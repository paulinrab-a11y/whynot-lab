#include "SystemMemory.h"

#if defined(_WIN32)
 #ifndef WIN32_LEAN_AND_MEAN
  #define WIN32_LEAN_AND_MEAN
 #endif
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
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

} // namespace whynot::library
