// Autoteste dos passos em tercina no channel rack (07/12; docs/fl-x-whynot-2026-12.md):
// - steps.setResolution: 1/16 -> 1/16t (24 passos num compasso) e 1/8t (12), cada passo ligado no tempo mais perto,
//   desfazer num passo, grade e canal errados recusados;
// - as notas saem no tempo da tercina (pianoroll.stepsToNotes: 0, 160, 320) e steps.set respeita o tamanho novo;
// - o .wnl guarda "grid" só quando não é 1/16 e volta igual;
// - o item "Grade dos passos" do rack (setStepGrid) e a captura do rack com uma linha em tercina.

#include "SelfTestKit.h"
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

void runStepTripletSelfTest (SelfTestContext& ctx)
{
    auto& rep = ctx.rep;
    auto& app = ctx.app;
    auto& model = ctx.model;

    rep.section ("Passos em tercina no channel rack (pesquisa FL x WHYNOT, 07/12)"_t);

    app.run ("project.new");
    app.run ("pattern.setLength", args ({ { "steps", 16 } }));
    const auto ch = app.run ("channel.addSynth", args ({ { "name", "Hat" } })).value["channel"].toString();
    rep.check (ch.isNotEmpty(), "um canal para os passos"_t);

    if (ch.isEmpty())
        return;

    const auto pat = [&] { return model.get().currentPatternPtr(); };
    const auto setStep = [&] (int index, bool on = true)
    {
        return app.run ("steps.set", args ({ { "channel", ch }, { "index", index }, { "on", on } }));
    };

    // um passo em cada tempo (0, 4, 8, 12) e um no contratempo (2)
    for (int i : { 0, 2, 4, 8, 12 })
        setStep (i);

    const auto before = onSteps (model.get(), ch);
    auto res = app.run ("steps.setResolution", args ({ { "channel", ch }, { "grid", "1/16t" } }));
    rep.check (res.ok && (int) res.value["steps"] == 24 && (int) res.value["moved"] == 5 && (int) res.value["merged"] == 0
                   && pat()->stepTicksFor (ch) == 160 && onSteps (model.get(), ch) == "0 3 6 12 18",
               "1/16 tercina: 24 passos e cada um no mesmo tempo ("_t + onSteps (model.get(), ch) + ")"
                   + (res.ok ? juce::String() : ": " + res.error));

    // steps.set vai até o passo 23, não além
    rep.check (setStep (23).ok && ! setStep (24).ok, "steps.set: o passo 23 vale, o 24 não"_t);
    setStep (23, false);

    // as notas no tempo da tercina (passos 0, 1, 2, 3, 6...)
    setStep (1);
    setStep (2);
    app.run ("pianoroll.stepsToNotes", args ({ { "channel", ch } }));
    {
        std::vector<int> starts;
        bool lengths = true;

        if (const auto* list = pat()->notesFor (ch))
            for (auto& n : *list)
            {
                starts.push_back (n.start);
                lengths = lengths && n.length == 160;
            }

        std::sort (starts.begin(), starts.end());
        juce::StringArray s;

        for (int t : starts)
            s.add (juce::String (t));

        rep.check (lengths && s.joinIntoString (" ") == "0 160 320 480 960 1920 2880",
                   "as notas saem a cada 160 ticks, com 160 de duração ("_t + s.joinIntoString (" ") + ")");
    }
    app.run ("edit.undo");
    app.run ("edit.undo");
    app.run ("edit.undo");

    // o .wnl: "grid" só quando não é 1/16, e volta igual
    {
        const auto json = wnl::toJson (model.get());
        Project back;
        const bool loaded = wnl::fromJson (json, back).wasOk() && back.currentPatternPtr() != nullptr;
        rep.check (json.contains ("\"grid\": 160") && json == wnl::toJsonReference (model.get()) && loaded
                       && back.currentPatternPtr()->stepTicksFor (ch) == 160 && onSteps (back, ch) == onSteps (model.get(), ch),
                   "o .wnl guarda a grade (\"grid\": 160) e volta igual"_t);
    }

    // 1/8 tercina: 12 passos; dois passos no mesmo lugar (3 e 4) ficam um só
    setStep (4);
    res = app.run ("steps.setResolution", args ({ { "channel", ch }, { "grid", "1/8t" } }));
    rep.check (res.ok && (int) res.value["steps"] == 12 && pat()->stepTicksFor (ch) == 320 && (int) res.value["merged"] == 1
                   && onSteps (model.get(), ch) == "0 2 3 6 9",
               "1/8 tercina: 12 passos, dois no mesmo lugar viram um ("_t + onSteps (model.get(), ch) + ")");

    // desfazer volta a 1/16t; voltar a 1/16 apaga a grade do .wnl
    app.run ("edit.undo");
    rep.check (pat()->stepTicksFor (ch) == 160 && pat()->steps.at (ch).size() == 24, "desfazer volta à grade de antes num passo"_t);
    app.run ("edit.undo");
    app.run ("steps.setResolution", args ({ { "channel", ch }, { "grid", "1/16" } }));
    rep.check (pat()->stepGrid.count (ch) == 0 && onSteps (model.get(), ch) == before && ! wnl::toJson (model.get()).contains ("\"grid\""),
               "de volta a 1/16: os mesmos passos de antes ("_t + onSteps (model.get(), ch) + ") e nada de \"grid\" no .wnl");

    // pedidos errados: nada muda
    const auto json = wnl::toJson (model.get());
    rep.check (! app.run ("steps.setResolution", args ({ { "channel", ch }, { "grid", "1/5" } })).ok
                   && ! app.run ("steps.setResolution", args ({ { "channel", "ch_nao" }, { "grid", "1/16t" } })).ok
                   && wnl::toJson (model.get()) == json,
               "grade e canal desconhecidos: recusados sem mexer"_t);

    // a tela: o item do menu (setStepGrid) e a linha em tercina no rack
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
        rack.setStepGrid (ch, "1/16t");

        for (int i = 0; i < 24; i += 2)
            setStep (i);

        rack.refresh (model.get());
        rep.check (pat()->stepTicksFor (ch) == 160 && status.contains ("1/16t") && status.contains ("24"),
                   "pelo menu do rack: "_t + status);
        rep.check (savePng (rack, ctx.work.getChildFile ("passos-tercina.png")), "captura do rack com o hi-hat em tercina (passos-tercina.png)"_t);
        parent.removeChildComponent (&rack);
    }
    parent.setLookAndFeel (nullptr);
    app.run ("project.new");
}

} // namespace whynot::selftest
