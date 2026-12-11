// Autoteste do LFO do sampler (10/12; docs/fl-x-whynot-2026-12.md 2.1, "filtro e LFO do canal"):
// - quantidade 0 (ou alvo desligado): o som sai igual, amostra por amostra, ao canal sem LFO;
// - tom: a altura vai e volta (vibrato); volume: o nível vai e volta (tremolo); corte: o agudo abre e fecha;
// - channel.setSampler lfoTarget/lfoHz/lfoAmount: limites, alvo inválido recusado, desfazer;
// - o .wnl grava os campos só quando o LFO foi mexido e reabre igual; o painel com o grupo LFO (captura).

#include "SelfTestKit.h"
#include "../../model/WnlFormat.h"
#include "../../ui/SamplerPanel.h"
#include "../../ui/Theme.h"

namespace whynot::selftest
{

namespace
{
    juce::File writeTone (const juce::File& file, std::initializer_list<std::pair<double, double>> partials)
    {
        constexpr double rate = 48000.0;
        juce::AudioBuffer<float> buf (1, (int) (3.0 * rate));

        for (int i = 0; i < buf.getNumSamples(); ++i)
        {
            double v = 0.0;

            for (auto [hz, level] : partials)
                v += level * std::sin (juce::MathConstants<double>::twoPi * hz * i / rate);

            buf.setSample (0, i, (float) v);
        }

        file.deleteFile();
        std::unique_ptr<juce::OutputStream> stream (file.createOutputStream().release());
        juce::WavAudioFormat wav;

        if (auto writer = wav.createWriterFor (stream, juce::AudioFormatWriterOptions{}.withSampleRate (rate).withNumChannels (1).withBitsPerSample (24)))
            writer->writeFromAudioSampleBuffer (buf, 0, buf.getNumSamples());

        return file;
    }

    // a menor e a maior frequência entre t0 e t1, período a período (cruzamentos para cima, interpolados)
    std::pair<double, double> freqRange (const Audio& a, double t0, double t1)
    {
        double lo = 1.0e9, hi = 0.0, last = -1.0;
        const auto* x = a.buffer.getReadPointer (0);
        const int from = (int) (t0 * a.sampleRate), to = juce::jmin (a.buffer.getNumSamples() - 1, (int) (t1 * a.sampleRate));

        for (int i = from; i < to; ++i)
            if (x[i] <= 0.0f && x[i + 1] > 0.0f)
            {
                const double at = i + x[i] / (double) (x[i] - x[i + 1]);

                if (last >= 0.0)
                {
                    const double hz = a.sampleRate / (at - last);
                    lo = juce::jmin (lo, hz);
                    hi = juce::jmax (hi, hz);
                }

                last = at;
            }

        return { lo, hi };
    }

    // o menor e o maior RMS em janelas de `win` segundos entre t0 e t1
    std::pair<double, double> rmsRange (const Audio& a, double t0, double t1, double win)
    {
        double lo = 1.0e9, hi = 0.0;
        const int n = (int) (win * a.sampleRate);

        for (int start = (int) (t0 * a.sampleRate); start + n <= juce::jmin (a.buffer.getNumSamples(), (int) (t1 * a.sampleRate)); start += n)
        {
            const double r = a.buffer.getRMSLevel (0, start, n);
            lo = juce::jmin (lo, r);
            hi = juce::jmax (hi, r);
        }

        return { lo, hi };
    }

    // nível de uma frequência numa janela (Goertzel), em dB relativos
    double levelDb (const Audio& a, double hz, int from, int n)
    {
        const double w = juce::MathConstants<double>::twoPi * hz / a.sampleRate, coeff = 2.0 * std::cos (w);
        double s1 = 0.0, s2 = 0.0;
        const auto* x = a.buffer.getReadPointer (0);

        for (int i = from; i < from + n && i < a.buffer.getNumSamples(); ++i)
        {
            const double s0 = x[i] + coeff * s1 - s2;
            s2 = s1;
            s1 = s0;
        }

        return 10.0 * std::log10 ((s1 * s1 + s2 * s2 - coeff * s1 * s2) / juce::jmax (1, n) + 1.0e-30);
    }

