#pragma once

#include <JuceHeader.h>

namespace whynot
{

/** Para uma juce::Thread sem matá-la (23/12, leva 50b).

    O juce::Thread::stopThread (prazo) chama TerminateThread quando o prazo acaba. No Windows, uma thread morta no meio
    do loader (nascendo, saindo ou carregando uma DLL) deixa o loader lock preso para sempre: daí nenhuma thread nova
    consegue começar nem terminar, e o próximo join trava o app. Foi o que travou o autoteste na exportação (o dump de
    23/12: as 15 threads do player do render presas em LdrInitializeThunk, e "!! killing thread by force !!" na pilha
    da thread de mensagens). Com a máquina cheia, uma thread que só está saindo passa fácil de 1 a 5 s.

    Aqui o prazo só decide quando avisar no log; a espera continua até a thread sair. Uma thread presa de verdade vira
    uma travada com a pilha certa (o vigia registra), em vez de um lock órfão que trava outra coisa minutos depois. */
inline void stopThreadWithoutKilling (juce::Thread& thread, int warnAfterMs)
{
    thread.signalThreadShouldExit();
    thread.notify();

    if (! thread.waitForThreadToExit (warnAfterMs))
    {
        juce::Logger::writeToLog ("A thread \"" + thread.getThreadName() + "\" demora a sair: esperando, sem matar");
        thread.waitForThreadToExit (-1);
    }
}

} // namespace whynot
