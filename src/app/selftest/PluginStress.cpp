// Autoteste (24/12, noite rumo à 1.0): o VST3 que se comporta mal não pode derrubar o app, travar a tela por mais
// de 50 ms nem perder o projeto. O WHYNOT Teste Ganho faz o papel do plugin ruim por variáveis de ambiente lidas
// ao abrir (GainPlugin.cpp): WNL_TESTE_NAN=1 devolve NaN e ±infinito, WNL_TESTE_ABRIR_MS demora para abrir. Queda e trava
// estão em Isolated.cpp; a latência que muda, em IsolatedLatencyChange.cpp (no próprio app o Tracktion já ouve).

#include "SelfTestKit.h"
#include "../../plugins/IsolatedPlugin.h"

#include <cstdlib>
#include <optional>

namespace whynot::selftest
{

namespace
{
    void setTestEnv (const char* name, const char* value)   // value nullptr: apaga
    {
       #if JUCE_WINDOWS
        _putenv_s (name, value != nullptr ? value : "");   // o JUCE lê pelo Win32, que o _putenv_s também muda
       #else
        if (value != nullptr) setenv (name, value, 1); else unsetenv (name);
       #endif
    }

    bool finite (const Audio& a)
    {
        for (int c = 0; c < a.buffer.getNumChannels(); ++c)
            for (int i = 0; i < a.buffer.getNumSamples(); ++i)
                if (! std::isfinite (a.buffer.getSample (c, i)))
                    return false;

        return true;
    }

