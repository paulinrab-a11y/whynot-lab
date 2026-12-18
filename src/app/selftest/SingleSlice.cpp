// Autoteste (29/12, leva 29): o fatiador com uma fatia só (um golpe fatiado pelo ataque). A fatia cobre o sample
// inteiro, e a voz só reconhece uma fatia quando ela é menor que o sample: o início do canal valia, e a fatia
// começava no meio do som (o ataque sumia).

#include "SelfTestKit.h"

namespace whynot::selftest
{

void runSingleSliceSelfTest (SelfTestContext& ctx)
{
    auto& rep = ctx.rep;
    auto& app = ctx.app;

    rep.section ("Fatiador com uma fatia só (29/12)"_t);

    // um golpe: 0,1 s de seno e 0,1 s de silêncio
    const double rate = 48000.0;
    juce::AudioBuffer<float> hit (1, (int) (0.2 * rate));
    hit.clear();

    for (int i = 0; i < (int) (0.1 * rate); ++i)
        hit.setSample (0, i, 0.8f * (float) std::sin (juce::MathConstants<double>::twoPi * 440.0 * i / rate));

    const auto wav = ctx.work.getChildFile ("fatia-unica.wav");
    wav.deleteFile();
    bool wrote = false;

    if (std::unique_ptr<juce::OutputStream> stream (wav.createOutputStream().release()); stream != nullptr)
    {
        juce::WavAudioFormat format;
        auto writer = format.createWriterFor (stream, juce::AudioFormatWriterOptions{}.withSampleRate (rate).withNumChannels (1).withBitsPerSample (24));
        wrote = writer != nullptr && writer->writeFromAudioSampleBuffer (hit, 0, hit.getNumSamples());
    }

    app.run ("project.new");
    const auto ch = app.run ("channel.addSampler", args ({ { "path", wav.getFullPathName() } })).value["channel"].toString();
    app.run ("channel.setSampler", args ({ { "channel", ch }, { "start", 0.5 } }));
    const auto sliced = app.run ("channel.slice", args ({ { "channel", ch }, { "mode", "attack" } }));
    app.run ("pianoroll.addNotes", args ({ { "channel", ch }, { "notes", juce::Array<juce::var> { args ({ { "t", 0 }, { "len", 960 }, { "key", 60 } }) } } }));

    const auto out = ctx.work.getChildFile ("fatia-unica-render.wav");
    out.deleteFile();
    app.run ("project.exportWav", args ({ { "path", out.getFullPathName() }, { "loops", 1 }, { "what", "pattern" } }));
    float peak = 0.0f;

    juce::AudioFormatManager formats;
    formats.registerBasicFormats();

    if (std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (out)); reader != nullptr)
    {
        juce::AudioBuffer<float> b ((int) reader->numChannels, (int) juce::jmin<juce::int64> (reader->lengthInSamples, (juce::int64) reader->sampleRate));
        reader->read (&b, 0, b.getNumSamples(), 0, true, true);
        peak = b.getMagnitude (0, b.getNumSamples());
    }

    rep.check (wrote && sliced.ok && (int) sliced.value["slices"] == 1 && peak > 0.2f,
               "a fatia única toca o golpe desde o começo, sem o início do canal: "_t + sliced.value["slices"].toString()
                   + " fatia(s), pico " + juce::String (peak, 2));

    app.run ("project.new");
}

} // namespace whynot::selftest
