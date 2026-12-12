// Autoteste do 808 no ritmo do kick (12/12):
// - pianoroll.followRhythm: uma nota na tecla do canal em cada batida do outro canal (passos ligados e notas, sem
//   repetir), cada uma até a próxima batida e a última até o fim do padrão, com a força da batida;
// - troca as notas que o canal tinha; key escolhe a tecla; o mesmo canal e canal sem batida falham; o desfazer volta.

#include "SelfTestKit.h"

namespace whynot::selftest
{

void runFollowRhythmSelfTest (SelfTestContext& ctx)
{
    auto& rep = ctx.rep;
    auto& app = ctx.app;
    auto& model = ctx.model;

    rep.section ("O 808 no ritmo do kick (12/12)"_t);
    app.run ("project.new");
    app.run ("pattern.setLength", args ({ { "steps", 16 } }));
    const auto kick = app.run ("channel.addSynth", args ({ { "name", "Kick" } })).value["channel"].toString();
    const auto bass = app.run ("channel.addSynth", args ({ { "name", "808" } })).value["channel"].toString();
    const auto empty = app.run ("channel.addSynth", args ({ { "name", "Vazio" } })).value["channel"].toString();
    rep.check (kick.isNotEmpty() && bass.isNotEmpty() && empty.isNotEmpty(), "três canais do WHYNOT Synth"_t);

    if (kick.isEmpty() || bass.isEmpty() || empty.isEmpty())
        return;

    // kick nos passos 0, 3 e 10 (força 90 no 3) e uma nota no passo 12 (força 110, a do noteVar); o passo 10 também tem nota (não repete)
    app.run ("steps.setGrid", args ({ { "channel", kick }, { "grid", "x..x......x....." } }));
    app.run ("steps.set", args ({ { "channel", kick }, { "index", 3 }, { "velocity", 90 } }));
    app.run ("pianoroll.addNotes", args ({ { "channel", kick }, { "unit", "beats" },
                                           { "notes", juce::Array<juce::var> { noteVar (2.5, 0.25, 60, false), noteVar (3, 0.25, 60, false) } } }));
    app.run ("pianoroll.addNotes", args ({ { "channel", bass }, { "unit", "beats" }, { "notes", juce::Array<juce::var> { noteVar (1, 1, 50, false) } } }));

    const auto rootKey = model.get().findChannel (bass)->rootKey;
    const auto res = app.run ("pianoroll.followRhythm", args ({ { "channel", bass }, { "from", kick } }));
    const auto describe = [&]
    {
        juce::StringArray s;

        for (auto& n : *model.get().currentPatternPtr()->notesFor (bass))
            s.add (juce::String (n.start / 240) + "+" + juce::String (n.length / 240) + ":" + juce::String (n.key) + "/" + juce::String (n.velocity));

        return s.joinIntoString (" ");
    };
    const auto key = juce::String (rootKey);
    const auto expected = "0+3:" + key + "/100 3+7:" + key + "/90 10+2:" + key + "/100 12+4:" + key + "/110";
    rep.check (res.ok && (int) res.value["notes"] == 4 && describe() == expected,
               "uma nota por batida, até a próxima, com a força dela ("_t + describe() + ")");
    rep.check (describe().indexOf (":50/") < 0, "a nota antiga do 808 saiu"_t);

    app.run ("edit.undo");
    rep.check (describe() == "4+4:50/110", "desfazer volta a nota antiga"_t);

    app.run ("pianoroll.followRhythm", args ({ { "channel", bass }, { "from", kick }, { "key", 31 } }));
    rep.check (describe().startsWith ("0+3:31/"), "key escolhe a tecla"_t);
    app.run ("edit.undo");

    rep.check (! app.run ("pianoroll.followRhythm", args ({ { "channel", bass }, { "from", bass } })).ok
                   && ! app.run ("pianoroll.followRhythm", args ({ { "channel", bass }, { "from", empty } })).ok
                   && describe() == "4+4:50/110",
               "o mesmo canal e canal sem batida falham sem mexer"_t);
    app.run ("project.new");
}

} // namespace whynot::selftest
