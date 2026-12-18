// Autoteste (29/12, leva 31): inverter um bloco de áudio com curva de ganho. Os fades trocavam de ponta junto com o
// som, mas a curva ficava onde estava: o abaixar que caía numa palavra passava a cair em outra.

#include "SelfTestKit.h"
#include "../../model/NoteCurves.h"

namespace whynot::selftest
{

void runReverseGainCurveSelfTest (SelfTestContext& ctx)
{
    auto& rep = ctx.rep;
    auto& app = ctx.app;
    auto& model = ctx.model;

    rep.section ("Inverter um bloco com curva de ganho (29/12)"_t);

    // 2 s de seno (2 s = 1 compasso a 120)
    const double rate = 48000.0;
    juce::AudioBuffer<float> sine (1, (int) (2.0 * rate));

    for (int i = 0; i < sine.getNumSamples(); ++i)
        sine.setSample (0, i, (float) (0.25 * std::sin (juce::MathConstants<double>::twoPi * 330.0 * i / rate)));

    const auto wav = ctx.work.getChildFile ("inverter-curva.wav");
    wav.deleteFile();

    if (std::unique_ptr<juce::OutputStream> stream (wav.createOutputStream().release()); stream != nullptr)
    {
        juce::WavAudioFormat format;

        if (auto w = format.createWriterFor (stream, juce::AudioFormatWriterOptions{}.withSampleRate (rate).withNumChannels (1).withBitsPerSample (24)))
            w->writeFromAudioSampleBuffer (sine, 0, sine.getNumSamples());
    }

    app.run ("project.new");
    app.run ("transport.setBpm", args ({ { "bpm", 120.0 } }));
    const auto id = app.run ("playlist.addItem", args ({ { "kind", "audio" }, { "path", wav.getFullPathName() }, { "track", 1 }, { "start", 0 } }))
                        .value["item"].toString();

    // -20 dB nos primeiros 0,5 s, subindo até 0 dB em 1 s
    app.run ("audio.setGainCurve", args ({ { "item", id }, { "points", juce::Array<juce::var> { args ({ { "ms", 0 }, { "db", -20.0 } }),
                                                                                                 args ({ { "ms", 500 }, { "db", -20.0 } }),
                                                                                                 args ({ { "ms", 1000 }, { "db", 0.0 } }) } } }));
    const auto res = app.run ("audio.reverse", args ({ { "item", id } }));
    const auto* item = model.get().findItem (id);
    const float early = item != nullptr ? curves::valueAt (item->gainCurve, 250) : 99.0f;
    const float late = item != nullptr ? curves::valueAt (item->gainCurve, 1750) : 99.0f;

    rep.check (res.ok && std::abs (early) < 0.1f && std::abs (late + 20.0f) < 0.1f,
               "invertido, o -20 dB vai para o fim do bloco junto com o som (0,25 s: "_t + juce::String (early, 1) + " dB; 1,75 s: "
                   + juce::String (late, 1) + " dB)");

    app.run ("project.new");
}

} // namespace whynot::selftest
