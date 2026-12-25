#pragma once

// Os contadores do próprio processo para a maratona (24/12): memória, handles, objetos GDI/USER e threads.
// Sem JUCE (o windows.h fica só no .cpp). Fora do Windows tudo vem zerado.

namespace whynot::selftest
{

struct ProcessCounters
{
    double privateMB = 0;   // memória privada (commit), a que cresce num vazamento de heap
    int handles = 0, gdi = 0, user = 0, threads = 0;
};

ProcessCounters processCounters() noexcept;

} // namespace whynot::selftest
