// Autoteste do mod por passo (11/12; docs/fl-x-whynot-2026-12.md 2.1, "mod X/Y por passo" do graph editor):
// - steps.set mod: o passo manda a roda de mod (CC1) no valor dele, no começo do passo (lido no MIDI exportado);
// - sem mod, nenhum CC1 sai e o som é o de antes, amostra por amostra; os limites (0 a 100 %) e o desfazer;
// - o .wnl grava "mod" só nos passos com mod e reabre igual.

#include "SelfTestKit.h"
#include "../../model/WnlFormat.h"

namespace whynot::selftest
{

namespace
{
    // os CC1 do arquivo: (tempo em semínimas, valor)
    std::vector<std::pair<double, int>> modEvents (const juce::File& file)
    {
        std::vector<std::pair<double, int>> out;
        juce::MidiFile midi;
        juce::FileInputStream in (file);

        if (! in.openedOk() || ! midi.readFrom (in))
            return out;

        const double tpq = juce::jmax (1, (int) midi.getTimeFormat());

        for (int t = 0; t < midi.getNumTracks(); ++t)
            for (auto* e : *midi.getTrack (t))
                if (e->message.isControllerOfType (1))
                    out.push_back ({ e->message.getTimeStamp() / tpq, e->message.getControllerValue() });

        return out;
    }
}

void runStepModSelfTest (SelfTestContext& ctx)
{
    auto& rep = ctx.rep;
    auto& app = ctx.app;
    auto& model = ctx.model;
    const auto& work = ctx.work;

    rep.section ("Mod por passo no channel rack (pesquisa FL x WHYNOT, 11/12)"_t);
    app.run ("project.new");

    const auto added = app.run ("channel.addSynth", args ({ { "name", "Mod" } }));
    const auto ch = added.value["channel"].toString();
    rep.check (added.ok && ch.isNotEmpty(), "canal do WHYNOT Synth"_t);
    app.run ("steps.set", args ({ { "channel", ch }, { "index", 0 }, { "on", true } }));
    app.run ("steps.set", args ({ { "channel", ch }, { "index", 4 }, { "on", true } }));

    int files = 0;
    const auto exportMidi = [&]
    {
        const auto f = work.getChildFile ("mod_" + juce::String (++files) + ".mid");
        f.deleteFile();
        app.run ("project.exportMidi", args ({ { "path", f.getFullPathName() }, { "what", "pattern" }, { "channels", juce::Array<juce::var> { ch } } }));
        return f;
    };
    const auto render = [&]
    {
        const auto f = work.getChildFile ("mod_" + juce::String (++files) + ".wav");
        app.run ("project.exportWav", args ({ { "path", f.getFullPathName() }, { "loops", 1 }, { "what", "pattern" } }));
        return readWav (f);
    };
    const auto stepAt = [&] (int index) -> const Step& { return model.get().currentPatternPtr()->steps.at (ch)[(size_t) index]; };

    const auto plain = render();
    rep.check (modEvents (exportMidi()).empty(), "sem mod: o MIDI não leva nenhum CC1"_t);

    app.run ("steps.set", args ({ { "channel", ch }, { "index", 4 }, { "mod", 0 } }));
    rep.check (plain.valid && maxDiff (plain, render()) == 0.0f, "mod 0: o som é o de antes, amostra por amostra"_t);

    const auto set = app.run ("steps.set", args ({ { "channel", ch }, { "index", 4 }, { "mod", 50 } }));
    const auto events = modEvents (exportMidi());
    bool atStep = false, restAtStart = false;
    juce::StringArray seen;

    for (auto [beat, value] : events)
    {
        seen.add (juce::String (beat, 2) + ":" + juce::String (value));
        atStep = atStep || (std::abs (beat - 1.0) < 0.01 && value == 64);
        restAtStart = restAtStart || (beat < 0.01 && value == 0);
    }

    rep.check (set.ok && stepAt (4).mod == 50 && atStep, "mod 50%: CC1 = 64 no começo do passo 5 ("_t + seen.joinIntoString (", ") + ")");
    rep.check (restAtStart, "e o passo 1, sem mod, volta a roda para 0"_t);

    app.run ("steps.set", args ({ { "channel", ch }, { "index", 4 }, { "mod", 250 } }));
    rep.check (stepAt (4).mod == 100, "fora da faixa: 250 vira 100%"_t);
    app.run ("edit.undo");
    rep.check (stepAt (4).mod == 50, "desfazer volta o mod de antes"_t);

    app.run ("steps.set", args ({ { "channel", ch }, { "index", 4 }, { "mod", 0 } }));
    rep.check (! wnl::toJson (model.get()).contains ("\"mod\""), "sem mod: o .wnl não ganha campo novo"_t);
    app.run ("steps.set", args ({ { "channel", ch }, { "index", 4 }, { "mod", 75 } }));
    {
        const auto wnl = work.getChildFile ("Mod Teste").getChildFile ("Mod Teste.wnl");
        rep.check (wnl::toJson (model.get()).contains ("\"mod\"") && app.run ("project.save", args ({ { "path", wnl.getFullPathName() } })).ok,
                   "o .wnl grava o mod do passo"_t);
        app.run ("project.new");
        rep.check (app.run ("project.open", args ({ { "path", wnl.getFullPathName() } })).ok && stepAt (4).mod == 75, "reabre com o mod em 75%"_t);
    }

    app.run ("project.new");
}

} // namespace whynot::selftest
