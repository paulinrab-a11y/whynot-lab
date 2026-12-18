// Autoteste (29/12, leva 30): cortar um bloco de áudio com curva de ganho. A curva conta do começo do bloco, e os
// dois pedaços herdavam a curva inteira: o da direita tocava de novo o começo dela (0 dB em vez de -20) e o da
// esquerda voltava a subir antes do corte.

#include "SelfTestKit.h"
#include "../../model/NoteCurves.h"

namespace whynot::selftest
{

void runSplitGainCurveSelfTest (SelfTestContext& ctx)
{
    auto& rep = ctx.rep;
    auto& app = ctx.app;
    auto& model = ctx.model;

    rep.section ("Cortar um bloco com curva de ganho (29/12)"_t);

    // 4 s de seno
    const double rate = 48000.0;
    juce::AudioBuffer<float> sine (1, (int) (4.0 * rate));

    for (int i = 0; i < sine.getNumSamples(); ++i)
        sine.setSample (0, i, (float) (0.25 * std::sin (juce::MathConstants<double>::twoPi * 440.0 * i / rate)));

    const auto wav = ctx.work.getChildFile ("curva-corte.wav");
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

    juce::Array<juce::var> pts;

    for (auto [ms, db] : { std::pair { 0, 0.0 }, std::pair { 1000, -20.0 }, std::pair { 3000, -20.0 }, std::pair { 4000, 0.0 } })
        pts.add (args ({ { "ms", ms }, { "db", db } }));

    app.run ("audio.setGainCurve", args ({ { "item", id }, { "points", pts } }));
    const auto split = app.run ("playlist.splitItem", args ({ { "item", id }, { "at", 4 }, { "unit", "beats" } }));   // 2 s a 120
    const auto* left = model.get().findItem (split.value["left"].toString());
    const auto* right = model.get().findItem (split.value["right"].toString());

    // o mesmo ganho de antes em cada ponto do tempo: 1,5 s (esquerda) e 2,5 s e 3,5 s (direita, 0,5 e 1,5 s dele)
    const float l15 = left != nullptr ? curves::valueAt (left->gainCurve, 1500) : 99.0f;
    const float r05 = right != nullptr ? curves::valueAt (right->gainCurve, 500) : 99.0f;
    const float r15 = right != nullptr ? curves::valueAt (right->gainCurve, 1500) : 99.0f;

    rep.check (split.ok && std::abs (l15 + 20.0f) < 0.1f && std::abs (r05 + 20.0f) < 0.1f && std::abs (r15 + 10.0f) < 0.1f,
               "depois do corte, o ganho em 1,5 s, 2,5 s e 3,5 s continua -20, -20 e -10 dB: "_t + juce::String (l15, 1) + ", "
                   + juce::String (r05, 1) + " e " + juce::String (r15, 1));

    app.run ("project.new");
}

} // namespace whynot::selftest
