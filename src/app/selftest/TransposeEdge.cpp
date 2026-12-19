// Autoteste (31/12, leva 37): transpor e andar a seleção do piano roll na borda (tecla 127, começo do padrão). Cada nota
// parava sozinha na borda: o acorde no alto subia uma oitava e virava duas notas na tecla 127, e as notas no começo,
// andando para a esquerda, caíam todas no tick 0. O arrasto já segurava a seleção inteira; as setas não.

#include "SelfTestKit.h"
#include "../../ui/PianoRoll.h"
#include "../../ui/Theme.h"

namespace whynot::selftest
{

void runTransposeEdgeSelfTest (SelfTestContext& ctx)
{
    auto& rep = ctx.rep;
    auto& app = ctx.app;
    auto& model = ctx.model;

    rep.section ("Transpor e andar a seleção na borda do piano roll (31/12)"_t);

    app.run ("project.new");
    const auto ch = app.run ("channel.addSynth").value["channel"].toString();
    app.run ("pianoroll.addNotes", args ({ { "channel", ch }, { "notes", juce::Array<juce::var> {
        args ({ { "t", 0 }, { "len", 240 }, { "key", 120 } }), args ({ { "t", 240 }, { "len", 240 }, { "key", 124 } }) } } }));

    auto shape = [&]
    {
        juce::StringArray out;

        if (const auto* pat = model.get().currentPatternPtr())
            if (const auto* list = pat->notesFor (ch))
                for (auto& n : *list)
                    out.add (juce::String (n.start) + "/" + juce::String (n.key));

        out.sort (false);
        return out.joinIntoString (" ");
    };

    const auto before = shape();

    theme::LookAndFeel laf;
    juce::Component host;   // fora da área de trabalho: não rouba o foco de ninguém
    host.setLookAndFeel (&laf);
    host.setSize (1400, 700);
    {
        PianoRoll roll (app);
        host.addAndMakeVisible (roll);
        roll.setBounds (host.getLocalBounds());
        roll.setChannel (ch);
        roll.refresh (model.get());
        auto& grid = roll.getGrid();

        grid.runShortcut ("pianoroll.selectAll", juce::KeyPress());
        grid.runShortcut ("pianoroll.octaveUp", juce::KeyPress());   // 124 + 12 passa de 127
        roll.refresh (model.get());
        const auto afterOctave = shape();
        rep.check (before == "0/120 240/124" && afterOctave == before,
                   "oitava acima com uma nota sem lugar: o acorde fica como está ("_t + afterOctave + ")");

        grid.runShortcut ("pianoroll.transposeUp", juce::KeyPress());   // 124 + 1 cabe: as duas sobem
        roll.refresh (model.get());
        const auto afterStep = shape();
        rep.check (afterStep == "0/121 240/125", "um semitom acima: as duas sobem juntas ("_t + afterStep + ")");

        grid.runShortcut ("pianoroll.nudgeLeft", juce::KeyPress());   // a primeira já está no 0
        roll.refresh (model.get());
        const auto afterNudge = shape();
        rep.check (afterNudge == afterStep, "para a esquerda com uma nota no começo: o ritmo não encolhe ("_t + afterNudge + ")");

        host.removeChildComponent (&roll);
    }
    host.setLookAndFeel (nullptr);

    app.run ("project.new");
}

} // namespace whynot::selftest
