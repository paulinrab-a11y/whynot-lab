// Autoteste (28/12, leva 28): os efeitos presos à grade com a curva de andamento. O gate de passos (e o Picote, o LFO
// de fórmula e o delay em notas) recebia o BPM fixo do projeto e a posição em segundos: com o projeto em 120 e a curva
// em 60, ele picotava em colcheias de 120 sobre uma música a 60.

#include "SelfTestKit.h"

namespace whynot::selftest
{

namespace
{
    constexpr double fxRate = 48000.0;

    float peakIn (const juce::AudioBuffer<float>& b, int from, int to)
    {
        float p = 0.0f;

        for (int i = juce::jmax (0, from); i < juce::jmin (to, b.getNumSamples()); ++i)
            p = juce::jmax (p, std::abs (b.getSample (0, i)));

        return p;
    }
}

void runFxTempoCurveSelfTest (SelfTestContext& ctx)
{
    auto& rep = ctx.rep;
    auto& app = ctx.app;
    auto& model = ctx.model;

    rep.section ("Efeitos presos à grade com a curva de andamento (28/12)"_t);

    app.run ("project.new");
    app.run ("transport.setBpm", args ({ { "bpm", 120.0 } }));
    app.run ("transport.setSongMode", args ({ { "on", true } }));

    // um tom contínuo de 4,5 s, num bloco de 1 compasso (4 s a 60 BPM)
    const auto file = ctx.work.getChildFile ("gate-curva.wav");
    {
        juce::AudioBuffer<float> b (1, (int) (4.5 * fxRate));

        for (int i = 0; i < b.getNumSamples(); ++i)
            b.setSample (0, i, 0.5f * (float) std::sin (2.0 * juce::MathConstants<double>::pi * 110.0 * i / fxRate));

        file.deleteFile();
        std::unique_ptr<juce::OutputStream> stream (file.createOutputStream().release());
        juce::WavAudioFormat wav;
        auto w = wav.createWriterFor (stream, juce::AudioFormatWriterOptions {}.withSampleRate (fxRate).withNumChannels (1).withBitsPerSample (24));
        if (w != nullptr) w->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
    }

    const auto added = app.run ("playlist.addItem", args ({ { "path", file.getFullPathName() }, { "track", 1 }, { "start", 0 },
                                                            { "length", 1 }, { "unit", "bars" } }));
    const auto* ch = model.get().findChannel (added.value["ref"].toString());
    const auto res = app.run ("mixer.addInsert", args ({ { "track", ch != nullptr ? ch->output : juce::String() }, { "type", "patterngate" },
                                                         { "preset", "808-chop" } }));
    const auto lane = app.run ("automation.addLane", args ({ { "target", args ({ { "kind", "tempo" }, { "param", "bpm" } }) } }))
                          .value["lane"].toString();
    app.run ("automation.setPoints", args ({ { "lane", lane }, { "points", juce::Array<juce::var> { args ({ { "t", 0 }, { "value", 60.0 } }) } } }));

    const auto out = ctx.work.getChildFile ("gate-curva-render.wav");
    out.deleteFile();
    app.run ("project.exportWav", args ({ { "path", out.getFullPathName() }, { "what", "song" } }));
    const auto audio = readWav (out);

    // colcheias a 60 BPM (24000 amostras): as pares soam, as ímpares calam. A medida das que calam fica na primeira
    // metade delas, que na grade de 120 seria uma colcheia que soa
    constexpr int eighth = 24000;
    float onPeak = 0.0f, offPeak = 0.0f;

    if (audio.valid && audio.buffer.getNumSamples() > 7 * eighth)
        for (int e = 1; e < 7; ++e)
            (e % 2 == 0 ? onPeak : offPeak) = juce::jmax (e % 2 == 0 ? onPeak : offPeak,
                                                          peakIn (audio.buffer, e * eighth + (e % 2 == 0 ? 2000 : 6000), e * eighth + (e % 2 == 0 ? 10000 : 12000)));

    rep.check (res.ok && audio.valid && onPeak > 0.2f && offPeak < 0.01f,
               "com a curva em 60, o gate picota em colcheias de 60: as que soam (pico "_t + juce::String (onPeak, 3) + ") e as que calam ("
                   + juce::String (offPeak, 4) + ")" + (res.ok ? juce::String() : " " + res.error));

    app.run ("project.new");
}

} // namespace whynot::selftest
