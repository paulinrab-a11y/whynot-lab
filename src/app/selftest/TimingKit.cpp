// Autoteste do TimingKit.h (12/12): a razão medida com as duas cargas intercaladas aguenta a máquina ocupada.
// Duas contas de tamanho conhecido (uma com o dobro de voltas da outra) são medidas com todos os núcleos ocupados por
// threads que giram à toa; a razão tem que dar perto de 2, como com a máquina parada.

#include "SelfTestKit.h"
#include "TimingKit.h"
#include "ExportWait.h"
#include "CpuClock.h"

#include <atomic>
#include <thread>

namespace whynot::selftest
{

namespace
{
    volatile int loopScale = 1;   // volatile: o compilador não pode fazer a conta uma vez só nem jogá-la fora

    double busyWork (int loops)
    {
        double x = 0.0;
        const int n = loops * loopScale;

        for (int i = 0; i < n; ++i)
            x += std::sqrt ((double) i + x * 1.0e-9);

        return x;
    }
}

void runTimingKitSelfTest (SelfTestContext& ctx)
{
    auto& rep = ctx.rep;
    rep.section ("Medidas de tempo sob carga (12/12)"_t);

    volatile double sink = 0.0;
    double others = 0.0;   // o pior pedaço da máquina tomado por outros processos (não as nossas threads) numa medida

    const auto measure = [&]
    {
        const auto wall0 = juce::Time::getMillisecondCounterHiRes();
        const auto cpu0 = processCpuMs();
        const auto busy0 = machineBusyMs();
        const auto r = medianRatio (9, [&] (int) { sink = sink + busyWork (400000); }, [&] (int) { sink = sink + busyWork (200000); });
        const auto wall = juce::Time::getMillisecondCounterHiRes() - wall0;
        others = std::max (others, (machineBusyMs() - busy0 - (processCpuMs() - cpu0)) / std::max (1.0, wall * juce::SystemStats::getNumCpus()));
        return r;
    };

    const auto calm = measure();

    std::atomic<bool> stop { false };
    std::vector<std::thread> hogs;

    for (unsigned i = 0; i < std::max (2u, std::thread::hardware_concurrency()); ++i)
        hogs.emplace_back ([&stop] { volatile double y = 0.0; while (! stop.load (std::memory_order_relaxed)) y = y + busyWork (1000); });

    const auto loaded = measure();
    stop = true;

    for (auto& t : hogs)
        t.join();

    // (25/12) Esta é a conferência da própria medida, não do app. Com todos os núcleos tomados pelas nossas threads, um
    // processo de fora acima de 10% da máquina disputa núcleo e cache com um lado só da conta, e a razão sai da folga
    // de 20% em volta de 2 (1,56 no Mac do CI): aí a linha só informa, com o quanto a máquina estava tomada.
    const bool ratioOk = calm.ratio > 1.6 && calm.ratio < 2.5 && loaded.ratio > 1.6 && loaded.ratio < 2.5;
    const auto ratioText = "o dobro de conta dá o dobro do tempo, medido intercalado: "_t + juce::String (calm.ratio, 2) + " com a máquina parada e "
                           + juce::String (loaded.ratio, 2) + " com todos os núcleos ocupados (a conta menor: " + juce::String (calm.b, 2) + " ms parada, "
                           + juce::String (loaded.b, 2) + " ms ocupada; outros processos até " + juce::String (juce::roundToInt (100.0 * others)) + "% da máquina)";

    if (ratioOk || others <= 0.10)
        rep.check (ratioOk, ratioText);
    else
        rep.lines.add ("  aviso (outros processos acima de 10% da máquina, não conta como falha): "_t + ratioText);

    // (30/12) a thread que perde a vez no meio de um lado (como com o app do DJ aberto): 20 ms fora da CPU num lado só
    // não mudam a razão, que conta o trabalho da thread, não o relógio
    {
        const auto preempted = medianRatio (5, [&] (int) { sink = sink + busyWork (200000); juce::Thread::sleep (20); },
                                               [&] (int) { sink = sink + busyWork (200000); });
        rep.check (preempted.ratio > 0.8 && preempted.ratio < 1.25 && preempted.best > 0.8 && preempted.best < 1.25,
                   "a mesma conta com 20 ms de espera fora da CPU num lado só dá razão "_t + juce::String (preempted.ratio, 2)
                       + " (a dos menores " + juce::String (preempted.best, 2) + "; no relógio seria "
                       + juce::String (preempted.a / std::max (preempted.b, 1.0e-6), 1) + ")");
    }

    // o prazo da exportação (ExportWait.h): com um prazo minúsculo, ela é cancelada e o relatório diz onde parou
    {
        auto& app = ctx.app;
        app.run ("project.new");
        app.run ("pattern.add");
        app.run ("playlist.addItem", args ({ { "track", 1 }, { "start", 0 }, { "length", 8 }, { "unit", "bars" } }));
        const auto file = ctx.work.getChildFile ("prazo.wav");
        const auto started = app.run ("project.exportWav", args ({ { "path", file.getFullPathName() }, { "background", true } }));
        const auto st = started.ok ? waitBackgroundExport (app, 0.001) : juce::var();
        const auto report = exportReport (st);
        const auto after = app.run ("export.status").value;
        const auto again = app.run ("project.exportWav", args ({ { "path", file.getFullPathName() }, { "background", true } }));
        const auto st2 = again.ok ? waitBackgroundExport (app, 60.0) : juce::var();
        rep.check (started.ok && (bool) st["timedOut"] && report.contains ("prazo estourado") && (bool) after["finished"] && again.ok
                       && (bool) st2["ok"] && exportReport (st2).isEmpty(),
                   "prazo minúsculo: a exportação é cancelada e a checagem diz"_t + report + "; a seguinte começa e termina bem"
                       + exportReport (st2));
    }
}

} // namespace whynot::selftest
