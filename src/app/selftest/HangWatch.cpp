// O vigia do autoteste (30/12, leva 32). Ver SelfTestKit.h.

#include "SelfTestKit.h"
#include "../CrashReport.h"

#include <cstdlib>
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
        startThread();
    }

    ~Impl() override   { stopThread (5000); }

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

            // o registro numa thread à parte, com prazo: se a principal parou segurando uma trava do Windows, o
            // minidump pode empacar também, e o vigia não pode travar junto
            std::filesystem::path written;
            juce::WaitableEvent done;
            std::thread ([&] { written = CrashReport::writeHangReport (mainThread); done.signal(); }).detach();
            const bool finished = done.wait (60000);

            // (31/12) os nomes das funções pelo PDB, com a thread principal já solta da suspensão
            if (finished && ! written.empty())
                CrashReport::addFunctionNames (written);

            report.appendText ("  FALHOU: TRAVOU: " + juce::String (juce::roundToInt (limit.inMinutes())) + " min sem linha nova"
                                   + " (a linha de cima é a última que passou). "
                                   + (finished && ! written.empty() ? "Pilha da thread principal e minidump: "
                                                                          + juce::String (written.u8string().c_str())
                                                                    : juce::String ("O registro da thread principal não foi gravado."))
                                   + juce::newLine);
            std::_Exit (1);   // a thread principal está parada: sem destrutores
        }
    }

    const juce::File report;
    const juce::RelativeTime limit;
    const unsigned long mainThread;
};

HangWatch::HangWatch (const juce::File& report, juce::RelativeTime limit)
    : impl (std::make_unique<Impl> (report, limit))
{}

HangWatch::~HangWatch() = default;

} // namespace whynot::selftest
