#include "ControlPlatform.h"

#if defined (_WIN32)
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #ifndef WIN32_LEAN_AND_MEAN
  #define WIN32_LEAN_AND_MEAN
 #endif
 #include <winsock2.h>
 #include <windows.h>
 #include <bcrypt.h>
 #pragma comment (lib, "bcrypt.lib")
 #pragma comment (lib, "ws2_32.lib")
#else
 #include <cerrno>
 #include <fstream>
 #include <poll.h>
 #include <sys/socket.h>
 #include <signal.h>
 #include <unistd.h>
#endif

namespace whynot::control
{

bool secureRandomBytes (std::uint8_t* out, std::size_t size) noexcept
{
   #if defined (_WIN32)
    while (size > 0)
    {
        const auto chunk = (ULONG) (size > 0x10000 ? 0x10000 : size);

        if (! BCRYPT_SUCCESS (BCryptGenRandom (nullptr, out, chunk, BCRYPT_USE_SYSTEM_PREFERRED_RNG)))
            return false;

        out += chunk;
        size -= chunk;
    }

    return true;
   #else
    std::ifstream urandom ("/dev/urandom", std::ios::binary);
    return urandom.read (reinterpret_cast<char*> (out), (std::streamsize) size).good();
   #endif
}

bool isProcessAlive (std::uint32_t pid) noexcept
{
   #if defined (_WIN32)
    if (pid == 0)
        return false;

    const HANDLE h = OpenProcess (SYNCHRONIZE | PROCESS_QUERY_LIMITED_INFORMATION, FALSE, (DWORD) pid);

    if (h == nullptr)
        return false;

    const bool alive = WaitForSingleObject (h, 0) == WAIT_TIMEOUT;
    CloseHandle (h);
    return alive;
   #else
    return pid != 0 && kill ((pid_t) pid, 0) == 0;
   #endif
}

std::uint32_t currentProcessId() noexcept
{
   #if defined (_WIN32)
    return (std::uint32_t) GetCurrentProcessId();
   #else
    return (std::uint32_t) getpid();
   #endif
}

int sendSome (int handle, const std::uint8_t* data, int size, int timeoutMs) noexcept
{
   #if defined (_WIN32)
    const auto s = (SOCKET) handle;
    fd_set writable;
    FD_ZERO (&writable);
    FD_SET (s, &writable);
    timeval tv { timeoutMs / 1000, (timeoutMs % 1000) * 1000 };

    const int ready = select (0, nullptr, &writable, nullptr, &tv);

    if (ready < 0)
        return -1;

    if (ready == 0)
        return 0;

    const int sent = send (s, reinterpret_cast<const char*> (data), size, 0);

    if (sent < 0)
        return WSAGetLastError() == WSAEWOULDBLOCK ? 0 : -1;

    return sent;
   #else
    pollfd p { handle, POLLOUT, 0 };
    const int ready = poll (&p, 1, timeoutMs);

    if (ready < 0)
        return errno == EINTR ? 0 : -1;

    if (ready == 0)
        return 0;

   #ifdef MSG_NOSIGNAL
    const auto sent = send (handle, data, (std::size_t) size, MSG_NOSIGNAL);
   #else
    const auto sent = send (handle, data, (std::size_t) size, 0);
   #endif

    if (sent < 0)
        return (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR) ? 0 : -1;

    return (int) sent;
   #endif
}

} // namespace whynot::control
