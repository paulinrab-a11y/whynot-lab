// Fluidez (25/12): medida, sem meta, dos comandos que o usuário dispara num áudio longo e que ainda leem ou
// analisam o arquivo na thread da tela. Um beat de 4 min (estéreo, 44,1 kHz, bumbo a 120 BPM sobre um tom). Cada
// rodada usa uma cópia nova do arquivo, para nada vir de um cache por caminho. Sai uma linha por comando, com a
// mediana de 3; os que passam de 50 ms vão para o fundo, um por PR.

#include "SelfTestKit.h"

#include <algorithm>
#include <vector>

namespace whynot::selftest
{

namespace
{
    double nowMs()   { return juce::Time::getMillisecondCounterHiRes(); }

    bool writeBeat (const juce::File& file)
    {
        constexpr double rate = 44100.0;
        const int n = (int) (rate * 240.0);
        const int beat = (int) (rate * 0.5);   // 120 BPM
        juce::AudioBuffer<float> b (2, n);

        for (int i = 0; i < n; ++i)
        {
            const int k = i % beat;
            const double kick = k < 4000 ? 0.8 * std::sin (juce::MathConstants<double>::twoPi * 60.0 * k / rate) * std::exp (-k / 600.0) : 0.0;
            const auto v = (float) (kick + 0.15 * std::sin (juce::MathConstants<double>::twoPi * 220.0 * i / rate));
            b.setSample (0, i, v);
            b.setSample (1, i, v);
        }

        file.getParentDirectory().createDirectory();
        file.deleteFile();
        std::unique_ptr<juce::OutputStream> out (file.createOutputStream().release());
        juce::WavAudioFormat wav;
        auto w = wav.createWriterFor (out, juce::AudioFormatWriterOptions{}.withSampleRate (rate).withNumChannels (2).withBitsPerSample (16));
        return w != nullptr && w->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
    }
}

void runAudioOnUiMeasureSelfTest (SelfTestContext& ctx)
{
    auto& rep = ctx.rep;
    auto& app = ctx.app;
    auto& model = ctx.model;
    rep.section ("Fluidez: medida dos comandos que leem áudio longo na tela (25/12)"_t);

    const auto folder = ctx.work.getChildFile ("fluidez-audio-longo");
    folder.deleteRecursively();
    const auto source = folder.getChildFile ("beat longo.wav");
    const bool made = writeBeat (source);
    rep.check (made, "beat de 4 min (estéreo, 44,1 kHz, 120 BPM) gravado"_t);

    if (! made)
        return;

    app.getProjector().setAsyncSampleLoads (true);   // como no app com janela
    int copies = 0;
    auto freshCopy = [&]
    {
        const auto f = folder.getChildFile ("c" + juce::String (++copies)).getChildFile ("beat longo.wav");
        f.getParentDirectory().createDirectory();
        source.copyFileTo (f);
        return f;
    };

    // o bloco de áudio de uma cópia nova na playlist (sem medir), para os comandos de bloco
    auto newItem = [&]
    {
        app.run ("project.new");
        const auto r = app.run ("playlist.addItem", args ({ { "path", freshCopy().getFullPathName() }, { "track", 1 }, { "start", 0 } }));
        return r.ok && ! model.get().playlistItems.empty() ? model.get().playlistItems.back().id : juce::String();
    };

    // um sampler com uma cópia nova, sem análise (sem medir), para os comandos de canal
    auto newChannel = [&]
    {
        app.run ("project.new");
        app.run ("channel.addSampler", args ({ { "path", freshCopy().getFullPathName() }, { "detectRoot", false }, { "detectRole", false } }));
        return model.get().channels.empty() ? juce::String() : model.get().channels.back().id;
    };

    auto measure = [&] (const juce::String& what, const std::function<juce::String()>& prepare,
                        const std::function<CommandResult (const juce::String&)>& run)
    {
        std::vector<double> times;
        juce::String error;

        for (int i = 0; i < 3; ++i)
        {
            const auto id = prepare();
            const auto t0 = nowMs();
            const auto r = run (id);
            times.push_back (nowMs() - t0);

            if (! r.ok)
                error = r.error;
        }

        std::sort (times.begin(), times.end());
        rep.check (error.isEmpty(), "medida: "_t + what + ": " + juce::String (times[1], 1) + " ms de tela parada (mediana de 3; "
                                        + juce::String (times[0], 1) + " a " + juce::String (times[2], 1) + ")"
                                        + (error.isNotEmpty() ? " - falhou: " + error : juce::String()));
    };

    measure ("arrastar o beat de 4 min para a playlist (playlist.addItem)"_t, [&] { app.run ("project.new"); return freshCopy().getFullPathName(); },
             [&] (const juce::String& path) { return app.run ("playlist.addItem", args ({ { "path", path }, { "track", 1 }, { "start", 0 } })); });
    measure ("normalizar o bloco (audio.normalize)"_t, newItem,
             [&] (const juce::String& id) { return app.run ("audio.normalize", args ({ { "item", id } })); });
    measure ("inverter o bloco (audio.reverse)"_t, newItem,
             [&] (const juce::String& id) { return app.run ("audio.reverse", args ({ { "item", id } })); });
    measure ("detectar o BPM do bloco (audio.detectBpm)"_t, newItem,
             [&] (const juce::String& id) { return app.run ("audio.detectBpm", args ({ { "item", id } })); });
    measure ("fatiar o sampler de 4 min (channel.slice)"_t, newChannel,
             [&] (const juce::String& id) { return app.run ("channel.slice", args ({ { "channel", id } })); });
    measure ("achar a nota do sampler de 4 min (channel.detectRoot)"_t, newChannel,
             [&] (const juce::String& id) { return app.run ("channel.detectRoot", args ({ { "channel", id } })); });

    app.run ("project.new");
    app.getProjector().setAsyncSampleLoads (false);
    folder.deleteRecursively();
}

} // namespace whynot::selftest
