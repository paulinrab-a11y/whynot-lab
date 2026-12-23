#pragma once

#include <JuceHeader.h>

#include <condition_variable>
#include <memory>
#include <mutex>
#include <vector>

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

/** Para as threads de um juce::ThreadPool sem matá-las (23/12, leva 50c). O ~ThreadPool espera 5 s pelos trabalhos e
    depois dá 500 ms a cada thread antes de chamar o TerminateThread: o mesmo risco do loader lock do stopThread acima.
    Aqui cada thread do pool pega um trabalho que pede a saída dela; depois a gente espera cada uma sair, sem prazo.
    Chame antes de destruir o pool, com os trabalhos já cancelados (removeAllJobs): o destrutor acha as threads paradas. */
inline void stopPoolWithoutKilling (juce::ThreadPool& pool, int warnAfterMs)
{
    struct Gate
    {
        std::mutex m;
        std::condition_variable cv;
        std::vector<juce::Thread*> threads;
    };

    auto gate = std::make_shared<Gate>();
    const auto n = (size_t) pool.getNumThreads();

    // cada trabalho segura a thread dele até todas chegarem: assim nenhuma thread pega dois
    for (size_t i = 0; i < n; ++i)
        pool.addJob ([gate, n]
        {
            std::unique_lock l (gate->m);
            auto* self = juce::Thread::getCurrentThread();
            self->signalThreadShouldExit();   // o laço do pool sai depois deste trabalho
            gate->threads.push_back (self);
            gate->cv.notify_all();
            gate->cv.wait (l, [&] { return gate->threads.size() >= n; });
        });

    {
        std::unique_lock l (gate->m);

        if (! gate->cv.wait_for (l, std::chrono::milliseconds (warnAfterMs), [&] { return gate->threads.size() >= n; }))
        {
            juce::Logger::writeToLog ("Um trabalho do pool demora a sair: esperando, sem matar");
            gate->cv.wait (l, [&] { return gate->threads.size() >= n; });
        }
    }

    for (auto* t : gate->threads)
        t->waitForThreadToExit (-1);
}

} // namespace whynot
