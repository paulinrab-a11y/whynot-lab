// Autoteste (29/12, leva 30): os valores do sampler vão e voltam do .wnl sem mudar. O start ia com 4 casas, o tune
// com 2, o rootCents com 1 (e o ataque, o decaimento, o sustain e a queda de tom com 1 a 3): reabrir o projeto mudava
// o som (o start 0,123456 de um sample de 10 s anda 19 amostras).

#include "SelfTestKit.h"
#include "../../model/WnlFormat.h"

namespace whynot::selftest
{

void runSamplerDecimalsSelfTest (SelfTestContext& ctx)
{
    auto& rep = ctx.rep;
    auto& app = ctx.app;
    auto& model = ctx.model;

    rep.section ("Sampler no .wnl sem perder casas (29/12)"_t);

    // um sample curto qualquer (0,1 s de seno)
    juce::AudioBuffer<float> tone (1, 4800);

    for (int i = 0; i < tone.getNumSamples(); ++i)
        tone.setSample (0, i, 0.5f * (float) std::sin (juce::MathConstants<double>::twoPi * 220.0 * i / 48000.0));

    const auto wav = ctx.work.getChildFile ("casas.wav");
    wav.deleteFile();

    if (std::unique_ptr<juce::OutputStream> stream (wav.createOutputStream().release()); stream != nullptr)
    {
        juce::WavAudioFormat format;

        if (auto writer = format.createWriterFor (stream, juce::AudioFormatWriterOptions{}.withSampleRate (48000.0).withNumChannels (1).withBitsPerSample (24)))
            writer->writeFromAudioSampleBuffer (tone, 0, tone.getNumSamples());
    }

    app.run ("project.new");
    const auto ch = app.run ("channel.addSampler", args ({ { "path", wav.getFullPathName() }, { "detectRoot", false } })).value["channel"].toString();
    const auto set = app.run ("channel.setSampler", args ({ { "channel", ch }, { "start", 0.123456 }, { "tune", 0.125 }, { "rootCents", 12.34 },
                                                            { "attackMs", 3.25 }, { "decayMs", 120.45 }, { "sustain", 0.6789 },
                                                            { "pitchDrop", 1.234 }, { "pitchDropMs", 33.33 } }));
    const auto* was = model.get().findChannel (ch);
    const auto json = wnl::toJson (model.get());
    Project back;
    const bool read = wnl::fromJson (json, back).wasOk();
    const auto* now = back.findChannel (ch);
    juce::String drift;

    if (was != nullptr && now != nullptr)
    {
        auto same = [&drift] (const char* name, float a, float b)
        {
            if (std::abs (a - b) > 1.0e-5f)
                drift << name << " " << juce::String (a, 6) << " -> " << juce::String (b, 6) << "; ";
        };

        same ("start", was->start, now->start);
        same ("tune", was->tune, now->tune);
        same ("rootCents", was->rootCents, now->rootCents);
        same ("attackMs", was->attackMs, now->attackMs);
        same ("decayMs", was->decayMs, now->decayMs);
        same ("sustain", was->sustain, now->sustain);
        same ("pitchDrop", was->pitchDrop, now->pitchDrop);
        same ("pitchDropMs", was->pitchDropMs, now->pitchDropMs);
    }

    rep.check (set.ok && read && was != nullptr && now != nullptr && drift.isEmpty() && json == wnl::toJsonReference (model.get()),
               "salvar e reabrir dá os mesmos valores do sampler (e os dois escritores iguais): "_t + (drift.isEmpty() ? juce::String ("iguais") : drift)
                   + (set.ok ? juce::String() : " " + set.error));

    app.run ("project.new");
}

} // namespace whynot::selftest
