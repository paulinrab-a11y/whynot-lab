// Autoteste (30/12, leva 32): exportar um trecho da régua que passa do último bloco (o jeito natural de pegar o reverb
// do fim). O trecho era cortado no fim do bloco: a seleção de 2 compassos saía com 1, e o som cortado.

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

void runExportRangeTailSelfTest (SelfTestContext& ctx)
{
    auto& rep = ctx.rep;
    auto& app = ctx.app;

    rep.section ("Exportar um trecho que passa do último bloco (30/12)"_t);

    setupLongSound (ctx, "trecho-cauda-3s.wav");
    const auto out = ctx.work.getChildFile ("trecho-cauda.wav");
    out.deleteFile();
    const auto started = app.run ("project.exportWav", args ({ { "path", out.getFullPathName() }, { "what", "song" }, { "background", true },
                                                               { "from", 0 }, { "to", 2 * ticksPerBar4 } }));
    const auto st = started.ok ? waitBackgroundExport (app, 60.0) : juce::var();
    const auto wav = readWav (out);
    const double seconds = wav.valid ? wav.buffer.getNumSamples() / wav.sampleRate : 0.0;
    const double bar = 4.0 * 60.0 / 140.0;

    // o som ainda toca em 2,5 s (ele vai até 3 s), depois do fim do bloco (1,71 s)
    const int at = (int) (2.5 * (wav.valid ? wav.sampleRate : 48000.0));
    const float late = wav.valid && at + 4800 <= wav.buffer.getNumSamples() ? wav.buffer.getMagnitude (0, at, 4800) : 0.0f;

    rep.check (started.ok && (bool) st["ok"] && std::abs (seconds - 2.0 * bar) < 0.01 && late > 0.1f,
               "os compassos 1 e 2, com o bloco só no 1: o arquivo tem "_t + juce::String (seconds, 2) + " s (esperado "
                   + juce::String (2.0 * bar, 2) + ") e o som segue em 2,5 s (pico " + juce::String (late, 2) + ")");
}

// (31/12, leva 33) o export direto (sem background: a IA, o MCP e o --render) saía cortado no fim do último bloco e
// jogava fora o aviso do clipe; o de fundo já tinha os dois
void runExportDirectTailSelfTest (SelfTestContext& ctx)
{
    auto& rep = ctx.rep;
    auto& app = ctx.app;

    rep.section ("Exportar sem background: a cauda e o aviso do clipe (31/12)"_t);

    const auto track = setupLongSound (ctx, "direto-cauda-3s.wav");
    const auto out = ctx.work.getChildFile ("direto-cauda.wav");
    out.deleteFile();
    const auto plain = app.run ("project.exportWav", args ({ { "path", out.getFullPathName() }, { "what", "song" } }));
    const auto wav = readWav (out);
    const double seconds = wav.valid ? wav.buffer.getNumSamples() / wav.sampleRate : 0.0;
    rep.check (plain.ok && seconds > 2.95 && seconds < 3.2 && plain.value["warning"].toString().isEmpty(),
               "o WAV direto da música vai até o som acabar: "_t + juce::String (seconds, 2) + " s (o bloco tem 1,71 s, o som 3 s), sem aviso");

    const auto stems = ctx.work.getChildFile ("direto-stems");
    stems.deleteRecursively();
    const auto st = app.run ("project.exportStems", args ({ { "folder", stems.getFullPathName() }, { "what", "song" } }));
    const auto* stemFiles = st.value["files"].getArray();
    const auto stem = stemFiles != nullptr && ! stemFiles->isEmpty() ? readWav (juce::File ((*stemFiles)[0]["path"].toString())) : Audio {};
    const double stemSeconds = stem.valid ? stem.buffer.getNumSamples() / stem.sampleRate : 0.0;
    rep.check (st.ok && stemSeconds > 2.95, "o stem direto também leva a cauda: "_t + juce::String (stemSeconds, 2) + " s");

    app.run ("mixer.setVolume", args ({ { "track", "mx_master" }, { "db", 6.0 } }));
    app.run ("mixer.setVolume", args ({ { "track", track }, { "db", 6.0 } }));
    const auto hot = app.run ("project.exportWav", args ({ { "path", ctx.work.getChildFile ("direto-estourado.wav").getFullPathName() }, { "what", "song" } }));
    const auto hotOgg = app.run ("project.exportOgg", args ({ { "path", ctx.work.getChildFile ("direto-estourado.ogg").getFullPathName() }, { "what", "song" } }));
    rep.check (hot.ok && hot.value["warning"].toString().contains ("passou de 0 dB") && hotOgg.ok && hotOgg.value["warning"].toString().contains ("passou de 0 dB"),
               "o WAV e o OGG diretos que passaram de 0 dB voltam com o aviso: \""_t + hot.value["warning"].toString().substring (0, 50)
                   + "\" / \"" + hotOgg.value["warning"].toString().substring (0, 20) + "\"");
    app.run ("project.new");
}

} // namespace whynot::selftest