    void pumpUntil (std::function<bool()> done, double maxMs)
    {
        const double t0 = juce::Time::getMillisecondCounterHiRes();

        while (! done() && juce::Time::getMillisecondCounterHiRes() - t0 < maxMs)
            juce::MessageManager::getInstance()->runDispatchLoopUntil (20);
    }
}

void runPluginStressSelfTest (SelfTestContext& ctx)
{
    auto& rep = ctx.rep;
    auto& app = ctx.app;
    auto& model = ctx.model;

    rep.section ("Plugin VST3 que se comporta mal (24/12)"_t);

    juce::String gainId;
    std::optional<juce::PluginDescription> gain;

    for (auto& d : app.knownPlugins())
        if (d.name == "WHYNOT Teste Ganho")
        {
            gain = d;
            gainId = d.createIdentifierString();
        }

    rep.check (gain.has_value(), "o WHYNOT Teste Ganho está na lista de plugins"_t);

    if (! gain.has_value() || ! ctx.demoProject.existsAsFile())
        return;

    //--------------------------------------------------------------------------
    // 1. NaN e infinito no próprio app: um efeito numa trilha devolve os dois. O Tracktion zera o NaN depois de cada
    //    plugin, o infinito não: ele somava no master e a mixagem inteira ficava muda (o master limpa virando zero).
    //    Agora a trilha dele fica muda e o resto toca.
    app.run ("project.open", args ({ { "path", ctx.demoProject.getFullPathName() } }));

    juce::String bell;

    for (auto& m : model.get().mixer)
        if (m.name == "Bell")
            bell = m.id;

    auto render = [&] (const juce::String& name)
    {
        const auto f = ctx.work.getChildFile ("estresse_" + name + ".wav");
        app.run ("project.exportWav", args ({ { "path", f.getFullPathName() }, { "loops", 1 }, { "what", "pattern" } }));
        return readWav (f);
    };

    app.run ("mixer.setMute", args ({ { "track", bell }, { "on", true } }));
    const auto without = render ("sem_bell");
    app.run ("mixer.setMute", args ({ { "track", bell }, { "on", false } }));

    setTestEnv ("WNL_TESTE_NAN", "1");
    const auto added = app.run ("mixer.addPluginInsert", args ({ { "track", bell }, { "plugin", gainId } }));
    setTestEnv ("WNL_TESTE_NAN", nullptr);

    const auto withNan = render ("nan");
    const float refDb = without.valid ? peakDb (without) : -200.0f, nanDb = withNan.valid ? peakDb (withNan) : -200.0f;
    rep.check (added.ok && withNan.valid && finite (withNan) && refDb > -60.0f && nanDb > refDb - 3.0f,
               "um VST3 que devolve NaN e infinito na trilha Bell: o export sai limpo e o resto da mixagem toca (pico "_t
                   + juce::String (nanDb, 1) + " dB; sem o Bell " + juce::String (refDb, 1) + " dB)"
                   + (added.ok ? juce::String() : ": " + added.error));

    const auto file = ctx.work.getChildFile ("estresse_nan.wnl");
    const auto saved = app.run ("project.save", args ({ { "path", file.getFullPathName() } }));
    rep.check (saved.ok && file.existsAsFile(), "com o plugin devolvendo NaN o projeto salva"_t);

    if (added.ok)
        app.run ("mixer.removeInsert", args ({ { "track", bell }, { "insert", added.value["insert"].toString() } }));

   #if JUCE_WINDOWS
    //--------------------------------------------------------------------------
    // 2. NaN no plugin isolado: a procuradora não repassa o NaN do processo filho.
    {
        setTestEnv ("WNL_TESTE_NAN", "1");   // o filho herda o ambiente ao abrir
        juce::String error;
        auto iso = IsolatedPluginInstance::create (*gain, 48000.0, 512, error);
        setTestEnv ("WNL_TESTE_NAN", nullptr);
        rep.check (iso != nullptr, "o Ganho com NaN abre isolado"_t + (error.isNotEmpty() ? ": " + error : juce::String()));

        if (iso != nullptr)
        {
            iso->prepareToPlay (48000.0, 512);
            iso->setNonRealtime (true);   // espera o filho a cada bloco: a saída é a dele
            juce::AudioBuffer<float> b (2, 512);
            juce::MidiBuffer midi;
            bool clean = true;

            for (int k = 0; k < 8; ++k)
            {
                for (int i = 0; i < 512; ++i)
                    b.setSample (0, i, 0.5f), b.setSample (1, i, 0.5f);

                iso->processBlock (b, midi);

                for (int ch = 0; ch < 2; ++ch)
                    for (int i = 0; i < 512; ++i)
                        clean = clean && std::isfinite (b.getSample (ch, i));
            }

            rep.check (clean && iso->health() == IsolatedPluginInstance::Health::running,
                       "o plugin isolado devolve NaN e infinito: a procuradora entrega silêncio no lugar, e o plugin segue rodando"_t);
        }
    }

    //--------------------------------------------------------------------------
    // 3. Abrir devagar (3 s) isolado, pelo projeto: a tela não pode esperar o plugin. Referência: o mesmo efeito
    //    no próprio app, que abre na hora; a diferença tem de ficar abaixo de 50 ms.
    {
        app.run ("project.new");
        const auto track = app.run ("mixer.addTrack", args ({ { "name", "Lento" } })).value["track"].toString();

        double t0 = juce::Time::getMillisecondCounterHiRes();
        const auto fast = app.run ("mixer.addPluginInsert", args ({ { "track", track }, { "plugin", gainId } }));
        const double fastMs = juce::Time::getMillisecondCounterHiRes() - t0;

        app.run ("plugins.setIsolated", args ({ { "plugin", gainId }, { "isolated", true } }));
        setTestEnv ("WNL_TESTE_ABRIR_MS", "3000");
        t0 = juce::Time::getMillisecondCounterHiRes();
        const auto slow = app.run ("mixer.addPluginInsert", args ({ { "track", track }, { "plugin", gainId } }));
        const double slowMs = juce::Time::getMillisecondCounterHiRes() - t0;
        setTestEnv ("WNL_TESTE_ABRIR_MS", nullptr);

        rep.check (fast.ok && slow.ok && slowMs - fastMs < 50.0,
                   "um plugin isolado que leva 3 s para abrir não trava a tela: "_t + juce::String (slowMs, 0) + " ms no comando (o mesmo efeito no app: "
                       + juce::String (fastMs, 0) + " ms)" + (slow.ok ? juce::String() : ": " + slow.error));

        const auto file2 = ctx.work.getChildFile ("estresse_lento.wnl");
        const auto saved2 = app.run ("project.save", args ({ { "path", file2.getFullPathName() } }));
        rep.check (saved2.ok && file2.existsAsFile(), "com o plugin isolado ainda abrindo o projeto salva"_t);

        auto* iso = slow.ok ? dynamic_cast<IsolatedPluginInstance*> (app.insertPluginInstance (track, slow.value["insert"].toString())) : nullptr;
        pumpUntil ([&] { return iso == nullptr || iso->health() == IsolatedPluginInstance::Health::running; }, 30000);
        rep.check (iso != nullptr && iso->health() == IsolatedPluginInstance::Health::running && iso->problem().isEmpty(),
                   "e o plugin lento termina de abrir sozinho e toca"_t + (iso != nullptr ? " " + iso->problem() : juce::String()));

        app.run ("plugins.setIsolated", args ({ { "plugin", gainId }, { "isolated", false } }));
    }
   #endif

    app.run ("project.new");
}

} // namespace whynot::selftest
