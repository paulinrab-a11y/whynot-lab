// Fluidez (25/12): o tempo que a thread da tela gasta no trabalho do app que volta do fundo: a entrega do
// inBackground (o comando de novo ou o lote do kit, o passo de desfazer, o projetor, o aviso, selecionar) e o
// sample que chega do cache. O autoteste soma isso por volta da fila de mensagens: a régua dos 50 ms vale para o
// que é nosso, e não para a máquina do CI (que sozinha, sem trabalho, já para 80-100 ms no Mac).
#pragma once

#include <JuceHeader.h>
#include <utility>

namespace whynot::screenwork
{
/** O que se acumulou desde o último take() (ms). Só a thread da tela escreve e lê. */
inline double& pending() noexcept
{
    static double ms = 0.0;
    return ms;
}

inline void add (double ms) noexcept   { pending() += ms; }
inline double take() noexcept          { return std::exchange (pending(), 0.0); }

/** Soma à régua o tempo deste bloco. */
struct Scope
{
    const double t0 = juce::Time::getMillisecondCounterHiRes();
    ~Scope()   { add (juce::Time::getMillisecondCounterHiRes() - t0); }
};
} // namespace whynot::screenwork
