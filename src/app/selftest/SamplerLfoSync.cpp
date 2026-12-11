// Autoteste do LFO do sampler preso ao andamento (10/12; docs/fl-x-whynot-2026-12.md 2.1, "filtro e LFO do canal"):
// - 1/4 a 120 BPM soa igual, amostra por amostra, ao LFO livre em 2 Hz; 1 compasso a 120 = 0,5 Hz;
// - mudar o andamento muda o LFO junto (1/4 a 150 BPM = 2,5 Hz) e voltar a Livre volta ao lfoHz;
// - channel.setSampler lfoSync: texto e número, divisão inválida recusada, desfazer;
// - o .wnl grava "lfoSync" só quando preso e reabre igual; o painel com o seletor TEMPO (captura).

#include "SelfTestKit.h"
#include "../../model/WnlFormat.h"
#include "../../ui/SamplerPanel.h"
#include "../../ui/Theme.h"

namespace whynot::selftest
{

void runSamplerLfoSyncSelfTest (SelfTestContext& ctx)
{
    auto& rep = ctx.rep;
    auto& app = ctx.app;
    auto& model = ctx.model;
    const auto& work = ctx.work;

    rep.section ("LFO do sampler no tempo da música (pesquisa FL x WHYNOT, 10/12)"_t);
    app.run ("project.new");

    // um seno de 220 Hz em laço: o tremolo fica fácil de ouvir e de comparar
    const auto tone = work.getChildFile ("lfo_sync_220.wav");
    {
        constexpr double rate = 48000.0;
        juce::AudioBuffer<float> buf (1, (int) (3.0 * rate));

        for (int i = 0; i < buf.getNumSamples(); ++i)
            buf.setSample (0, i, (float) (0.4 * std::sin (juce::MathConstants<double>::twoPi * 220.0 * i / rate)));

        tone.deleteFile();
        std::unique_ptr<juce::OutputStream> stream (tone.createOutputStream().release());
        juce::WavAudioFormat wav;
        auto writer = wav.createWriterFor (stream, juce::AudioFormatWriterOptions{}.withSampleRate (rate).withNumChannels (1).withBitsPerSample (24));
        rep.check (writer != nullptr && writer->writeFromAudioSampleBuffer (buf, 0, buf.getNumSamples()), "WAV de teste (seno de 220 Hz)"_t);
    }

    app.run ("transport.setBpm", args ({ { "bpm", 120 } }));
    const auto added = app.run ("channel.addSampler", args ({ { "path", tone.getFullPathName() }, { "name", "LFO" }, { "rootKey", 57 }, { "detectRoot", false } }));
    const auto id = added.value["channel"].toString();
    app.run ("channel.setOneShot", args ({ { "channel", id }, { "on", false } }));
    app.run ("pianoroll.addNotes", args ({ { "channel", id }, { "notes", juce::Array<juce::var> { noteVar (0, 4, 57, false) } }, { "unit", "beats" } }));

    int renders = 0;
    const auto render = [&]
    {
        const auto f = work.getChildFile ("lfo_sync_" + juce::String (++renders) + ".wav");
        app.run ("project.exportWav", args ({ { "path", f.getFullPathName() }, { "loops", 1 }, { "what", "pattern" } }));
        return readWav (f);
    };
    const auto set = [&] (std::initializer_list<std::pair<juce::Identifier, juce::var>> more)
    {
        auto a = args ({ { "channel", id } });

        for (auto& [k, v] : more)
            a.getDynamicObject()->setProperty (k, v);

        return app.run ("channel.setSampler", a);
    };
    const auto ch = [&] { return model.get().findChannel (id); };

    // a referência: LFO livre no volume, em 2 Hz
    set ({ { "lfoTarget", "volume" }, { "lfoHz", 2.0 }, { "lfoAmount", 0.8 } });
    const auto free2 = render();
    rep.check (! wnl::toJson (model.get()).contains ("\"lfoSync\""), "LFO livre: o .wnl não ganha campo novo"_t);

    // 1/4 a 120 BPM = 2 voltas por segundo: o mesmo som
    const auto quarter = set ({ { "lfoHz", 7.0 }, { "lfoSync", "1/4" } });
    const auto q120 = render();
    rep.check (quarter.ok && ch()->lfoSync == 3 && free2.valid && maxDiff (free2, q120) == 0.0f,
               "1/4 a 120 BPM soa igual ao LFO livre em 2 Hz (o Hz livre, 7, fica de lado)"_t);

    // mudar o andamento leva o LFO junto: 1/4 a 150 BPM = 2,5 Hz
    app.run ("transport.setBpm", args ({ { "bpm", 150 } }));
    const auto q150 = render();
    set ({ { "lfoSync", "off" }, { "lfoHz", 2.5 } });
    const auto free25 = render();
    rep.check (maxDiff (q150, free25) == 0.0f, "a 150 BPM o 1/4 vira 2,5 Hz: o LFO segue o andamento"_t);
    rep.check (ch()->lfoSync == 0 && ch()->lfoHz == 2.5f, "Livre volta a valer o Hz do canal"_t);

    // 1 compasso a 120 BPM = 0,5 Hz (pelo número 5)
    app.run ("transport.setBpm", args ({ { "bpm", 120 } }));
    set ({ { "lfoHz", 0.5 } });
    const auto free05 = render();
    set ({ { "lfoSync", 5 } });
    rep.check (ch()->lfoSync == 5 && maxDiff (free05, render()) == 0.0f, "1 compasso a 120 BPM (pelo número 5) = 0,5 Hz"_t);

    // pedidos errados e desfazer
    const auto before = wnl::toJson (model.get());
    rep.check (! set ({ { "lfoSync", "3/7" } }).ok && ! set ({ { "lfoSync", 9 } }).ok && wnl::toJson (model.get()) == before,
               "divisão desconhecida (3/7, 9): recusada sem mexer"_t);
    set ({ { "lfoSync", "1/16" } });
    app.run ("edit.undo");
    rep.check (ch()->lfoSync == 5, "desfazer volta a divisão de antes"_t);

    // .wnl: grava e reabre igual
    set ({ { "lfoSync", "1/8" } });
    {
        const auto wnl = work.getChildFile ("LFO Tempo Teste").getChildFile ("LFO Tempo Teste.wnl");
        const auto heard = render();
        rep.check (wnl::toJson (model.get()).contains ("\"lfoSync\"") && app.run ("project.save", args ({ { "path", wnl.getFullPathName() } })).ok,
                   "o .wnl grava lfoSync"_t);
        app.run ("project.new");
        rep.check (app.run ("project.open", args ({ { "path", wnl.getFullPathName() } })).ok && ch() != nullptr && ch()->lfoSync == 2,
                   "reabre com o LFO em 1/8"_t);
        rep.check (ch() != nullptr && maxDiff (heard, render()) < 1.0e-4f, "e soa igual depois de reabrir"_t);
    }

    // o painel: o seletor TEMPO no grupo LFO
    theme::LookAndFeel laf;
    juce::Component host;   // fora da área de trabalho: não rouba o foco de ninguém
    host.setLookAndFeel (&laf);
    {
        SamplerPanel panel (app, id);
        host.setSize (panel.getWidth() + 20, panel.getHeight() + 20);
        host.addAndMakeVisible (panel);
        const auto image = panel.createComponentSnapshot (panel.getLocalBounds(), true, 1.0f);
        const auto shot = work.getChildFile ("sampler-lfo-tempo.png");
        shot.deleteFile();
        bool saved = false;

        if (juce::FileOutputStream out (shot); out.openedOk())
            saved = juce::PNGImageFormat().writeImageToStream (image, out);

        rep.check (saved, "painel com o LFO em 1/8 (sampler-lfo-tempo.png)"_t);
        host.removeChildComponent (&panel);
    }
    host.setLookAndFeel (nullptr);
    app.run ("project.new");
}

} // namespace whynot::selftest
