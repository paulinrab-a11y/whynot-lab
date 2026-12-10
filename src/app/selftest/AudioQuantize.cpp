// Autoteste de quantizar áudio (10/12; docs/pesquisa-comunidade-2026-12.md item 11): audio.quantize picota o bloco
// nos ataques e puxa cada pedaço para a grade (com força); o export toca os ataques na grade. Captura sem janela
// (quantizar-audio.png).

#include "SelfTestKit.h"
#include "../../ui/Playlist.h"
#include "../../ui/Theme.h"

namespace whynot::selftest
{

void runAudioQuantizeSelfTest (SelfTestContext& ctx)
{
    auto& rep = ctx.rep;
    auto& app = ctx.app;
    auto& model = ctx.model;
    const auto work = ctx.work.getChildFile ("quantizar");
    work.createDirectory();
    constexpr double rate = 48000.0;

    rep.section ("Quantizar áudio (pesquisa da comunidade, 10/12)"_t);

    // 2 s com 4 batidas curtas (1 kHz, 30 ms, caindo): uma no começo e três fora da grade de 1/16 a 120 BPM
    const double hits[] = { 0.0, 0.53, 1.04, 1.46 };
    juce::AudioBuffer<float> b (1, (int) (2.0 * rate));
    b.clear();

    for (double at : hits)
        for (int i = 0; i < (int) (0.03 * rate); ++i)
            b.setSample (0, (int) (at * rate) + i,
                         (float) (0.8 * std::exp (-i / (0.008 * rate)) * std::sin (juce::MathConstants<double>::twoPi * 1000.0 * i / rate)));

    const auto wav = work.getChildFile ("batidas.wav");
    wav.deleteFile();

    if (auto stream = std::unique_ptr<juce::OutputStream> (wav.createOutputStream().release()))
    {
        juce::WavAudioFormat format;
        if (auto w = format.createWriterFor (stream, juce::AudioFormatWriterOptions{}.withSampleRate (rate).withNumChannels (1).withBitsPerSample (24)))
            w->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
    }

    auto setUp = [&]
    {
        app.run ("project.new");
        app.run ("transport.setBpm", args ({ { "bpm", 120.0 } }));
        app.run ("transport.setSongMode", args ({ { "on", true } }));
        return app.run ("playlist.addItem", args ({ { "kind", "audio" }, { "path", wav.getFullPathName() }, { "track", 1 }, { "start", 0 } }))
            .value["item"].toString();
    };

    auto startsOf = [&model] (const juce::var& ids)
    {
        juce::StringArray out;

        if (auto* list = ids.getArray())
            for (auto& id : *list)
                if (const auto* it = model.get().findItem (id.toString()))
                    out.add (juce::String (it->start));

        return out.joinIntoString (" ");
    };

    // força 100: 0,53 / 1,04 / 1,46 s vão para 0,5 / 1,0 / 1,5 s (1, 2 e 3 tempos)
    auto id = setUp();
    const auto q = app.run ("audio.quantize", args ({ { "item", id } }));
    const auto got = startsOf (q.value["items"]);
    const auto want = juce::String ("0 ") + juce::String (ticksPerBeat) + " " + juce::String (2 * ticksPerBeat) + " " + juce::String (3 * ticksPerBeat);
    rep.check (q.ok && (int) q.value["moved"] == 3 && got == want,
               "4 pedaços; os 3 ataques fora da grade vão para ela (começos em ticks: "_t + got + ", espera " + want + ")"
                   + (q.ok ? juce::String() : ": " + q.error));

    // nenhum pedaço passa do começo do seguinte nem do trecho dele no arquivo (não toca o ataque do vizinho)
    bool apart = true;
    int lastEnd = 0;
    double fileEnd = 0.0;

    if (auto* list = q.value["items"].getArray())
        for (auto& pid : *list)
            if (const auto* it = model.get().findItem (pid.toString()))
            {
                apart = apart && it->start >= lastEnd && it->offsetSeconds >= fileEnd - 1.0e-6;
                lastEnd = it->end();
                fileEnd = it->offsetSeconds + ticksToSeconds (it->length, 120.0);
            }

    rep.check (apart && lastEnd <= secondsToTicks (2.0, 120.0),
               "os pedaços não se sobrepõem e nenhum toca o trecho do vizinho no arquivo"_t);

    // no export, cada ataque cai na grade
    const auto render = work.getChildFile ("quantizado.wav");
    app.run ("project.exportWav", args ({ { "path", render.getFullPathName() }, { "what", "song" } }));
    const auto heard = readWav (render);
    juce::StringArray errors;
    float worst = 0.0f;

    for (double target : { 0.5, 1.0, 1.5 })
    {
        int found = -1;

        for (int i = (int) ((target - 0.06) * heard.sampleRate); heard.valid && i < (int) ((target + 0.06) * heard.sampleRate) && i < heard.buffer.getNumSamples(); ++i)
            if (std::abs (heard.buffer.getSample (0, i)) > 0.02f) { found = i; break; }

        const float ms = found < 0 ? 999.0f : (float) ((found / heard.sampleRate - target) * 1000.0);
        worst = juce::jmax (worst, std::abs (ms));
        errors.add (juce::String (ms, 1));
    }

    rep.check (worst < 6.0f, "no export os ataques tocam na grade (erro em ms: "_t + errors.joinIntoString (", ") + ")");

    // a tela
    {
        theme::LookAndFeel laf;
        juce::Component host;   // fora da área de trabalho: não rouba o foco de ninguém
        host.setLookAndFeel (&laf);
        host.setSize (900, 260);
        Playlist list (app);
        host.addAndMakeVisible (list);
        list.setBounds (host.getLocalBounds());
        list.refresh (model.get());
        const auto png = ctx.work.getChildFile ("quantizar-audio.png");
        const auto image = juce::SoftwareImageType().convert (host.createComponentSnapshot (host.getLocalBounds(), true, 1.0f));
        png.deleteFile();
        bool saved = false;

        if (juce::FileOutputStream out (png); out.openedOk())
            saved = juce::PNGImageFormat().writeImageToStream (image, out);

        rep.check (saved, "captura da playlist com os pedaços na grade (quantizar-audio.png)"_t);
        host.removeChildComponent (&list);
        host.setLookAndFeel (nullptr);
    }

    rep.check (app.run ("edit.undo").ok && model.get().playlistItems.size() == 1, "um Ctrl+Z volta o bloco inteiro"_t);

    // força 50: 0,53 s anda metade do caminho (0,515 s)
    id = setUp();
    const auto half = app.run ("audio.quantize", args ({ { "item", id }, { "strength", 50 } }));
    const auto* second = half.value["items"].getArray() != nullptr && half.value["items"].getArray()->size() > 1
                             ? model.get().findItem ((*half.value["items"].getArray())[1].toString()) : nullptr;
    const double secondAt = second != nullptr ? ticksToSeconds (second->start, 120.0) : -1.0;
    rep.check (half.ok && std::abs (secondAt - 0.515) < 0.006, "força 50: o ataque de 0,53 s vai para "_t + juce::String (secondAt, 3) + " s (espera 0,515)");

    rep.check (! app.run ("audio.quantize", args ({ { "item", id }, { "grid", "1/5" } })).ok
                   && ! app.run ("audio.quantize", args ({ { "item", "nada" } })).ok,
               "grade desconhecida e bloco que não existe são recusados"_t);
    app.run ("project.new");
}

} // namespace whynot::selftest
