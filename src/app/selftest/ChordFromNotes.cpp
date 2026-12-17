// Autoteste de virar acorde (23/12, leva 23): as notas que já estão no piano roll viram acordes.
// - pianoroll.transform chord: em cada começo, a nota mais grave vira o baixo; as outras teclas entram com a mesma
//   duração e força; nos acordes da escala, as terças são do tom do projeto;
// - só a seleção; refazer não repete nota; acorde desconhecido recusa; o desfazer volta.
// O botão direito na seleção com o carimbo ligado chama o mesmo comando (PianoRollGrid::mouseDown).

#include "SelfTestKit.h"

namespace whynot::selftest
{

void runChordFromNotesSelfTest (SelfTestContext& ctx)
{
    auto& rep = ctx.rep;
    auto& app = ctx.app;
    auto& model = ctx.model;

    rep.section ("Virar acorde: as notas do piano roll viram acordes (23/12)"_t);
    app.run ("project.new");
    app.run ("project.setKey", args ({ { "root", "C" }, { "scale", "major" } }));
    const auto ch = app.run ("channel.addSynth", args ({ { "name", "Teclas" } })).value["channel"].toString();
    rep.check (ch.isNotEmpty(), "canal do WHYNOT Synth"_t);

    if (ch.isEmpty())
        return;

    // Dó3 no tempo 0 (2 tempos), Ré3 no tempo 2 (1 tempo) e Mi3 no tempo 3
    app.run ("pianoroll.addNotes", args ({ { "channel", ch }, { "unit", "beats" },
                                           { "notes", juce::Array<juce::var> { noteVar (0, 2, 48, false), noteVar (2, 1, 50, false),
                                                                               noteVar (3, 1, 52, false) } } }));
    const auto describe = [&]
    {
        std::vector<std::pair<int, juce::String>> s;

        if (const auto* notes = model.get().currentPatternPtr()->notesFor (ch))
            for (auto& n : *notes)
                s.push_back ({ n.start * 200 + n.key, juce::String (n.start / 960.0, 0) + "+" + juce::String (n.length / 960.0, 0) + ":" + juce::String (n.key) });

        std::sort (s.begin(), s.end());
        juce::StringArray out;

        for (auto& x : s)
            out.add (x.second);

        return out.joinIntoString (" ");
    };
    const auto before = describe();

    auto res = app.run ("pianoroll.transform", args ({ { "channel", ch }, { "op", "chord" }, { "shape", "maj" } }));
    rep.check (res.ok && (int) res.value["changed"] == 6 && describe() == "0+2:48 0+2:52 0+2:55 2+1:50 2+1:54 2+1:57 3+1:52 3+1:56 3+1:59",
               "sem seleção, cada nota vira um acorde maior, com a duração dela ("_t + describe() + ")");

    res = app.run ("pianoroll.transform", args ({ { "channel", ch }, { "op", "chord" }, { "shape", "maj" } }));
    rep.check (res.ok && (int) res.value["changed"] == 0, "de novo: os acordes já estão completos, nada repete ("_t + juce::String ((int) res.value["changed"]) + ")");

    app.run ("edit.undo");   // a segunda vez não mudou nada, então só a primeira entrou no desfazer
    rep.check (describe() == before, "desfazer volta às notas soltas"_t);

    // só a do tempo 2, na tríade da escala de Dó maior: Ré vira Ré menor (Ré, Fá, Lá)
    int reId = -1;

    if (const auto* notes = model.get().currentPatternPtr()->notesFor (ch))
        for (auto& n : *notes)
            if (n.key == 50)
                reId = n.id;

    res = app.run ("pianoroll.transform", args ({ { "channel", ch }, { "op", "chord" }, { "shape", "scale3" },
                                                  { "ids", juce::Array<juce::var> { reId } } }));
    rep.check (res.ok && describe() == "0+2:48 2+1:50 2+1:53 2+1:57 3+1:52",
               "só a escolhida, na tríade da escala: Ré vira Ré, Fá e Lá ("_t + describe() + ")");

    res = app.run ("pianoroll.transform", args ({ { "channel", ch }, { "op", "chord" }, { "shape", "nada" } }));
    rep.check (! res.ok && res.error.contains ("scale3"), "acorde desconhecido recusa e diz os que existem ("_t + res.error + ")");
    app.run ("project.new");
}

} // namespace whynot::selftest
