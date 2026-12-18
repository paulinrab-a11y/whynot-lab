// Autoteste (27/12, leva 27): renderizar o canal e consolidar com a curva de andamento (120 BPM no compasso 1, 60 do
// 2 em diante). Os dois passam o trecho em ticks para o render desde a #136; aqui falta o teste que a leva 26 deixou.

#include "SelfTestKit.h"

namespace whynot::selftest
{

void runTempoRenderBounceSelfTest (SelfTestContext& ctx)
{
    auto& rep = ctx.rep;
    auto& app = ctx.app;
    auto& model = ctx.model;

    rep.section ("Curva de andamento ao renderizar o canal e ao consolidar (27/12)"_t);

    const int bar = ticksPerBar4;
    auto tempoCurve = [&]
    {
        const auto lane = app.run ("automation.addLane", args ({ { "target", args ({ { "kind", "tempo" }, { "param", "bpm" } }) } }))
                              .value["lane"].toString();
        auto point = [] (int t, double bpm) { return args ({ { "t", t }, { "value", bpm } }); };
        app.run ("automation.setPoints", args ({ { "lane", lane }, { "points", juce::Array<juce::var> { point (0, 120.0), point (bar - 1, 120.0),
                                                                                                        point (bar, 60.0) } } }));
    };
    auto seconds = [] (const juce::String& path)
    {
        const auto audio = readWav (juce::File (path));
        return audio.valid ? audio.buffer.getNumSamples() / audio.sampleRate : 0.0;
    };

    // renderizar no lugar, seco: o canal toca só no compasso 2, a 60 BPM: 4 s
    app.run ("project.new");
    app.run ("transport.setBpm", args ({ { "bpm", 120.0 } }));
    const auto synth = app.run ("channel.addSynth").value["channel"].toString();
    addNotes (app, synth, { noteVar (0, 0.25, 60, false) });
    app.run ("playlist.addItem", args ({ { "track", 1 }, { "start", 1 }, { "length", 1 }, { "unit", "bars" } }));
    tempoCurve();

    const auto rendered = app.run ("channel.renderInPlace", args ({ { "channel", synth }, { "effects", false } }));
    const double renderedSeconds = rendered.ok ? seconds (rendered.value["path"].toString()) : 0.0;
    rep.check (rendered.ok && std::abs (renderedSeconds - 4.0) < 0.01,
               "o canal renderizado no compasso 2 a 60 BPM tem "_t + juce::String (renderedSeconds, 3) + " s (esperado 4)"
                   + (rendered.ok ? juce::String() : ": " + rendered.error));

    // consolidar: um bloco de áudio de 6 s no compasso 2; o WAV novo tem o tamanho do bloco como ele toca (a 60 BPM)
    app.run ("project.new");
    app.run ("transport.setBpm", args ({ { "bpm", 120.0 } }));
    app.run ("transport.setSongMode", args ({ { "on", true } }));

    constexpr double rate = 48000.0;
    juce::AudioBuffer<float> tone (1, (int) (6.0 * rate));

    for (int i = 0; i < tone.getNumSamples(); ++i)
        tone.setSample (0, i, 0.25f * (float) std::sin (juce::MathConstants<double>::twoPi * 440.0 * i / rate));

    const auto wav = ctx.work.getChildFile ("consolidar-andamento.wav");
    wav.deleteFile();
    bool written = false;

    if (std::unique_ptr<juce::OutputStream> stream (wav.createOutputStream().release()); stream != nullptr)
    {
        juce::WavAudioFormat format;
        auto writer = format.createWriterFor (stream, juce::AudioFormatWriterOptions{}.withSampleRate (rate).withNumChannels (1).withBitsPerSample (24));
        written = writer != nullptr && writer->writeFromAudioSampleBuffer (tone, 0, tone.getNumSamples());
    }

    const auto item = app.run ("playlist.addItem", args ({ { "kind", "audio" }, { "path", wav.getFullPathName() }, { "track", 1 }, { "start", bar } }))
                          .value["item"].toString();
    tempoCurve();
    const auto* placed = model.get().findItem (item);
    const double expected = placed != nullptr ? placed->length / (double) ticksPerBeat : 0.0;   // 60 BPM: 1 s por tempo
    const auto merged = app.run ("audio.consolidate", args ({ { "items", juce::Array<juce::var> { item } } }));
    const double mergedSeconds = merged.ok ? seconds (merged.value["path"].toString()) : 0.0;
    rep.check (written && merged.ok && expected > 0.0 && std::abs (mergedSeconds - expected) < 0.01,
               "o bloco consolidado no compasso 2 a 60 BPM tem "_t + juce::String (mergedSeconds, 3) + " s (esperado "
                   + juce::String (expected, 3) + ")" + (merged.ok ? juce::String() : ": " + merged.error));

    app.run ("project.new");
}

} // namespace whynot::selftest
