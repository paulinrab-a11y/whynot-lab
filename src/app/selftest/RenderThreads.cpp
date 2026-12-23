// Autoteste (23/12, leva 50): o render offline não cria threads de trabalho no player do Tracktion.
// O destrutor do player multithread (~LockFreeMultiThreadedNodePlayer, chamado pelo ~NodeRenderContext com
// callBlocking) espera as threads dele na thread de mensagem; com a máquina cheia, esse join ficou preso para sempre
// (queda 20261223-015937, exportar WAV no autoteste da voz). Render numa thread só: não há quem esperar.
// Mede o pico de threads do processo durante o render, com todos os núcleos ocupados por threads que giram à toa.

#include "SelfTestKit.h"
#include "ProcessThreads.h"

#include <atomic>
#include <thread>

namespace whynot::selftest
{

void runRenderThreadsSelfTest (SelfTestContext& ctx)
{
    auto& rep = ctx.rep;
    auto& app = ctx.app;
    auto& model = ctx.model;

    rep.section ("Render offline sob carga: sem threads de trabalho para esperar no fim (23/12, leva 50)"_t);

    app.run ("project.new");
    setGrid (app, channelId (model.get(), "Kick"), "x...x...x...x...x...x...x...x...x...x...x...x...x...x...x...x...");
    setGrid (app, channelId (model.get(), "Hat"), "..x...x...x...x...x...x...x...x...x...x...x...x...x...x...x...x.");

    // a máquina cheia: um girador por núcleo, como as outras sessões compilando
    std::atomic<bool> stop { false };
    std::vector<std::thread> load;

    for (int i = 0; i < juce::SystemStats::getNumCpus(); ++i)
        load.emplace_back ([&stop]
                           {
                               volatile double x = 0.0;

                               while (! stop.load (std::memory_order_relaxed))
                                   x = x + 1.0;
                           });

    // o pico de threads, medido por fora da thread de mensagem (que fica presa no render)
    // a linha de base é contada aqui, já com os giradores; o medidor roda acima deles para não passar fome
    const int before = processThreadCount() + 1;   // + o próprio medidor
    std::atomic<int> peak { before };
    std::atomic<bool> sampling { true };
    std::thread sampler ([&]
                         {
                             raiseThisThreadPriority();

                             while (sampling.load())
                             {
                                 peak = std::max (peak.load(), processThreadCount());
                                 std::this_thread::sleep_for (std::chrono::microseconds (500));
                             }
                         });

    constexpr int rounds = 5;
    int rendered = 0;

    for (int i = 0; i < rounds; ++i)
    {
        juce::AudioBuffer<float> mix;
        double rate = 0.0;
        rendered += app.renderMix (model.get(), false, mix, rate) && mix.getNumSamples() > 0 ? 1 : 0;
    }

    sampling = false;
    sampler.join();
    stop = true;

    for (auto& t : load)
        t.join();

    const int extra = peak.load() - before;
    const int pool = juce::SystemStats::getNumCpus() - 1;   // as threads de trabalho que o Tracktion criaria

    rep.check (rendered == rounds, "com a máquina cheia, "_t + juce::String (rounds) + " renders seguidos terminam ("
                                       + juce::String (rendered) + " de " + juce::String (rounds) + ")");

    if (before <= 1 || pool < 3)
        rep.check (true, "sem como contar as threads aqui (núcleos: "_t + juce::String (pool + 1) + ")");
    else
        rep.check (extra < pool, "o render não cria as threads de trabalho do player ("_t + juce::String (extra)
                                     + " threads a mais no pico; o player multithread criaria " + juce::String (pool) + ")");
}

} // namespace whynot::selftest
