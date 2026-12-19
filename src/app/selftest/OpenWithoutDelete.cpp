// Abrir um arquivo como a maioria dos programas que leem (31/12, leva 33): lendo e deixando escrever, mas sem liberar
// para troca ou remoção (sem FILE_SHARE_DELETE). Sem JUCE, para o windows.h não brigar com ele. Ver ReportLocked.cpp.

#ifdef _WIN32
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
#endif

namespace whynot::selftest
{

void* openWithoutShareDelete (const wchar_t* path) noexcept
{
   #ifdef _WIN32
    const HANDLE h = CreateFileW (path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    return h == INVALID_HANDLE_VALUE ? nullptr : h;
   #else
    (void) path;
    return nullptr;
   #endif
}

void closeOpenedFile (void* handle) noexcept
{
   #ifdef _WIN32
    if (handle != nullptr)
        CloseHandle (handle);
   #else
    (void) handle;
   #endif
}

} // namespace whynot::selftest
