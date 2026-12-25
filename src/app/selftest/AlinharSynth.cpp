// Medida só (25/12): o alinhamento do synth com o sampler na eacc12d, para comparar com a #269.

#include "SelfTestKit.h"
#include "../../engine/Projector.h"
#include "../../engine/SynthState.h"
#include "../../synth/Synth.h"

#include <cmath>
#include <vector>

namespace whynot::selftest
{

void runAlinharSynthSelfTest (SelfTestContext& ctx)
{
    auto& rep = ctx.rep;
    auto& app = ctx.app;
    rep.section ("Synth e sampler no mesmo tempo (medida na eacc12d)"_t);

    // Synth e sampler no mesmo tempo (revisão de 25/12): a latência do saturador (o oversampling) tem de chegar ao
    // motor já no primeiro prepare, para ele compensar o canal de synth. Antes do conserto ela saía 0 num synth
    // novo e o synth tocava atrasado em relação aos samples, mesmo com a saturação desligada. Mede: o kick no
    // começo do compasso e uma nota do synth no meio, no mesmo render; o kick sozinho sai da diferença com o
    // render sem ele. O synth tem de cair onde o synth tocado direto cai, menos a latência dele.
    {
        app.run ("project.new");
        const auto kick = channelId (app.getModel().get(), "Kick");
        const auto sy = app.run ("channel.addSynth", args ({ { "name", "Alinhar" } })).value["channel"].toString();
        const int noteTick = ticksPerBar4 / 2;
        app.run ("pianoroll.addNotes", args ({ { "channel", sy }, { "notes", juce::Array<juce::var> {
            args ({ { "t", noteTick }, { "len", ticksPerBeat }, { "key", 60 } }) } } }));

        auto exportTo = [&] (const juce::String& name)
        {
            const auto file = ctx.work.getChildFile (name);
            app.run ("project.exportWav", args ({ { "path", file.getFullPathName() }, { "what", "pattern" } }));
            return readWav (file);
        };

        // o primeiro ponto acima de 10% do pico do trecho [from, to)
        auto onset = [] (const juce::AudioBuffer<float>& x, int from, int to)
        {
            to = juce::jmin (to, x.getNumSamples());
            float peak = 0.0f;

            for (int c = 0; c < x.getNumChannels(); ++c)
                for (int i = juce::jmax (0, from); i < to; ++i)
                    peak = juce::jmax (peak, std::abs (x.getSample (c, i)));

            for (int i = juce::jmax (0, from); i < to; ++i)
                for (int c = 0; c < x.getNumChannels(); ++c)
                    if (peak > 0.0f && std::abs (x.getSample (c, i)) >= 0.1f * peak)
                        return i;

            return -1;
        };

        const bool grid = setGrid (app, kick, "x...............");
        const auto both = exportTo ("alinhar-kick-e-synth.wav");
        setGrid (app, kick, "................");
        const auto synthOnly = exportTo ("alinhar-synth.wav");

        // o kick sozinho, no render, e no arquivo dele
        juce::AudioBuffer<float> kickOnly;
        int kickRendered = -1, kickRaw = -1, synthRendered = -1, synthAlone = -1, synthDirect = -1, latency = -1;

        if (both.valid && synthOnly.valid && both.buffer.getNumSamples() == synthOnly.buffer.getNumSamples())
        {
            kickOnly.makeCopyOf (both.buffer);

            for (int c = 0; c < kickOnly.getNumChannels(); ++c)
                kickOnly.addFrom (c, 0, synthOnly.buffer, c, 0, kickOnly.getNumSamples(), -1.0f);

            kickRendered = onset (kickOnly, 0, 24000);
        }

        if (const auto* k = app.getModel().get().findChannel (kick))
        {
            const auto raw = readWav (app.getModel().resolveSample (k->samplePath));

            if (raw.valid && std::abs (raw.sampleRate - 48000.0) < 1.0)
                kickRaw = onset (raw.buffer, 0, 24000);
        }

        const int notePos = (int) std::llround (ticksToSeconds (noteTick, app.getModel().get().bpm) * 48000.0);

        // o synth medido no mesmo render do kick (o que se ouve junto); no render sem o kick, só informado
        if (both.valid)
            synthRendered = onset (both.buffer, notePos - 4800, notePos + 24000) - notePos;

        if (synthOnly.valid)
            synthAlone = onset (synthOnly.buffer, notePos - 4800, notePos + 24000) - notePos;

        // o mesmo synth tocado direto, a 48 kHz: a saída já vem atrasada pela latência dele
        if (const auto* ch = app.getModel().get().findChannel (sy))
        {
            const auto values = synthstate::valuesFor (*ch, app.getModel().get().bpm);

            synth::Synth direct;
            direct.setAll (values);
            direct.prepare (48000.0, 512);
            latency = direct.latencySamples();
            juce::AudioBuffer<float> out (2, 24000);
            const synth::Event on { 0, synth::Event::Type::noteOn, 60, 100.0f / 127.0f };

            for (int pos = 0; pos < out.getNumSamples(); pos += 512)
                direct.process (out.getWritePointer (0, pos), out.getWritePointer (1, pos), juce::jmin (512, out.getNumSamples() - pos),
                                pos == 0 ? &on : nullptr, pos == 0 ? 1 : 0);

            synthDirect = onset (out, 0, out.getNumSamples());
        }

        // onde o synth caiu, contado a partir de onde o kick caiu (o render pode começar antes ou depois do zero)
        const int synthVsKick = synthRendered - (kickRendered - kickRaw);
        const int expected = synthDirect - latency;
        rep.check (grid && kickRendered >= 0 && kickRaw >= 0 && synthRendered > -4800 && synthDirect >= 0 && latency > 0
                       && std::abs (synthVsKick - expected) <= (latency <= 2 ? 0 : 1),   // latência curta: o valor exato
                   "synth e sampler no mesmo tempo: a latência do synth novo ("_t + juce::String (latency) + " amostras) é compensada; "
                       + "o synth começa "_t + juce::String (synthVsKick) + " amostras depois da nota, medido pelo kick, e tocado direto "
                       + juce::String (synthDirect) + " menos a latência = "_t + juce::String (expected)
                       + " (kick no render " + juce::String (kickRendered) + ", no arquivo " + juce::String (kickRaw)
                       + "; o synth no render sem o kick: " + juce::String (synthAlone) + ")");
    }

    app.run ("project.new");
}

} // namespace whynot::selftest
