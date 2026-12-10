// Autoteste da porta (10/12; docs/fl-x-whynot-2026-12.md, "Porta notes"): channel.setGlide porta liga o glide em
// toda nota que encosta na anterior, sem marcar slide nota a nota.
// - nota ligada (encostada ou por cima) com porta soa igual, amostra por amostra, à mesma nota com slide marcado;
// - depois de uma pausa a porta não desliza: igual ao canal sem porta;
// - ligar a porta liga o mono; desfazer volta; o .wnl grava "porta" só quando ligada e reabre igual.

#include "SelfTestKit.h"
#include "../../model/WnlFormat.h"

namespace whynot::selftest
{

void runPortaGlideSelfTest (SelfTestContext& ctx)
{
    auto& rep = ctx.rep;
    auto& app = ctx.app;
    auto& model = ctx.model;
    const auto& work = ctx.work;

    rep.section ("Porta: glide em toda nota ligada (pesquisa FL x WHYNOT, 10/12)"_t);

    // um seno de 220 Hz de 3 s: a nota segura o tempo todo, e o glide aparece na altura
    const auto file = work.getChildFile ("porta_220.wav");
    {
        constexpr double rate = 48000.0;
        juce::AudioBuffer<float> buf (1, (int) (3.0 * rate));

        for (int i = 0; i < buf.getNumSamples(); ++i)
            buf.setSample (0, i, (float) (0.4 * std::sin (juce::MathConstants<double>::twoPi * 220.0 * i / rate)));

        file.deleteFile();
        std::unique_ptr<juce::OutputStream> stream (file.createOutputStream().release());
        juce::WavAudioFormat wav;
        auto writer = wav.createWriterFor (stream, juce::AudioFormatWriterOptions{}.withSampleRate (rate).withNumChannels (1).withBitsPerSample (24));
        rep.check (writer != nullptr && writer->writeFromAudioSampleBuffer (buf, 0, buf.getNumSamples()), "WAV de teste (seno de 220 Hz)"_t);
    }

    juce::String id;
    int renders = 0;

    const auto render = [&]
    {
        const auto f = work.getChildFile ("porta_" + juce::String (++renders) + ".wav");
        app.run ("project.exportWav", args ({ { "path", f.getFullPathName() }, { "loops", 1 }, { "what", "pattern" } }));
        return readWav (f);
    };

    // projeto novo com um sampler mono de glide 120 ms e as notas dadas
    const auto build = [&] (const juce::Array<juce::var>& notes, bool porta)
    {
        app.run ("project.new");
        const auto added = app.run ("channel.addSampler", args ({ { "path", file.getFullPathName() }, { "name", "Porta" }, { "rootKey", 57 }, { "detectRoot", false } }));
        id = added.value["channel"].toString();
        app.run ("channel.setOneShot", args ({ { "channel", id }, { "on", false } }));
        app.run ("channel.setMono", args ({ { "channel", id }, { "on", true } }));
        app.run ("channel.setGlide", args ({ { "channel", id }, { "ms", 120 }, { "porta", porta } }));
        app.run ("pianoroll.addNotes", args ({ { "channel", id }, { "notes", notes }, { "unit", "beats" } }));
        return render();
    };

    const auto ch = [&] { return model.get().findChannel (id); };

    // 1) encostadas: a segunda começa onde a primeira acaba
    const auto touchingPorta = build ({ noteVar (0, 1, 57, false), noteVar (1, 1, 64, false) }, true);
    const auto touchingSlide = build ({ noteVar (0, 1, 57, false), noteVar (1, 1, 64, true) }, false);
    const auto touchingPlain = build ({ noteVar (0, 1, 57, false), noteVar (1, 1, 64, false) }, false);
    rep.check (touchingPorta.valid && maxDiff (touchingPorta, touchingSlide) == 0.0f,
               "nota encostada com porta = a mesma nota com slide, amostra por amostra"_t);
    rep.check (maxDiff (touchingPorta, touchingPlain) > 0.01f,
               "e é outro som que o canal sem porta (diferença "_t + juce::String (maxDiff (touchingPorta, touchingPlain), 3) + ")");

    // 2) por cima: a segunda entra antes de a primeira acabar
    const auto overPorta = build ({ noteVar (0, 2, 57, false), noteVar (1, 1, 64, false) }, true);
    const auto overSlide = build ({ noteVar (0, 2, 57, false), noteVar (1, 1, 64, true) }, false);
    rep.check (overPorta.valid && maxDiff (overPorta, overSlide) == 0.0f, "nota por cima com porta = com slide"_t);

    // 3) depois de uma pausa: a porta não desliza (nem segura a nota anterior pela pausa)
    const auto gapPorta = build ({ noteVar (0, 1, 57, false), noteVar (2, 1, 64, false) }, true);
    const auto gapPlain = build ({ noteVar (0, 1, 57, false), noteVar (2, 1, 64, false) }, false);
    rep.check (gapPorta.valid && maxDiff (gapPorta, gapPlain) == 0.0f, "depois de uma pausa a porta não desliza: igual ao canal sem porta"_t);

    // 4) o comando: a porta liga o mono; desfazer volta
    app.run ("channel.setMono", args ({ { "channel", id }, { "on", false } }));
    const auto on = app.run ("channel.setGlide", args ({ { "channel", id }, { "porta", true } }));
    rep.check (on.ok && ch()->porta && ch()->mono && (bool) on.value["mono"], "channel.setGlide porta true liga a porta e o mono"_t);
    app.run ("edit.undo");
    rep.check (! ch()->porta && ! ch()->mono, "desfazer volta a porta e o mono de antes"_t);

    // 5) .wnl: o campo só aparece ligado, e reabre igual
    rep.check (! wnl::toJson (model.get()).contains ("\"porta\""), "sem porta: o .wnl não ganha campo novo"_t);
    app.run ("channel.setGlide", args ({ { "channel", id }, { "porta", true } }));
    {
        const auto wnl = work.getChildFile ("Porta Teste").getChildFile ("Porta Teste.wnl");
        const auto before = render();
        rep.check (wnl::toJson (model.get()).contains ("\"porta\"") && app.run ("project.save", args ({ { "path", wnl.getFullPathName() } })).ok,
                   "o .wnl grava porta"_t);
        app.run ("project.new");
        rep.check (app.run ("project.open", args ({ { "path", wnl.getFullPathName() } })).ok && ch() != nullptr && ch()->porta && ch()->mono,
                   "reabre com a porta ligada"_t);
        rep.check (ch() != nullptr && maxDiff (before, render()) < 1.0e-4f, "e soa igual depois de reabrir"_t);
    }

    app.run ("project.new");
}

} // namespace whynot::selftest