    double levelSpreadDb (const Audio& a, double hz, double t0, double t1, double win)
    {
        double lo = 1.0e9, hi = -1.0e9;
        const int n = (int) (win * a.sampleRate);

        for (int start = (int) (t0 * a.sampleRate); start + n <= (int) (t1 * a.sampleRate); start += n)
        {
            const double db = levelDb (a, hz, start, n);
            lo = juce::jmin (lo, db);
            hi = juce::jmax (hi, db);
        }

        return hi - lo;
    }
}

void runSamplerLfoSelfTest (SelfTestContext& ctx)
{
    auto& rep = ctx.rep;
    auto& app = ctx.app;
    auto& model = ctx.model;
    const auto& work = ctx.work;

    rep.section ("LFO do sampler (pesquisa FL x WHYNOT, 10/12)"_t);

    const auto sine = writeTone (work.getChildFile ("lfo_220.wav"), { { 220.0, 0.4 } });
    const auto bright = writeTone (work.getChildFile ("lfo_200_6000.wav"), { { 200.0, 0.3 }, { 6000.0, 0.3 } });
    juce::String id;
    int renders = 0;

    const auto render = [&]
    {
        const auto f = work.getChildFile ("lfo_" + juce::String (++renders) + ".wav");
        app.run ("project.exportWav", args ({ { "path", f.getFullPathName() }, { "loops", 1 }, { "what", "pattern" } }));
        return readWav (f);
    };

    const auto setup = [&] (const juce::File& sample)
    {
        app.run ("project.new");
        const auto added = app.run ("channel.addSampler", args ({ { "path", sample.getFullPathName() }, { "name", "LFO" }, { "rootKey", 57 }, { "detectRoot", false } }));
        id = added.value["channel"].toString();
        app.run ("channel.setOneShot", args ({ { "channel", id }, { "on", false } }));
        app.run ("pianoroll.addNotes", args ({ { "channel", id }, { "notes", juce::Array<juce::var> { noteVar (0, 4, 57, false) } }, { "unit", "beats" } }));
        return added.ok && id.isNotEmpty();
    };

    const auto lfo = [&] (juce::var target, double hz, double amount)
    {
        return app.run ("channel.setSampler", args ({ { "channel", id }, { "lfoTarget", target }, { "lfoHz", hz }, { "lfoAmount", amount } }));
    };

    const auto ch = [&] { return model.get().findChannel (id); };

    rep.check (setup (sine), "canal do sampler com um seno de 220 Hz"_t);
    const auto plain = render();

    // quantidade 0: fora do caminho
    lfo ("pitch", 5.0, 0.0);
    rep.check (plain.valid && maxDiff (plain, render()) == 0.0f,
               "LFO no tom com quantidade 0: o som sai igual, amostra por amostra"_t);
    lfo ("off", 5.0, 0.0);
    rep.check (! wnl::toJson (model.get()).contains ("\"lfoTarget\""), "LFO desligado e no padrão: o .wnl não ganha campo novo"_t);

    // tom: vibrato de ±2 st a 5 Hz
    const auto [plainLo, plainHi] = freqRange (plain, 0.1, 1.0);
    rep.check (lfo ("pitch", 5.0, 1.0).ok && ch()->lfoTarget == 1, "channel.setSampler lfoTarget pitch"_t);
    const auto vib = render();
    const auto [vibLo, vibHi] = freqRange (vib, 0.1, 1.0);
    rep.check (plainHi / plainLo < 1.01 && vibHi / vibLo > 1.15,
               "tom: a altura vai e volta ("_t + juce::String (vibLo, 0) + " a " + juce::String (vibHi, 0) + " Hz; sem LFO "
                   + juce::String (plainLo, 0) + " a " + juce::String (plainHi, 0) + " Hz)");

    // volume: tremolo cheio a 4 Hz
    lfo (2, 4.0, 1.0);   // o painel manda o alvo como número
    const auto trem = render();
    // janelas de 50 ms: 11 ciclos do seno (o RMS do som parado não oscila) e 1/5 do período do LFO (o vale aparece)
    const auto [pLo, pHi] = rmsRange (plain, 0.1, 1.0, 0.05);
    const auto [tLo, tHi] = rmsRange (trem, 0.1, 1.0, 0.05);
    rep.check (ch()->lfoTarget == 2 && pLo / pHi > 0.95 && tLo / tHi < 0.25,
               "volume: o nível vai e volta (vale "_t + juce::String (100.0 * tLo / tHi, 0) + "% do pico; sem LFO "
                   + juce::String (100.0 * pLo / pHi, 0) + "%)");

    // corte: o agudo abre e fecha em volta de 2 kHz
    setup (bright);
    app.run ("channel.setSampler", args ({ { "channel", id }, { "filterHz", 2000.0 } }));
    const auto still = render();
    lfo ("cutoff", 2.0, 1.0);
    const auto wob = render();
    const double stillSpread = levelSpreadDb (still, 6000.0, 0.1, 1.0, 0.05), wobSpread = levelSpreadDb (wob, 6000.0, 0.1, 1.0, 0.05);
    rep.check (stillSpread < 2.0 && wobSpread > 12.0 && std::isfinite (wob.buffer.getMagnitude (0, wob.buffer.getNumSamples())),
               "corte: os 6 kHz abrem e fecham ("_t + juce::String (wobSpread, 1) + " dB entre janelas; parado "
                   + juce::String (stillSpread, 1) + " dB)");

    // limites, alvo inválido e desfazer
    lfo ("volume", 100.0, 3.0);
    rep.check (ch()->lfoHz == 20.0f && ch()->lfoAmount == 1.0f, "fora da faixa: 20 Hz e quantidade 1"_t);
    rep.check (! lfo ("wobble", 5.0, 0.5).ok && ch()->lfoTarget == 2, "alvo desconhecido é recusado"_t);
    app.run ("edit.undo");
    rep.check (ch()->lfoTarget == 3 && ch()->lfoHz == 2.0f, "desfazer volta o LFO de antes"_t);

    // .wnl: grava e reabre igual
    lfo ("cutoff", 3.25, 0.625);
    {
        const auto wnl = work.getChildFile ("LFO Teste").getChildFile ("LFO Teste.wnl");
        const auto before = render();
        rep.check (wnl::toJson (model.get()).contains ("\"lfoTarget\"") && app.run ("project.save", args ({ { "path", wnl.getFullPathName() } })).ok,
                   "o .wnl grava lfoTarget, lfoHz e lfoAmount"_t);
        app.run ("project.new");
        rep.check (app.run ("project.open", args ({ { "path", wnl.getFullPathName() } })).ok && ch() != nullptr
                       && ch()->lfoTarget == 3 && ch()->lfoHz == 3.25f && ch()->lfoAmount == 0.625f,
                   "reabre com o mesmo LFO"_t);
        rep.check (ch() != nullptr && maxDiff (before, render()) < 1.0e-4f, "e soa igual depois de reabrir"_t);
    }

    // o painel do sampler, com o grupo LFO
    theme::LookAndFeel laf;
    juce::Component host;   // fora da área de trabalho: não rouba o foco de ninguém
    host.setLookAndFeel (&laf);
    {
        SamplerPanel panel (app, id);
        host.setSize (panel.getWidth() + 20, panel.getHeight() + 20);
        host.addAndMakeVisible (panel);
        const auto image = panel.createComponentSnapshot (panel.getLocalBounds(), true, 1.0f);
        const auto shot = work.getChildFile ("sampler-lfo.png");
        shot.deleteFile();
        bool saved = false;

        if (juce::FileOutputStream out (shot); out.openedOk())
            saved = juce::PNGImageFormat().writeImageToStream (image, out);

        rep.check (saved && panel.getWidth() >= 600, "painel com o grupo LFO ("_t + juce::String (panel.getWidth()) + " px; sampler-lfo.png)");
        host.removeChildComponent (&panel);
    }
    host.setLookAndFeel (nullptr);
    app.run ("project.new");
}

} // namespace whynot::selftest
