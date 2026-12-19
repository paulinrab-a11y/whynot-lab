// Autoteste (30/12, leva 32): exportar OGG de uma mixagem acima de 0 dBFS. O WAV do meio é em float e ninguém procurava
// o clipe: o WAV e o FLAC avisavam, o OGG saía sem aviso (e o player corta acima de 0 dB ao tocar).

#include "SelfTestKit.h"
#include "ExportWait.h"

namespace whynot::selftest
{

namespace
{
    // um som de 3 s no primeiro passo de um padrão de 1 compasso (1,71 s a 140 BPM): ele toca além do último bloco
    juce::String setupLongSound (SelfTestContext& ctx, const juce::String& name)
    {
        auto& app = ctx.app;
        const double rate = 48000.0;
        juce::AudioBuffer<float> b (2, (int) (3.0 * rate));

        for (int c = 0; c < 2; ++c)
            for (int i = 0; i < b.getNumSamples(); ++i)
                b.setSample (c, i, (float) (0.5 * std::sin (juce::MathConstants<double>::twoPi * 220.0 * i / rate)));

        const auto wav = ctx.work.getChildFile (name);
        wav.deleteFile();

        if (std::unique_ptr<juce::OutputStream> stream (wav.createOutputStream().release()); stream != nullptr)
        {
            juce::WavAudioFormat format;

            if (auto w = format.createWriterFor (stream, juce::AudioFormatWriterOptions{}.withSampleRate (rate).withNumChannels (2).withBitsPerSample (24)))
                w->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
        }

        app.run ("project.new");
        app.run ("transport.setBpm", args ({ { "bpm", 140.0 } }));
        const auto added = app.run ("channel.addSampler", args ({ { "path", wav.getFullPathName() }, { "detectRoot", false } }));
        app.run ("steps.set", args ({ { "channel", added.value["channel"].toString() }, { "index", 0 }, { "on", true } }));
        app.run ("playlist.addItem", args ({ { "track", 1 }, { "start", 0 }, { "unit", "bars" } }));
        app.run ("mixer.setSolo", args ({ { "track", added.value["mixerTrack"].toString() }, { "on", true } }));
        return added.value["mixerTrack"].toString();
    }
}

void runOggClipWarningSelfTest (SelfTestContext& ctx)
{
    auto& rep = ctx.rep;
    auto& app = ctx.app;

    rep.section ("OGG estourado avisa (30/12)"_t);

    const auto track = setupLongSound (ctx, "ogg-estourado-3s.wav");
    app.run ("mixer.setVolume", args ({ { "track", "mx_master" }, { "db", 6.0 } }));
    app.run ("mixer.setVolume", args ({ { "track", track }, { "db", 6.0 } }));

    const auto out = ctx.work.getChildFile ("estourado.ogg");
    out.deleteFile();
    const auto started = app.run ("project.exportOgg", args ({ { "path", out.getFullPathName() }, { "what", "song" }, { "background", true } }));
    const auto st = started.ok ? waitBackgroundExport (app, 60.0) : juce::var();

    rep.check (started.ok && (bool) st["ok"] && out.existsAsFile() && st["warning"].toString().contains ("passou de 0 dB"),
               "o OGG que passou de 0 dB sai com o aviso: \""_t + st["warning"].toString().substring (0, 60) + "\"");
    app.run ("project.new");
}

} // namespace whynot::selftest
