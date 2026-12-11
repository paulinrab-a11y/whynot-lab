// Plugins VST3 quebrados de propósito, só para testar o scan isolado da WHYNOT LAB.
// Não são plugins de verdade: exportam as funções que um host VST3 chama ao abrir o arquivo
// e falham nelas. WHYNOT_BROKEN_HANG = trava para sempre; senão, derruba o processo.

#include <chrono>
#include <thread>

#if defined (_WIN32)
 #define WHYNOT_EXPORT extern "C" __declspec (dllexport)
#else
 #define WHYNOT_EXPORT extern "C" __attribute__ ((visibility ("default")))
#endif

WHYNOT_EXPORT bool InitDll()   { return true; }
WHYNOT_EXPORT bool ExitDll()   { return true; }
WHYNOT_EXPORT bool bundleEntry (void*)   { return true; }   // nomes que o host chama no Mac
WHYNOT_EXPORT bool bundleExit()          { return true; }

WHYNOT_EXPORT void* GetPluginFactory()
{
#if WHYNOT_BROKEN_HANG
    for (;;)
        std::this_thread::sleep_for (std::chrono::seconds (1));   // nunca responde: o scan tem que desistir por tempo
#else
    volatile int* nowhere = nullptr;
    *nowhere = 42;      // acesso inválido: derruba quem tentar ler o plugin
    return nullptr;
#endif
}
