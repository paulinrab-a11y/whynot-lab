// Autoteste de preencher e girar passos no channel rack (10/12; docs/fl-x-whynot-2026-12.md 2.1):
// - steps.fill: um passo a cada N a partir de um começo, os outros desligam, na grade de tercina também;
// - steps.shift: gira para a direita e para a esquerda, o que sai de um lado volta do outro, com força e chance junto;
// - desfazer num passo, pedidos errados recusados sem mexer;
// - os itens do menu do canal (fillSteps, shiftSteps) e a captura do rack.

#include "SelfTestKit.h"
#include "../../model/StepTools.h"
#include "../../model/WnlFormat.h"
#include "../../ui/ChannelRack.h"
#include "../../ui/Theme.h"

namespace whynot::selftest
{

namespace
{
    juce::String onSteps (const Project& p, const juce::String& channel)
    {
        juce::StringArray s;

        if (const auto* pat = p.currentPatternPtr())
            if (auto it = pat->steps.find (channel); it != pat->steps.end())
                for (size_t i = 0; i < it->second.size(); ++i)
                    if (it->second[i].on)
                        s.add (juce::String ((int) i));

        return s.joinIntoString (" ");
    }

    bool savePng (juce::Component& c, const juce::File& file)
    {
        juce::Image image (juce::Image::ARGB, juce::jmax (1, c.getWidth()), juce::jmax (1, c.getHeight()), true);
        {
            juce::Graphics g (image);
            g.fillAll (theme::colour::panel);
            g.drawImageAt (c.createComponentSnapshot (c.getLocalBounds(), true, 1.0f), 0, 0);
        }
        file.deleteFile();

        if (juce::FileOutputStream out (file); out.openedOk())
        {
            juce::PNGImageFormat png;
            return png.writeImageToStream (image, out) && image.getWidth() > 0;
        }

        return false;
    }
}

void runStepFillSelfTest (SelfTestContext& ctx)
{
    auto& rep = ctx.rep;
    auto& app = ctx.app;
    auto& model = ctx.model;

    rep.section ("Preencher e girar passos no channel rack (pesquisa FL x WHYNOT, 10/12)"_t);

    // as funções puras
    {
        std::vector<Step> row (8);
        rep.check (steptools::fillEvery (row, 3, 1, 90) == 3 && row[1].on && row[4].on && row[7].on && ! row[0].on && row[4].velocity == 90,
                   "fillEvery: a cada 3 a partir do 1 liga 1, 4 e 7"_t);
        row[7].chance = 50;
        steptools::rotate (row, 1);
        rep.check (row[0].on && row[0].chance == 50 && row[2].on && row[5].on && ! row[1].on, "rotate +1: o último volta no começo, com a chance"_t);
        steptools::rotate (row, -9);   // -9 em 8 = um para a esquerda
        rep.check (row[7].on && row[1].on && row[4].on && row[7].chance == 50, "rotate -9 numa linha de 8 = um para a esquerda"_t);
    }

    app.run ("project.new");
    app.run ("pattern.setLength", args ({ { "steps", 16 } }));
    const auto ch = app.run ("channel.addSynth", args ({ { "name", "Hat" } })).value["channel"].toString();
    rep.check (ch.isNotEmpty(), "um canal para os passos"_t);

    if (ch.isEmpty())
        return;

    const auto pat = [&] { return model.get().currentPatternPtr(); };

    app.run ("steps.set", args ({ { "channel", ch }, { "index", 3 }, { "on", true } }));
    auto res = app.run ("steps.fill", args ({ { "channel", ch }, { "every", 2 } }));
    rep.check (res.ok && (int) res.value["on"] == 8 && onSteps (model.get(), ch) == "0 2 4 6 8 10 12 14",
               "a cada 2: oito passos, o 3 que estava ligado sai ("_t + onSteps (model.get(), ch) + ")");

    res = app.run ("steps.fill", args ({ { "channel", ch }, { "every", 4 }, { "offset", 2 }, { "velocity", 70 } }));
    rep.check (res.ok && onSteps (model.get(), ch) == "2 6 10 14" && pat()->steps.at (ch)[6].velocity == 70,
               "a cada 4 a partir do 2, com força 70 ("_t + onSteps (model.get(), ch) + ")");

    app.run ("edit.undo");
    rep.check (onSteps (model.get(), ch) == "0 2 4 6 8 10 12 14", "desfazer volta o preenchimento de antes num passo"_t);

    // girar
    app.run ("steps.setGrid", args ({ { "channel", ch }, { "grid", "x...x.......x.x." } }));
    res = app.run ("steps.shift", args ({ { "channel", ch }, { "by", 1 } }));
    rep.check (res.ok && onSteps (model.get(), ch) == "1 5 13 15", "girar 1 para a direita ("_t + onSteps (model.get(), ch) + ")");
    app.run ("steps.shift", args ({ { "channel", ch }, { "by", 1 } }));
    rep.check (onSteps (model.get(), ch) == "0 2 6 14", "o passo 15 volta no 0 ("_t + onSteps (model.get(), ch) + ")");
    app.run ("steps.shift", args ({ { "channel", ch }, { "by", -2 } }));
    rep.check (onSteps (model.get(), ch) == "0 4 12 14", "girar 2 para a esquerda volta ao começo ("_t + onSteps (model.get(), ch) + ")");

    // na tercina a linha tem 24 passos
    app.run ("steps.setResolution", args ({ { "channel", ch }, { "grid", "1/16t" } }));
    res = app.run ("steps.fill", args ({ { "channel", ch }, { "every", 3 } }));
    rep.check (res.ok && (int) res.value["steps"] == 24 && (int) res.value["on"] == 8, "na tercina: 24 passos, 8 ligados a cada 3"_t);
    app.run ("steps.setResolution", args ({ { "channel", ch }, { "grid", "1/16" } }));

    // pedidos errados: nada muda
    const auto json = wnl::toJson (model.get());
    rep.check (! app.run ("steps.fill", args ({ { "channel", ch }, { "every", 0 } })).ok
                   && ! app.run ("steps.fill", args ({ { "channel", ch }, { "every", 2 }, { "offset", 16 } })).ok
                   && ! app.run ("steps.fill", args ({ { "channel", "ch_nao" }, { "every", 2 } })).ok
                   && ! app.run ("steps.shift", args ({ { "channel", ch }, { "by", 0 } })).ok
                   && wnl::toJson (model.get()) == json,
               "a cada 0, começo fora, canal inexistente e girar 0: recusados sem mexer"_t);

    // a tela: os itens do menu do canal
    theme::LookAndFeel laf;
    juce::Component parent;   // fora da área de trabalho: não rouba o foco de ninguém
    parent.setLookAndFeel (&laf);
    {
        ChannelRack rack (app);
        parent.setSize (1180, 420);
        parent.addAndMakeVisible (rack);
        rack.setBounds (0, 0, 1180, 420);
        juce::String status;
        rack.onStatus = [&status] (const juce::String& s, bool) { status = s; };

        rack.fillSteps (ch, 8);
        rep.check (onSteps (model.get(), ch) == "0 8" && status.contains ("2 ligados"), "pelo menu do rack, a cada 8: "_t + status);
        rack.shiftSteps (ch, 1);
        rack.shiftSteps (ch, 1);
        rack.shiftSteps (ch, -1);
        rep.check (onSteps (model.get(), ch) == "1 9", "pelo menu do rack, girar: "_t + onSteps (model.get(), ch));

        rack.refresh (model.get());
        rep.check (savePng (rack, ctx.work.getChildFile ("passos-preencher.png")), "captura do rack (passos-preencher.png)"_t);
        parent.removeChildComponent (&rack);
    }
    parent.setLookAndFeel (nullptr);
    app.run ("project.new");
}

} // namespace whynot::selftest
