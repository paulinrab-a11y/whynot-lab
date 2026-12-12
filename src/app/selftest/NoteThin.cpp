// Autoteste do rarear notas (12/12; docs/fl-x-whynot-2026-12.md, "Claw machine" do piano roll):
// - pianoroll.transform thin every 2: dos 8 hats em colcheia ficam 4 (um a cada 2), e os ids que saíram voltam no resultado;
// - offset escolhe qual dos N fica; um acorde conta como uma nota (sai ou fica inteiro);
// - só as escolhidas (ids) entram; every fora de 2 a 8 falha sem mexer; o desfazer.

#include "SelfTestKit.h"

namespace whynot::selftest
{

void runNoteThinSelfTest (SelfTestContext& ctx)
{
    auto& rep = ctx.rep;
    auto& app = ctx.app;
    auto& model = ctx.model;

    rep.section ("Rarear notas no piano roll (pesquisa FL x WHYNOT, 12/12)"_t);
    app.run ("project.new");
    const auto ch = app.run ("channel.addSynth", args ({ { "name", "Hat" } })).value["channel"].toString();
    rep.check (ch.isNotEmpty(), "canal do WHYNOT Synth"_t);

    if (ch.isEmpty())
        return;

    juce::Array<juce::var> hats;

    for (int i = 0; i < 8; ++i)
        hats.add (noteVar (i * 0.5, 0.25, 70, false));

    const auto added = app.run ("pianoroll.addNotes", args ({ { "channel", ch }, { "unit", "beats" }, { "notes", hats } }));
    rep.check (added.ok && added.value["ids"].size() == 8, "oito notas em colcheia"_t);

    const auto starts = [&]
    {
        juce::StringArray s;

        for (auto& n : *model.get().currentPatternPtr()->notesFor (ch))
            s.add (juce::String (n.start / 480) + (n.key != 70 ? "(" + juce::String (n.key) + ")" : juce::String()));

        s.sort (false);   // a ordem das notas de um mesmo começo não importa (todos os começos têm um dígito)
        return s.joinIntoString (" ");
    };
    const auto thin = [&] (int every, int offset = 0, juce::var ids = {})
    {
        auto a = args ({ { "channel", ch }, { "op", "thin" }, { "every", every }, { "offset", offset } });

        if (! ids.isVoid())
            a.getDynamicObject()->setProperty ("ids", ids);

        return app.run ("pianoroll.transform", a);
    };

    auto res = thin (2);
    rep.check (res.ok && starts() == "0 2 4 6" && res.value["removed"].size() == 4,
               "um a cada 2: ficam as colcheias 0 2 4 6 ("_t + starts() + "), 4 ids no resultado");
    app.run ("edit.undo");
    rep.check (starts() == "0 1 2 3 4 5 6 7", "desfazer volta as 8"_t);

    thin (4, 1);
    rep.check (starts() == "1 5", "um a cada 4, o segundo: ficam 1 e 5 ("_t + starts() + ")");
    app.run ("edit.undo");

    // um acorde no começo 1 (a nota 70 mais um Mi e um Sol): conta como uma nota
    app.run ("pianoroll.addNotes", args ({ { "channel", ch }, { "unit", "beats" },
                                           { "notes", juce::Array<juce::var> { noteVar (0.5, 0.25, 64, false), noteVar (0.5, 0.25, 67, false) } } }));
    thin (2, 1);
    rep.check (starts() == "1 1(64) 1(67) 3 5 7", "o acorde no começo 1 fica inteiro ("_t + starts() + ")");
    app.run ("edit.undo");
    thin (2);
    rep.check (starts() == "0 2 4 6", "e sai inteiro quando não é a vez dele ("_t + starts() + ")");
    app.run ("edit.undo");

    const auto ids = added.value["ids"];
    thin (2, 0, juce::Array<juce::var> { ids[4], ids[5], ids[6], ids[7] });
    rep.check (starts().startsWith ("0 1 1(64) 1(67) 2 3 4 6"), "só a segunda metade escolhida rareia ("_t + starts() + ")");
    app.run ("edit.undo");

    const auto before = starts();
    rep.check (! thin (1).ok && ! thin (9).ok && ! thin (3, 3).ok && starts() == before, "every fora de 2 a 8 e offset fora falham sem mexer"_t);
    app.run ("project.new");
}

} // namespace whynot::selftest
