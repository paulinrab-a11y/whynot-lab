// Autoteste (29/12, leva 31): browser.find depois que um som mudou no disco. A leitura guardada (BPM, duração, tipo)
// valia para sempre: o arquivo exportado de novo continuava aparecendo com os dados do antigo, e nunca voltava para a fila.

#include "SelfTestKit.h"

namespace whynot::selftest
{

void runBrowserFindStaleSelfTest (SelfTestContext& ctx)
{
    auto& rep = ctx.rep;
    auto& app = ctx.app;

    rep.section ("Navegador com som que mudou no disco (29/12)"_t);

    const auto folder = ctx.work.getChildFile ("navegador-mudou");
    folder.deleteRecursively();
    folder.createDirectory();
    const auto file = folder.getChildFile ("som-mudou.wav");

    auto write = [&file] (double seconds, double hz)
    {
        const double rate = 48000.0;
        juce::AudioBuffer<float> b (1, (int) (seconds * rate));

        for (int i = 0; i < b.getNumSamples(); ++i)
            b.setSample (0, i, (float) (0.3 * std::sin (juce::MathConstants<double>::twoPi * hz * i / rate)));

        file.deleteFile();

        if (std::unique_ptr<juce::OutputStream> stream (file.createOutputStream().release()); stream != nullptr)
        {
            juce::WavAudioFormat format;

            if (auto w = format.createWriterFor (stream, juce::AudioFormatWriterOptions{}.withSampleRate (rate).withNumChannels (1).withBitsPerSample (24)))
                w->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
        }
    };

    write (0.2, 440.0);
    const auto first = app.run ("browser.info", args ({ { "path", file.getFullPathName() }, { "wait", true } }));

    // o mesmo nome, outro som (4 s, outro tamanho)
    write (4.0, 220.0);
    const auto found = app.run ("browser.find", args ({ { "folder", folder.getFullPathName() }, { "text", "som-mudou" }, { "kind", "oneshot" } }));
    bool stale = false;

    if (auto* sounds = found.value["sounds"].getArray())
        for (auto& s : *sounds)
            stale = stale || std::abs ((double) s["seconds"] - 0.2) < 0.05;

    rep.check (first.ok && std::abs ((double) first.value["seconds"] - 0.2) < 0.05 && found.ok && ! stale && (int) found.value["pending"] >= 1,
               "o som exportado de novo volta para a fila em vez de aparecer com a leitura velha (pendentes: "_t
                   + found.value["pending"].toString() + (stale ? ", com a duração velha de 0,2 s)" : ")"));
}

} // namespace whynot::selftest
