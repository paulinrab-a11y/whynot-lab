// Medida (25/12): onde cada trilha cai contra a própria nota, com latência em pontos diferentes do grafo: um
// synth com latência, um sampler sem, um efeito com latência no canal, no master e num grupo. Na #269 o kick saiu
// 38 amostras atrasado num render com o synth (latência 38), e o synth no lugar certo. Aqui sai a tabela para
// achar de onde vem o atraso. Exportação; a reprodução ao vivo usa o mesmo grafo.

#include "SelfTestKit.h"
#include "../../dsp/FxCatalog.h"
#include "../../engine/SynthState.h"
#include "../../synth/Synth.h"

#include <cmath>
#include <vector>

namespace whynot::selftest
{

namespace
{
    // o primeiro ponto acima de 10% do pico do trecho [from, to)
    int onset (const juce::AudioBuffer<float>& x, int from, int to)
    {
        to = juce::jmin (to, x.getNumSamples());
        from = juce::jmax (0, from);
        float peak = 0.0f;

        for (int c = 0; c < x.getNumChannels(); ++c)
            for (int i = from; i < to; ++i)
                peak = juce::jmax (peak, std::abs (x.getSample (c, i)));

        for (int i = from; i < to; ++i)
            for (int c = 0; c < x.getNumChannels(); ++c)
                if (peak > 0.0f && std::abs (x.getSample (c, i)) >= 0.1f * peak)
                    return i;

        return -1;
    }

