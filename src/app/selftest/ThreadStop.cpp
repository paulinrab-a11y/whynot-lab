// Autoteste de parar threads sem matar (23/12, leva 50b). O juce::Thread::stopThread com prazo chama TerminateThread
// quando o prazo acaba; uma thread morta no meio do loader deixa o loader lock preso, e o próximo join trava o app (o
// autoteste travou assim na exportação: as threads do player do render nunca nasceram). Com a máquina cheia, uma thread
// que só está saindo passa do prazo: aqui ela é simulada por uma que leva 300 ms para sair, contra um prazo de 50 ms.

#include "SelfTestKit.h"
#include "../../common/StopThread.h"
#include "../../ui/Playlist.h"
#include "../../ui/SampleBrowser.h"

#include <thread>

namespace whynot::selftest
{

namespace
{
    /** Guarda o que passa pelo juce::Logger enquanto existe (o "!! killing thread by force !!" do JUCE sai por ele). */
    struct CaptureLog final : juce::Logger
    {
        CaptureLog() : previous (juce::Logger::getCurrentLogger())   { juce::Logger::setCurrentLogger (this); }
        ~CaptureLog() override                                         { juce::Logger::setCurrentLogger (previous); }

        void logMessage (const juce::String& message) override
        {
            const juce::ScopedLock sl (lock);
            lines.add (message);
        }

        int count (const juce::String& text) const
        {
            const juce::ScopedLock sl (lock);
            int n = 0;

            for (auto& line : lines)
                n += line.contains (text) ? 1 : 0;

            return n;
        }

        juce::Logger* previous;
        juce::CriticalSection lock;
        juce::StringArray lines;
    };

    /** Uma thread que demora a sair, como uma thread comum com a máquina cheia (ou no meio do loader). */
    struct SlowExit final : juce::Thread
    {
        SlowExit() : juce::Thread ("WHYNOT teste: saída lenta") {}

        void run() override
        {
            started = true;

            while (! threadShouldExit())
                wait (5);

            juce::Thread::sleep (300);   // não confere o pedido de saída: a thread está ocupada saindo
            finished = true;
        }

        std::atomic<bool> started { false }, finished { false };
    };

    /** Uma thread nova nasce e termina em até 5 s? Com o loader lock preso, ela nunca chega a rodar. */
    bool newThreadRuns()
    {
        auto done = std::make_shared<std::atomic<bool>> (false);
        std::thread t ([done] { *done = true; });

        for (const auto until = juce::Time::getMillisecondCounter() + 5000; ! *done && juce::Time::getMillisecondCounter() < until;)
            juce::Thread::sleep (5);

        if (! *done)
        {
            t.detach();   // não trava o autoteste junto
            return false;
        }

        t.join();
        return true;
    }
}

void runThreadStopSelfTest (SelfTestContext& ctx)
{
    auto& rep = ctx.rep;
    auto& app = ctx.app;

    rep.section ("Parar threads sem matar (loader lock, 23/12, levas 50b, 50c e 52)"_t);

    CaptureLog log;

    {
        SlowExit slow;
        slow.startThread();

        for (const auto until = juce::Time::getMillisecondCounter() + 5000; ! slow.started && juce::Time::getMillisecondCounter() < until;)
            juce::Thread::sleep (2);

        const auto t0 = juce::Time::getMillisecondCounter();
        whynot::stopThreadWithoutKilling (slow, 50);
        const auto waited = juce::Time::getMillisecondCounter() - t0;

        rep.check (slow.finished && ! slow.isThreadRunning() && log.count ("killing thread by force") == 0,
                   "a thread que leva 300 ms para sair, com prazo de 50 ms: termina sozinha, sem TerminateThread (esperou "_t
                       + juce::String (waited) + " ms)");
        rep.check (log.count ("demora a sair") == 1, "e o log avisa que ela passou do prazo"_t);
    }

    rep.check (newThreadRuns(), "depois disso, uma thread nova nasce e termina (o loader está livre)"_t);

    // O navegador de sons aberto e fechado em seguida: o indexador nasce no construtor e é parado logo depois,
    // o caso em que uma thread recém-criada ainda está no loader quando o prazo acaba.
    for (int i = 0; i < 8; ++i)
    {
        SampleBrowser browser (app);
        browser.setIndexForTest ({});
    }

    rep.check (log.count ("killing thread by force") == 0 && newThreadRuns(),
               "abrir e fechar o navegador de sons 8 vezes: nenhuma thread morta à força, e threads novas seguem nascendo"_t);

    // A grade da playlist fechada com a thread das miniaturas ocupada (leva 52). Na rodada 3 da 50c, o JUCE matou
    // threads 6 vezes, todas ao fechar seções da playlist: a thread do AudioThumbnailCache tem prioridade baixa e,
    // com a máquina cheia, passa dos 2 s do ~TimeSliceThread. Aqui ela é simulada por uma miniatura que leva 2,5 s.
    {
        struct SlowThumb final : juce::TimeSliceClient
        {
            int useTimeSlice() override
            {
                started = true;
                juce::Thread::sleep (2500);   // não confere o pedido de saída, como uma leitura de arquivo
                finished = true;
                return -1;
            }

            std::atomic<bool> started { false }, finished { false };
        };

        SlowThumb slowThumb;
        const auto killsBefore = log.count ("killing thread by force");
        const auto t0 = juce::Time::getMillisecondCounter();

        {
            PlaylistGrid grid (app);
            grid.thumbThreadForTest().addTimeSliceClient (&slowThumb);

            for (const auto until = juce::Time::getMillisecondCounter() + 5000; ! slowThumb.started && juce::Time::getMillisecondCounter() < until;)
                juce::Thread::sleep (2);
        }

        rep.check (slowThumb.started && slowThumb.finished && log.count ("killing thread by force") == killsBefore,
                   "fechar a playlist com uma miniatura de 2,5 s na thread: ela termina, sem TerminateThread (fechou em "_t
                       + juce::String (juce::Time::getMillisecondCounter() - t0) + " ms)");
    }

    rep.check (newThreadRuns(), "e threads novas seguem nascendo"_t);

    // O ~juce::ThreadPool espera 5 s pelos trabalhos e mata a thread 500 ms depois (leva 50c). Um trabalho que leva
    // 7 s sem conferir o pedido de parar (uma decodificação num HD dormindo, por exemplo) passa desse prazo.
    {
        auto started = std::make_shared<std::atomic<bool>> (false);
        auto finished = std::make_shared<std::atomic<bool>> (false);
        const auto t0 = juce::Time::getMillisecondCounter();

        {
            juce::ThreadPool pool (juce::ThreadPoolOptions().withThreadName ("WHYNOT teste: pool").withNumberOfThreads (1));
            pool.addJob ([started, finished]
            {
                *started = true;
                juce::Thread::sleep (7000);
                *finished = true;
            });

            while (! *started)
                juce::Thread::sleep (2);

            pool.removeAllJobs (true, 50);
            whynot::stopPoolWithoutKilling (pool, 50);
        }

        rep.check (*finished && log.count ("killing thread by force") == 0 && log.count ("pool demora a sair") == 1,
                   "um pool com um trabalho de 7 s que ignora o pedido de parar: o pool espera o trabalho, sem TerminateThread ("_t
                       + juce::String (juce::Time::getMillisecondCounter() - t0) + " ms)");
        rep.check (newThreadRuns(), "e threads novas seguem nascendo depois do pool"_t);
    }
}

} // namespace whynot::selftest
