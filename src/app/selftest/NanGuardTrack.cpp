// Autoteste (25/12): um VST3 numa trilha devolve NaN e infinito. O Tracktion já zera o NaN depois de cada plugin,
// o infinito não: ele soma no master, e o medidor do master (FxHost) troca cada amostra infinita por zero. O pico
// segue o mesmo, mas a mixagem sai picotada (muda onde o plugin deu infinito; toda muda se ele dá infinito sempre). Com a guarda
// (engine/NanGuard.h) no fim dos efeitos de cada trilha, só essa trilha fica muda e o resto toca.
// O WHYNOT Teste Ganho faz o plugin ruim com WNL_TESTE_NAN=1 no ambiente na hora de abrir (GainPlugin.cpp).

#include "SelfTestKit.h"

#include <cstdlib>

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

    /** O pico da diferença entre dois WAV, em dB (-200: iguais). */
    float diffDb (const Audio& a, const Audio& b)
    {
        float worst = 0.0f;
        const int chans = juce::jmin (a.buffer.getNumChannels(), b.buffer.getNumChannels());
        const int n = juce::jmin (a.buffer.getNumSamples(), b.buffer.getNumSamples());

        for (int c = 0; c < chans; ++c)
            for (int i = 0; i < n; ++i)
                worst = juce::jmax (worst, std::abs (a.buffer.getSample (c, i) - b.buffer.getSample (c, i)));

        return worst > 0.0f ? juce::Decibels::gainToDecibels (worst, -200.0f) : -200.0f;
    }
}

void runNanGuardTrackSelfTest (SelfTestContext& ctx)
{
    auto& rep = ctx.rep;
    auto& app = ctx.app;
    auto& model = ctx.model;

    rep.section ("VST3 que devolve NaN e infinito numa trilha (25/12)"_t);

    juce::String gainId;

    for (auto& d : app.knownPlugins())
        if (d.name == "WHYNOT Teste Ganho")
            gainId = d.createIdentifierString();

    rep.check (gainId.isNotEmpty(), "o WHYNOT Teste Ganho está na lista de plugins"_t);

    if (gainId.isEmpty() || ! ctx.demoProject.existsAsFile())
        return;

    app.run ("project.open", args ({ { "path", ctx.demoProject.getFullPathName() } }));

    juce::String bell;

    for (auto& m : model.get().mixer)
        if (m.name == "Bell")
            bell = m.id;

    auto render = [&] (const juce::String& name)
    {
        const auto f = ctx.work.getChildFile ("guarda_" + name + ".wav");
        app.run ("project.exportWav", args ({ { "path", f.getFullPathName() }, { "loops", 1 }, { "what", "pattern" } }));
        return readWav (f);
    };

    app.run ("mixer.setMute", args ({ { "track", bell }, { "on", true } }));
    const auto without = render ("sem_bell");
    app.run ("mixer.setMute", args ({ { "track", bell }, { "on", false } }));

    setTestEnv ("WNL_TESTE_NAN", "1");
    const auto added = app.run ("mixer.addPluginInsert", args ({ { "track", bell }, { "plugin", gainId } }));

    // o export monta outra instância do plugin: o ambiente fica até ele terminar (25/12: antes saía o plugin normal)
    const auto bad = render ("nan");
    setTestEnv ("WNL_TESTE_NAN", nullptr);
    const float refDb = without.valid ? peakDb (without) : -200.0f, badDb = bad.valid ? peakDb (bad) : -200.0f;
    // a trilha com o plugin ruim fica muda e o resto sai intacto: igual ao export com o Bell no mudo
    const float offDb = bad.valid && without.valid ? diffDb (bad, without) : 0.0f;
    rep.check (added.ok && bad.valid && finite (bad) && refDb > -60.0f && badDb > refDb - 3.0f && offDb < refDb - 40.0f,
               "um VST3 que devolve NaN e infinito na trilha Bell: o export sai igual ao do Bell mudo (diferença "_t
                   + juce::String (offDb, 1) + " dB; pico " + juce::String (badDb, 1) + " dB, sem o Bell " + juce::String (refDb, 1) + " dB)"
                   + (added.ok ? juce::String() : ": " + added.error));

    app.run ("mixer.removeInsert", args ({ { "track", bell }, { "insert", added.value["insert"].toString() } }));

    // 2. Instrumento VST3 num canal que sai direto no master (a trilha de mixer dele foi apagada): a guarda vai
    //    logo depois do instrumento, na trilha do canal (revisão da #255).
    juce::String synthId;

    for (auto& d : app.knownPlugins())
        if (d.name == "WHYNOT Teste Synth")
            synthId = d.createIdentifierString();

    rep.check (synthId.isNotEmpty(), "o WHYNOT Teste Synth está na lista de plugins"_t);

    if (synthId.isNotEmpty())
    {
        const auto clean = render ("sem_synth");
        setTestEnv ("WNL_TESTE_NAN", "1");
        const auto addedSynth = app.run ("channel.addPlugin", args ({ { "plugin", synthId }, { "name", "Synth NaN" } }));
        juce::String synthChannel, synthMixer;

        for (auto& c : model.get().channels)
            if (c.name == "Synth NaN")
                synthChannel = c.id;

        for (auto& m : model.get().mixer)
            if (m.autoFor == synthChannel && synthChannel.isNotEmpty())
                synthMixer = m.id;

        addNotes (app, synthChannel, { noteVar (0, 1, 69, false) });
        const auto removed = app.run ("mixer.removeTrack", args ({ { "track", synthMixer } }));   // o canal vai direto no master
        const auto* direct = model.get().findChannel (synthChannel);
        const auto viaSynth = render ("synth_nan");
        setTestEnv ("WNL_TESTE_NAN", nullptr);   // só agora: o export monta outra instância do plugin

        const float cleanDb = clean.valid ? peakDb (clean) : -200.0f;
        const float synthOffDb = viaSynth.valid && clean.valid ? diffDb (viaSynth, clean) : 0.0f;
        rep.check (addedSynth.ok && removed.ok && direct != nullptr && direct->output == masterTrackId && viaSynth.valid && finite (viaSynth)
                       && cleanDb > -60.0f && synthOffDb < cleanDb - 40.0f,
                   "um instrumento VST3 que devolve NaN e infinito num canal direto no master: o export sai igual ao sem ele (diferença "_t
                       + juce::String (synthOffDb, 1) + " dB; pico " + juce::String (cleanDb, 1) + " dB)"
                       + (addedSynth.ok ? juce::String() : ": " + addedSynth.error));

        app.run ("channel.remove", args ({ { "channel", synthChannel } }));
    }

    const auto file = ctx.work.getChildFile ("guarda_nan.wnl");
    const auto saved = app.run ("project.save", args ({ { "path", file.getFullPathName() } }));
    rep.check (saved.ok && file.existsAsFile(), "com o plugin devolvendo NaN e infinito o projeto salva"_t);

    app.run ("project.new");
}

} // namespace whynot::selftest
