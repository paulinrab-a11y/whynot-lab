// Autoteste do filtro do sampler (10/12; docs/fl-x-whynot-2026-12.md 2.1, a aba do instrumento do canal):
// - channel.setSampler filterHz e filterReso: limites, desfazer;
// - o som: aberto sai igual, amostra por amostra, ao canal sem filtro; com o corte em 800 Hz os 6 kHz caem e os
//   200 Hz ficam; com ressonância alta o som continua finito e sem estouro;
// - o .wnl grava os campos só quando o filtro foi mexido e reabre igual;
// - o painel do sampler com o grupo FILTRO (captura).

#include "SelfTestKit.h"
#include "../../model/WnlFormat.h"
#include "../../ui/SamplerPanel.h"
#include "../../ui/Theme.h"

namespace whynot::selftest
{

namespace
{
    // Nível de uma frequência no canal 0 entre t0 e t1 (Goertzel), em dB relativos.
    double levelDb (const Audio& a, double hz, double t0, double t1)
    {
        if (! a.valid || a.buffer.getNumSamples() == 0)
            return -200.0;

        const int from = juce::jlimit (0, a.buffer.getNumSamples(), (int) (t0 * a.sampleRate));
        const int to = juce::jlimit (from, a.buffer.getNumSamples(), (int) (t1 * a.sampleRate));
        const double w = juce::MathConstants<double>::twoPi * hz / a.sampleRate, coeff = 2.0 * std::cos (w);
        double s1 = 0.0, s2 = 0.0;
        const auto* x = a.buffer.getReadPointer (0);

        for (int i = from; i < to; ++i)
        {
            const double s0 = x[i] + coeff * s1 - s2;
            s2 = s1;
            s1 = s0;
        }

        const double power = s1 * s1 + s2 * s2 - coeff * s1 * s2;
        return 10.0 * std::log10 (power / juce::jmax (1, to - from) + 1.0e-30);
    }

