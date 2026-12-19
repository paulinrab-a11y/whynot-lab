// O vigia do autoteste (30/12, leva 32). Ver SelfTestKit.h.

#include "SelfTestKit.h"
#include "../CrashReport.h"

#include <atomic>
#include <filesystem>
#include <thread>

namespace whynot::selftest
{

struct HangWatch::Impl : juce::Thread
{
    Impl (const juce::File& r, juce::RelativeTime l)
        : juce::Thread ("vigia do autoteste"), report (r), limit (l),
          mainThread ((unsigned long) (juce::pointer_sized_int) juce::Thread::getCurrentThreadId())
    {
        // (31/12) a thread do registro nasce agora, com o processo são: criar uma thread na hora da travada precisa
        // do loader lock (o aviso às DLLs), e a principal parada pode estar segurando ele (na leva 36, nem começou)
        writer = std::thread ([this]
        {
            go.wait();

            if (! stopping)
                written = CrashReport::writeHangReport (mainThread);

            done.signal();
        });

        startThread();
    }

    ~Impl() override
    {
        stopThread (5000);
        stopping = true;
        go.signal();
        writer.join();
    }

    void run() override
    {
        const auto started = juce::Time::getCurrentTime();

        while (! threadShouldExit())
        {
            wait (1000);

            // o relatório é regravado a cada linha (Report::flush): a data dele é a hora da última linha
            const auto last = juce::jmax (started, report.getLastModificationTime());

            if (threadShouldExit() || juce::Time::getCurrentTime() - last < limit)
                continue;

            // o registro na thread de cima, com prazo, para o vigia nunca travar junto. (31/12) Quem grava é o vigia
            // de quedas, de fora do processo, com os nomes das funções: aqui nada precisa do loader lock nem do heap
            // enquanto a principal está parada (na leva 36 o registro de dentro empacou e o processo nem saiu).
            go.signal();
            const bool finished = done.wait (120000);

            report.appendText ("  FALHOU: TRAVOU: " + juce::String (juce::roundToInt (limit.inMinutes())) + " min sem linha nova"
                                   + " (a linha de cima é a última que passou). "
                                   + (finished && ! written.empty() ? "Pilha da thread principal e minidump: "
                                                                          + juce::String (written.u8string().c_str())
                                                                    : juce::String ("O registro da thread principal não foi gravado."))
                                   + juce::newLine);
            CrashReport::endNow (1);   // a thread principal está parada: sem destrutores e sem o loader lock
        }
    }

    const juce::File report;
    const juce::RelativeTime limit;
    const unsigned long mainThread;

    juce::WaitableEvent go, done;
    std::atomic<bool> stopping { false };
    std::filesystem::path written;
    std::thread writer;
};

HangWatch::HangWatch (const juce::File& report, juce::RelativeTime limit)
    : impl (std::make_unique<Impl> (report, limit))
{}

HangWatch::~HangWatch() = default;

} // namespace whynot::selftest