    // a latência que o efeito diz ter, a 48 kHz
    int effectLatency (const char* type)
    {
        auto proc = dsp::createProcessor (type);

        if (proc == nullptr)
            return -1;

        proc->prepare (48000.0, 512);
        return proc->latencySamples();
    }
}

void runLatencyAlignSelfTest (SelfTestContext& ctx)
{
    auto& rep = ctx.rep;
    auto& app = ctx.app;
    rep.section ("Latência: cada trilha no tempo da nota, com synth, efeito no canal, no master e num grupo (25/12)"_t);

    auto exportTo = [&] (const juce::String& name)
    {
        const auto file = ctx.work.getChildFile (name);
        app.run ("project.exportWav", args ({ { "path", file.getFullPathName() }, { "what", "pattern" } }));
        return readWav (file);
    };

    auto rawOnset = [&] (const juce::String& channel)
    {
        if (const auto* c = app.getModel().get().findChannel (channel))
        {
            const auto raw = readWav (app.getModel().resolveSample (c->samplePath));

            if (raw.valid && std::abs (raw.sampleRate - 48000.0) < 1.0)
                return onset (raw.buffer, 0, 24000);
        }

        return -1;
    };

    const char* names[] = { "kick + synth com latência", "kick + clap sem latência", "kick + clap com denoise no canal do clap",
                            "kick + clap com limiter no master", "kick + clap num grupo com denoise",
                            "kick no passo 4 + clap com limiter no master", "kick + clap com denoise no master",
                            "kick + clap com limiter no canal do clap" };
    constexpr int modes = 8;
    int valid = 0;

    for (int mode = 0; mode < modes; ++mode)
    {
        app.run ("project.new");
        const auto& p = app.getModel().get();
        const auto kick = channelId (p, "Kick"), clap = channelId (p, "Clap"), hat = channelId (p, "Hat");
        setGrid (app, hat, "................");
        setGrid (app, clap, "................");

        int pos = 0, expected = -1;   // onde a outra trilha deve começar: a nota mais o começo do som dela
        juce::String latency;

        if (mode == 0)
        {
            const auto sy = app.run ("channel.addSynth", args ({ { "name", "Alinhar" } })).value["channel"].toString();
            const int noteTick = ticksPerBar4 / 2;
            app.run ("pianoroll.addNotes", args ({ { "channel", sy }, { "notes", juce::Array<juce::var> {
                args ({ { "t", noteTick }, { "len", ticksPerBeat }, { "key", 60 } }) } } }));
            pos = (int) std::llround (ticksToSeconds (noteTick, app.getModel().get().bpm) * 48000.0);

            // o mesmo synth tocado direto: a saída já vem atrasada pela latência dele
            if (const auto* ch = app.getModel().get().findChannel (sy))
            {
                synth::Synth direct;
                direct.setAll (synthstate::valuesFor (*ch, app.getModel().get().bpm));
                direct.prepare (48000.0, 512);
                juce::AudioBuffer<float> out (2, 24000);
                const synth::Event on { 0, synth::Event::Type::noteOn, 60, 100.0f / 127.0f };

                for (int at = 0; at < out.getNumSamples(); at += 512)
                    direct.process (out.getWritePointer (0, at), out.getWritePointer (1, at), juce::jmin (512, out.getNumSamples() - at),
                                    at == 0 ? &on : nullptr, at == 0 ? 1 : 0);

                const int lat = direct.latencySamples();
                expected = onset (out, 0, out.getNumSamples()) - lat;
                latency = "synth " + juce::String (lat);
            }
        }
        else
        {
            setGrid (app, clap, "........x.......");
            pos = (int) std::llround (ticksToSeconds (8 * ticksPerStep, app.getModel().get().bpm) * 48000.0);
            expected = rawOnset (clap);
            const auto clapMixer = app.getModel().get().findChannel (clap) != nullptr ? app.getModel().get().findChannel (clap)->output : juce::String();

            if (mode == 1)
                latency = "nenhuma";
            else if (mode == 2)
            {
                app.run ("mixer.addInsert", args ({ { "track", clapMixer }, { "type", "denoise" } }));
                latency = "denoise no canal " + juce::String (effectLatency ("denoise"));
            }
            else if (mode == 3 || mode == 5)
            {
                app.run ("mixer.addInsert", args ({ { "track", "mx_master" }, { "type", "limiter" } }));
                latency = "limiter no master " + juce::String (effectLatency ("limiter"));
            }
            else if (mode == 6)
            {
                app.run ("mixer.addInsert", args ({ { "track", "mx_master" }, { "type", "denoise" } }));
                latency = "denoise no master " + juce::String (effectLatency ("denoise"));
            }
            else if (mode == 7)
            {
                app.run ("mixer.addInsert", args ({ { "track", clapMixer }, { "type", "limiter" } }));
                latency = "limiter no canal " + juce::String (effectLatency ("limiter"));
            }
            else
            {
                const auto group = app.run ("mixer.group", args ({ { "tracks", juce::Array<juce::var> { clapMixer } } })).value["track"].toString();
                app.run ("mixer.addInsert", args ({ { "track", group }, { "type", "denoise" } }));
                latency = "denoise no grupo " + juce::String (effectLatency ("denoise"));
            }
        }

        // o kick sozinho sai da diferença entre o render com ele e o render sem ele (o mesmo grafo)
        // o kick no começo do render (passo 0), ou no passo 4 para ver se é o começo que atrasa
        const int kickPos = mode == 5 ? (int) std::llround (ticksToSeconds (4 * ticksPerStep, app.getModel().get().bpm) * 48000.0) : 0;
        setGrid (app, kick, mode == 5 ? "....x..........." : "x...............");
        const auto withKick = exportTo ("latencia-" + juce::String (mode) + "-com-kick.wav");
        setGrid (app, kick, "................");
        const auto noKick = exportTo ("latencia-" + juce::String (mode) + "-sem-kick.wav");
        int kickAt = -9999, otherAt = -9999;

        if (withKick.valid && noKick.valid && withKick.buffer.getNumSamples() == noKick.buffer.getNumSamples())
        {
            juce::AudioBuffer<float> kickOnly;
            kickOnly.makeCopyOf (withKick.buffer);

            for (int c = 0; c < kickOnly.getNumChannels(); ++c)
                kickOnly.addFrom (c, 0, noKick.buffer, c, 0, kickOnly.getNumSamples(), -1.0f);

            const int kickFound = onset (kickOnly, kickPos, kickPos + 24000), raw = rawOnset (kick);
            const int k = kickFound - kickPos;
            const int o = onset (noKick.buffer, pos - 4800, pos + 24000);

            if (kickFound >= 0 && raw >= 0)
                kickAt = k - raw;

            if (o >= 0 && expected >= 0)
                otherAt = o - pos - expected;

            if (kickFound >= 0 && raw >= 0 && o >= 0 && expected >= 0)
                ++valid;
        }

        rep.lines.add ("  medida: "_t + juce::String::fromUTF8 (names[mode]) + " (latência: "_t + latency + "): o kick "
                       + juce::String (kickAt) + " e a outra trilha " + juce::String (otherAt)
                       + " amostras depois da nota (0 = no tempo)");
        rep.flush();
    }

    rep.check (valid == modes, "a medida de latência leu as "_t + juce::String (modes) + " montagens (" + juce::String (valid) + ")");
    app.run ("project.new");
}

} // namespace whynot::selftest