    bool allFinite (const Audio& a)
    {
        for (int ch = 0; ch < a.buffer.getNumChannels(); ++ch)
            for (int i = 0; i < a.buffer.getNumSamples(); ++i)
                if (! std::isfinite (a.buffer.getSample (ch, i)))
                    return false;

        return a.valid;
    }
}

void runSamplerFilterSelfTest (SelfTestContext& ctx)
{
    auto& rep = ctx.rep;
    auto& app = ctx.app;
    auto& model = ctx.model;
    const auto& work = ctx.work;

    rep.section ("Filtro do sampler (pesquisa FL x WHYNOT, 10/12)"_t);
    app.run ("project.new");

    // um sample com um grave (200 Hz) e um agudo (6 kHz) do mesmo tamanho
    const auto file = work.getChildFile ("filtro_200_6000.wav");
    {
        constexpr double rate = 48000.0;
        juce::AudioBuffer<float> buf (1, (int) (1.5 * rate));

        for (int i = 0; i < buf.getNumSamples(); ++i)
            buf.setSample (0, i, (float) (0.3 * std::sin (juce::MathConstants<double>::twoPi * 200.0 * i / rate)
                                          + 0.3 * std::sin (juce::MathConstants<double>::twoPi * 6000.0 * i / rate)));

        file.deleteFile();
        std::unique_ptr<juce::OutputStream> stream (file.createOutputStream().release());
        juce::WavAudioFormat wav;
        auto writer = wav.createWriterFor (stream, juce::AudioFormatWriterOptions{}.withSampleRate (rate).withNumChannels (1).withBitsPerSample (24));
        rep.check (writer != nullptr && writer->writeFromAudioSampleBuffer (buf, 0, buf.getNumSamples()), "WAV de teste com 200 Hz e 6 kHz"_t);
    }

    const auto added = app.run ("channel.addSampler", args ({ { "path", file.getFullPathName() }, { "name", "Filtro" }, { "rootKey", 60 } }));
    const auto id = added.value["channel"].toString();
    rep.check (added.ok && id.isNotEmpty(), "canal do sampler com o sample"_t);

    if (id.isEmpty())
        return;

    app.run ("pianoroll.addNotes", args ({ { "channel", id }, { "notes", juce::Array<juce::var> { noteVar (0, 4, 60, false) } }, { "unit", "beats" } }));
    app.run ("mixer.setSolo", args ({ { "track", added.value["mixerTrack"].toString() }, { "on", true } }));

    int renders = 0;
    const auto render = [&]
    {
        const auto f = work.getChildFile ("filtro_" + juce::String (++renders) + ".wav");
        app.run ("project.exportWav", args ({ { "path", f.getFullPathName() }, { "loops", 1 }, { "what", "pattern" } }));
        return readWav (f);
    };
    const auto setFilter = [&] (double hz, double reso)
    {
        return app.run ("channel.setSampler", args ({ { "channel", id }, { "filterHz", hz }, { "filterReso", reso } }));
    };
    const auto ch = [&] { return model.get().findChannel (id); };

    const auto plain = render();
    rep.check (plain.valid && ! wnl::toJson (model.get()).contains ("filterHz"), "sem filtro: o .wnl não ganha campo novo"_t);

    // aberto de propósito: igual ao canal sem filtro, amostra por amostra
    setFilter (20000.0, 0.0);
    rep.check (maxDiff (plain, render()) == 0.0f, "filtro aberto (20000 Hz, ressonância 0): o som sai igual, amostra por amostra"_t);

    // corte em 800 Hz: os 6 kHz caem, os 200 Hz ficam
    rep.check (setFilter (800.0, 0.0).ok && ch()->filterHz == 800.0f, "channel.setSampler filterHz 800"_t);
    const auto low = render();
    const double hiDrop = levelDb (plain, 6000.0, 0.2, 0.8) - levelDb (low, 6000.0, 0.2, 0.8);
    const double loDrop = levelDb (plain, 200.0, 0.2, 0.8) - levelDb (low, 200.0, 0.2, 0.8);
    rep.check (hiDrop > 30.0 && std::abs (loDrop) < 1.0,
               "corte em 800 Hz: os 6 kHz caem "_t + juce::String (hiDrop, 1) + " dB, os 200 Hz mudam " + juce::String (loDrop, 2) + " dB");

    // ressonância no corte do grave: o grave sobe (Q 2,8 = uns 9 dB); no máximo, finito
    setFilter (200.0, 0.5);
    const auto reso = render();
    const double boost = levelDb (reso, 200.0, 0.2, 0.8) - levelDb (plain, 200.0, 0.2, 0.8);
    rep.check (allFinite (reso) && boost > 4.0, "ressonância 0,5 no corte de 200 Hz: o grave sobe "_t + juce::String (boost, 1) + " dB"_t);
    setFilter (200.0, 1.0);
    const auto top = render();
    rep.check (allFinite (top) && peakDb (top) < 30.0, "ressonância 1: sem NaN nem estouro (pico "_t + juce::String (peakDb (top), 1) + " dB)"_t);

    // limites e desfazer
    setFilter (5.0, 3.0);
    rep.check (ch()->filterHz == 20.0f && ch()->filterReso == 1.0f, "fora da faixa: 20 Hz e ressonância 1"_t);
    app.run ("edit.undo");
    rep.check (ch()->filterHz == 200.0f && ch()->filterReso == 1.0f, "desfazer volta o filtro de antes"_t);

    // .wnl: grava e reabre igual
    setFilter (1234.5, 0.25);
    {
        const auto wnl = work.getChildFile ("Filtro Teste").getChildFile ("Filtro Teste.wnl");
        const auto before = render();
        rep.check (wnl::toJson (model.get()).contains ("\"filterHz\"") && app.run ("project.save", args ({ { "path", wnl.getFullPathName() } })).ok,
                   "o .wnl grava filterHz e filterReso"_t);
        app.run ("project.new");
        rep.check (app.run ("project.open", args ({ { "path", wnl.getFullPathName() } })).ok && ch() != nullptr
                       && ch()->filterHz == 1234.5f && ch()->filterReso == 0.25f,
                   "reabre com o mesmo filtro"_t);
        rep.check (ch() != nullptr && maxDiff (before, render()) < 1.0e-4f, "e soa igual depois de reabrir"_t);
    }

    // o painel do sampler, com o grupo FILTRO
    theme::LookAndFeel laf;
    juce::Component host;   // fora da área de trabalho: não rouba o foco de ninguém
    host.setLookAndFeel (&laf);
    {
        SamplerPanel panel (app, id);
        host.setSize (panel.getWidth() + 20, panel.getHeight() + 20);
        host.addAndMakeVisible (panel);
        const auto image = panel.createComponentSnapshot (panel.getLocalBounds(), true, 1.0f);
        const auto shot = work.getChildFile ("sampler-filtro.png");
        shot.deleteFile();
        bool saved = false;

        if (juce::FileOutputStream out (shot); out.openedOk())
        {
            juce::PNGImageFormat png;
            saved = png.writeImageToStream (image, out);
        }

        rep.check (saved && panel.getWidth() >= 600, "painel com o grupo FILTRO ("_t + juce::String (panel.getWidth()) + " px; sampler-filtro.png)");
        host.removeChildComponent (&panel);
    }
    host.setLookAndFeel (nullptr);
    app.run ("project.new");
}

} // namespace whynot::selftest
