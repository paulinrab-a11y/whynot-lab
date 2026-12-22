// Autoteste (leva 46): a agulha na posição que se ouve. Queixa de um usuário real (vídeo do Paulo): "a setinha que
// acompanha o tempo [...] tá muito travada e não tá acompanhando direito". A posição do transporte do Tracktion só
// muda num timer de 50 Hz (no Windows chega de 16 em 16 ou de 31 em 31 ms) e é a do bloco que está sendo calculado,
// que só sai da placa depois da latência de saída. A medida: a placa e o timer simulados, quadros de 60 Hz, e o
// quanto a agulha fica longe do som (antes e agora). Com a placa aberta, mede também ao vivo de quanto em quanto
// tempo cada posição muda.

#include "SelfTestKit.h"
#include "../../ui/Fluid.h"

namespace whynot::selftest
{

void runPlayheadHeardSelfTest (SelfTestContext& ctx)
{
    auto& rep = ctx.rep;
    auto& app = ctx.app;

    rep.section ("Agulha: a posição que se ouve (leva 46)"_t);

    // 140 BPM; blocos de 480 amostras a 48 kHz (10 ms) que chegam com até 1,5 ms de folga; 30 ms de latência de saída;
    // o timer do transporte chega em 15,6 ou 31,3 ms; quadros de 60 Hz com até 2 ms de atraso
    const double tps = 140.0 / 60.0 * ticksPerBeat, block = 480.0 / 48000.0, latency = 0.030;
    juce::Random rng (46);
    std::vector<double> callbackAt;

    for (int k = 0; k < 400; ++k)
        callbackAt.push_back (k * block + rng.nextDouble() * 0.0015);

    auto audibleAt = [&] (double t)   // a posição do último bloco que o áudio pegou até t
    {
        int k = 0;

        while (k + 1 < (int) callbackAt.size() && callbackAt[(size_t) k + 1] <= t)
            ++k;

        return callbackAt.front() <= t ? k * block : 0.0;
    };

    fluid::PlayheadSmoother oldSmoother, newSmoother;
    fluid::HeardClock clock;
    double timerAt = 0.0, cached = 0.0, t = 0.2, oldPrev = -1.0, newPrev = -1.0, prevT = t;
    double oldErr = 0.0, newErr = 0.0, oldJump = 0.0, newJump = 0.0;

    for (int frame = 0; frame < 180; ++frame)
    {
        const double dt = 1.0 / 60.0 + rng.nextDouble() * 0.002;
        t += dt;

        while (timerAt + 0.0313 <= t)   // o timer de 50 Hz do transporte
        {
            timerAt += rng.nextBool() ? 0.0156 : 0.0313;
            cached = audibleAt (timerAt);
        }

        const double heard = (t - latency) * tps;   // o que sai da placa agora
        const double oldShown = oldSmoother.update (cached * tps, dt, tps);
        const double newShown = newSmoother.update (clock.update (audibleAt (t), t, latency) * tps, dt, tps);

        if (frame > 30)
        {
            oldErr = juce::jmax (oldErr, std::abs (oldShown - heard) / tps * 1000.0);
            newErr = juce::jmax (newErr, std::abs (newShown - heard) / tps * 1000.0);
            const double ideal = (t - prevT) * tps;
            oldJump = juce::jmax (oldJump, std::abs ((oldShown - oldPrev) - ideal));
            newJump = juce::jmax (newJump, std::abs ((newShown - newPrev) - ideal));
        }

        oldPrev = oldShown;
        newPrev = newShown;
        prevT = t;
    }

    rep.check (newErr < 4.0 && newJump < 5.0, "a agulha fica a "_t + juce::String (newErr, 1) + " ms do som, no máximo (antes: " + juce::String (oldErr, 1)
                                 + " ms, à frente); o maior tranco num quadro de 60 Hz: " + juce::String (newJump, 1) + " ticks (antes "
                                 + juce::String (oldJump, 1) + ")");

    // ao vivo, com a placa aberta: de quanto em quanto tempo cada posição muda
    if (app.getEngine().getDeviceManager().deviceManager.getCurrentAudioDevice() != nullptr)
    {
        app.run ("project.new");
        app.run ("transport.play");
        double lastOld = -1.0, lastNew = -1.0, oldSince = 0.0, newSince = 0.0, oldStill = 0.0, newStill = 0.0;
        const double start = juce::Time::getMillisecondCounterHiRes();

        while (juce::Time::getMillisecondCounterHiRes() - start < 1500.0)
        {
            juce::MessageManager::getInstance()->runDispatchLoopUntil (1);
            const double now = juce::Time::getMillisecondCounterHiRes();

            if (now - start < 300.0)   // a partida
            {
                oldSince = newSince = now;
                continue;
            }

            const double oldPos = app.positionInSteps(), newPos = app.audibleSeconds();

            if (oldPos != lastOld) { oldStill = juce::jmax (oldStill, now - oldSince); oldSince = now; lastOld = oldPos; }
            if (newPos != lastNew) { newStill = juce::jmax (newStill, now - newSince); newSince = now; lastNew = newPos; }
        }

        const bool moved = app.isPlaying() && lastNew > 0.0;
        app.run ("transport.stop");
        rep.check (moved && newStill < 30.0, "ao vivo, a posição do bloco de áudio muda a cada "_t + juce::String (newStill, 1)
                                                 + " ms no máximo (a do transporte: " + juce::String (oldStill, 1) + " ms); latência de saída "
                                                 + juce::String (app.outputLatencySeconds() * 1000.0, 1) + " ms");
    }
}

} // namespace whynot::selftest
