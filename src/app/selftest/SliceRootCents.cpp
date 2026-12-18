// Autoteste (29/12, leva 30): as fatias tocam no tom original do sample. O rootCents (o quanto o sample está fora
// da nota raiz) entrava também nas fatias, que nem usam a nota raiz: um loop fatiado num canal com +40 cents
// tocava desafinado e 2,3% mais lento, fora do lugar contra as notas do piano roll.

#include "SelfTestKit.h"

namespace whynot::selftest
{

void runSliceRootCentsSelfTest (SelfTestContext& ctx)
{
    auto& rep = ctx.rep;
    auto& app = ctx.app;

    rep.section ("Fatias sem o desvio da nota raiz (29/12)"_t);

    // 1 s de seno, com 4 golpes (um a cada 0,25 s) para o fatiador achar
    const double rate = 48000.0;
    juce::AudioBuffer<float> loop (1, (int) rate);

    for (int i = 0; i < loop.getNumSamples(); ++i)
    {
        const double inHit = std::fmod (i / rate, 0.25);
        loop.setSample (0, i, (float) (0.7 * std::exp (-inHit * 12.0) * std::sin (juce::MathConstants<double>::twoPi * 330.0 * i / rate)));
    }

    const auto wav = ctx.work.getChildFile ("fatias-cents.wav");
    wav.deleteFile();

    if (std::unique_ptr<juce::OutputStream> stream (wav.createOutputStream().release()); stream != nullptr)
    {
        juce::WavAudioFormat format;

        if (auto writer = format.createWriterFor (stream, juce::AudioFormatWriterOptions{}.withSampleRate (rate).withNumChannels (1).withBitsPerSample (24)))
            writer->writeFromAudioSampleBuffer (loop, 0, loop.getNumSamples());
    }

    app.run ("project.new");
    const auto ch = app.run ("channel.addSampler", args ({ { "path", wav.getFullPathName() }, { "detectRoot", false } })).value["channel"].toString();
    const auto sliced = app.run ("channel.slice", args ({ { "channel", ch }, { "mode", "attack" } }));
    app.run ("pianoroll.addNotes", args ({ { "channel", ch }, { "notes", juce::Array<juce::var> { args ({ { "t", 0 }, { "len", 960 }, { "key", 61 } }) } } }));

    auto render = [&] (double cents, const char* name)
    {
        app.run ("channel.setSampler", args ({ { "channel", ch }, { "rootCents", cents } }));
        const auto f = ctx.work.getChildFile (name);
        f.deleteFile();
        app.run ("project.exportWav", args ({ { "path", f.getFullPathName() }, { "loops", 1 }, { "what", "pattern" } }));
        return readWav (f);
    };

    const auto plain = render (0.0, "fatias-cents-0.wav");
    const auto off = render (40.0, "fatias-cents-40.wav");
    const float diff = plain.valid && off.valid ? maxDiff (plain, off) : 1.0f;

    rep.check (sliced.ok && (int) sliced.value["slices"] >= 2 && peakDb (plain) > -30.0f && diff < 1.0e-4f,
               "a fatia 2 toca igual com o canal a 0 e a +40 cents (diferença máx. "_t + juce::String (diff, 6) + ", "
                   + sliced.value["slices"].toString() + " fatias)");

    app.run ("project.new");
}

} // namespace whynot::selftest
