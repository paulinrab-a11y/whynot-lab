// Autoteste de cortar sobreposições (12/12; o 808 gravado ao vivo, uma nota por vez):
// - pianoroll.transform trim: a nota que passa do começo da seguinte termina nele; a mais curta fica como está
//   (o legato esticaria); as notas de um acorde vão juntas; a última fica como está;
// - só as escolhidas; o desfazer volta.

#include "SelfTestKit.h"

namespace whynot::selftest
{

void runNoteTrimSelfTest (SelfTestContext& ctx)
{
    auto& rep = ctx.rep;
    auto& app = ctx.app;
    auto& model = ctx.model;

    rep.section ("Cortar sobreposições no piano roll (12/12)"_t);
    app.run ("project.new");
    const auto ch = app.run ("channel.addSynth", args ({ { "name", "808" } })).value["channel"].toString();
    rep.check (ch.isNotEmpty(), "canal do WHYNOT Synth"_t);

    if (ch.isEmpty())
        return;

    // em tempos: 0 dura 2 (passa do 1), 1 dura 0,5 (curta, não encosta no 2), 2 dura 3 e um acorde em 2,
    // 3 dura 1,5 (passa do 4) e 4 dura 1 (a última)
    app.run ("pianoroll.addNotes", args ({ { "channel", ch }, { "unit", "beats" },
                                           { "notes", juce::Array<juce::var> { noteVar (0, 2, 36, false), noteVar (1, 0.5, 38, false),
                                                                               noteVar (2, 3, 41, false), noteVar (2, 3, 48, false),
                                                                               noteVar (3, 1.5, 43, false), noteVar (4, 1, 36, false) } } }));

    const auto describe = [&]
    {
        std::vector<std::pair<int, juce::String>> s;

        for (auto& n : *model.get().currentPatternPtr()->notesFor (ch))
            s.push_back ({ n.start * 100 + n.key, juce::String (n.start / 960.0, 1) + "+" + juce::String (n.length / 960.0, 1) + ":" + juce::String (n.key) });

        std::sort (s.begin(), s.end());
        juce::StringArray out;

        for (auto& x : s)
            out.add (x.second);

        return out.joinIntoString (" ");
    };
    const auto before = describe();
    const auto res = app.run ("pianoroll.transform", args ({ { "channel", ch }, { "op", "trim" } }));
    rep.check (res.ok && describe() == "0.0+1.0:36 1.0+0.5:38 2.0+1.0:41 2.0+1.0:48 3.0+1.0:43 4.0+1.0:36",
               "as que passam terminam no começo da seguinte, a curta e a última ficam ("_t + describe() + ")");

    app.run ("edit.undo");
    rep.check (describe() == before, "desfazer volta as durações"_t);

    // só a primeira escolhida: o corte usa só as escolhidas, então a primeira sozinha não tem seguinte e fica
    int firstId = -1;

    for (auto& n : *model.get().currentPatternPtr()->notesFor (ch))
        if (n.start == 0)
            firstId = n.id;

    app.run ("pianoroll.transform", args ({ { "channel", ch }, { "op", "trim" }, { "ids", juce::Array<juce::var> { firstId } } }));
    rep.check (describe() == before, "com uma nota só escolhida, nada muda"_t);
    app.run ("project.new");
}

} // namespace whynot::selftest
