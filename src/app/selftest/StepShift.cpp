// Autoteste do atraso por passo (10/12; docs/fl-x-whynot-2026-12.md 2.1, "shift por passo" do graph editor):
// - steps.set shift: o passo toca fora da grade, adiantado ou atrasado, na fração pedida do passo;
// - o passo 1 adiantado não vai para antes do começo; os limites (-50 a 50 %) e o desfazer;
// - o .wnl grava "shift" só nos passos mexidos e reabre igual; a captura do rack com o traço do atraso.

#include "SelfTestKit.h"
#include "../../model/WnlFormat.h"
#include "../../ui/ChannelRack.h"
#include "../../ui/Theme.h"

namespace whynot::selftest
{

namespace
{
    // a primeira amostra acima de 0,1 a partir de `from` (o clique do passo)
    int onsetFrom (const Audio& a, int from)
    {
        const auto* x = a.buffer.getReadPointer (0);

        for (int i = juce::jmax (0, from); i < a.buffer.getNumSamples(); ++i)
            if (std::abs (x[i]) > 0.1f)
                return i;

        return -1;
    }
}

void runStepShiftSelfTest (SelfTestContext& ctx)
{
    auto& rep = ctx.rep;
    auto& app = ctx.app;
    auto& model = ctx.model;
    const auto& work = ctx.work;

    rep.section ("Atraso por passo: o micro-timing no channel rack (pesquisa FL x WHYNOT, 10/12)"_t);
    app.run ("project.new");

    // um clique curto: o começo dele marca onde o passo tocou
    const auto click = work.getChildFile ("atraso_clique.wav");
    {
        constexpr double rate = 48000.0;
        juce::AudioBuffer<float> buf (1, 2400);
        buf.clear();

        for (int i = 0; i < 48; ++i)
            buf.setSample (0, i, 0.8f);

        click.deleteFile();
        std::unique_ptr<juce::OutputStream> stream (click.createOutputStream().release());
        juce::WavAudioFormat wav;
        auto writer = wav.createWriterFor (stream, juce::AudioFormatWriterOptions{}.withSampleRate (rate).withNumChannels (1).withBitsPerSample (24));
        rep.check (writer != nullptr && writer->writeFromAudioSampleBuffer (buf, 0, buf.getNumSamples()), "WAV de teste (um clique)"_t);
    }

    const auto added = app.run ("channel.addSampler", args ({ { "path", click.getFullPathName() }, { "name", "Clique" }, { "rootKey", 60 }, { "detectRoot", false } }));
    const auto ch = added.value["channel"].toString();
    app.run ("steps.set", args ({ { "channel", ch }, { "index", 0 }, { "on", true } }));
    app.run ("steps.set", args ({ { "channel", ch }, { "index", 4 }, { "on", true } }));

    int renders = 0;
    const auto render = [&]
    {
        const auto f = work.getChildFile ("atraso_" + juce::String (++renders) + ".wav");
        app.run ("project.exportWav", args ({ { "path", f.getFullPathName() }, { "loops", 1 }, { "what", "pattern" } }));
        return readWav (f);
    };
    const auto stepAt = [&] (int index) -> const Step&
    {
        return model.get().currentPatternPtr()->steps.at (ch)[(size_t) index];
    };

    const auto grid = render();
    const double stepSamples = 60.0 / model.get().bpm / 4.0 * grid.sampleRate;
    const int gridOnset = onsetFrom (grid, (int) (3.5 * stepSamples));
    // medido a partir do clique do passo 1: o render pode ter um atraso fixo no começo
    const int firstOnset = onsetFrom (grid, 0);
    rep.check (grid.valid && firstOnset >= 0 && std::abs ((gridOnset - firstOnset) - 4.0 * stepSamples) < 3.0,
               "na grade: o passo 5 toca 4 passos depois do 1 ("_t + juce::String (gridOnset - firstOnset) + " amostras)");

    // atrasado 25 %: um quarto de passo depois
    const auto late = app.run ("steps.set", args ({ { "channel", ch }, { "index", 4 }, { "shift", 25 } }));
    const auto lateAudio = render();
    const int lateOnset = onsetFrom (lateAudio, (int) (3.5 * stepSamples));
    rep.check (late.ok && stepAt (4).shift == 25 && stepAt (4).on && std::abs ((lateOnset - gridOnset) - 0.25 * stepSamples) < 3.0,
               "atrasado 25%: toca "_t + juce::String (lateOnset - gridOnset) + " amostras depois (esperado "
                   + juce::String (juce::roundToInt (0.25 * stepSamples)) + ")");
    rep.check (onsetFrom (lateAudio, 0) == onsetFrom (grid, 0), "e o passo 1, sem atraso, fica onde estava"_t);

    // adiantado 10 %
    app.run ("steps.set", args ({ { "channel", ch }, { "index", 4 }, { "shift", -10 } }));
    const int earlyOnset = onsetFrom (render(), (int) (3.5 * stepSamples));
    rep.check (std::abs ((gridOnset - earlyOnset) - 0.10 * stepSamples) < 3.0,
               "adiantado 10%: toca "_t + juce::String (gridOnset - earlyOnset) + " amostras antes"_t);

    // o passo 1 adiantado não vai para antes do começo
    app.run ("steps.set", args ({ { "channel", ch }, { "index", 0 }, { "shift", -50 } }));
    rep.check (onsetFrom (render(), 0) == onsetFrom (grid, 0), "o passo 1 adiantado começa no começo do padrão (não antes)"_t);

    // limites e desfazer
    app.run ("steps.set", args ({ { "channel", ch }, { "index", 4 }, { "shift", 80 } }));
    rep.check (stepAt (4).shift == 50, "fora da faixa: 80% vira 50%"_t);
    app.run ("edit.undo");
    rep.check (stepAt (4).shift == -10, "desfazer volta o atraso de antes"_t);

    // .wnl: só os passos mexidos levam "shift"; reabre igual
    app.run ("steps.set", args ({ { "channel", ch }, { "index", 0 }, { "shift", 0 } }));
    app.run ("steps.set", args ({ { "channel", ch }, { "index", 4 }, { "shift", 0 } }));
    rep.check (! wnl::toJson (model.get()).contains ("\"shift\""), "sem atraso: o .wnl não ganha campo novo"_t);
    app.run ("steps.set", args ({ { "channel", ch }, { "index", 4 }, { "shift", 15 } }));
    {
        const auto wnl = work.getChildFile ("Atraso Teste").getChildFile ("Atraso Teste.wnl");
        const auto before = render();
        rep.check (wnl::toJson (model.get()).contains ("\"shift\"") && app.run ("project.save", args ({ { "path", wnl.getFullPathName() } })).ok,
                   "o .wnl grava o atraso do passo"_t);
        app.run ("project.new");
        rep.check (app.run ("project.open", args ({ { "path", wnl.getFullPathName() } })).ok && stepAt (4).shift == 15,
                   "reabre com o atraso de 15%"_t);
        rep.check (maxDiff (before, render()) < 1.0e-4f, "e soa igual depois de reabrir"_t);
    }

    // a tela: o traço do atraso no passo (direita = atrasado, esquerda = adiantado)
    app.run ("steps.set", args ({ { "channel", ch }, { "index", 8 }, { "on", true }, { "shift", -25 } }));
    theme::LookAndFeel laf;
    juce::Component parent;   // fora da área de trabalho: não rouba o foco de ninguém
    parent.setLookAndFeel (&laf);
    {
        ChannelRack rack (app);
        parent.setSize (1180, 420);
        parent.addAndMakeVisible (rack);
        rack.setBounds (0, 0, 1180, 420);
        rack.refresh (model.get());

        juce::Image image (juce::Image::ARGB, rack.getWidth(), rack.getHeight(), true);
        {
            juce::Graphics g (image);
            g.fillAll (theme::colour::panel);
            g.drawImageAt (rack.createComponentSnapshot (rack.getLocalBounds(), true, 1.0f), 0, 0);
        }

        const auto shot = work.getChildFile ("passos-atraso.png");
        shot.deleteFile();
        bool saved = false;

        if (juce::FileOutputStream out (shot); out.openedOk())
            saved = juce::PNGImageFormat().writeImageToStream (image, out);

        rep.check (saved, "captura do rack com o traço do atraso (passos-atraso.png)"_t);
        parent.removeChildComponent (&rack);
    }
    parent.setLookAndFeel (nullptr);
    app.run ("project.new");
}

} // namespace whynot::selftest
