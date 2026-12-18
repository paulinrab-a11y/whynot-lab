// Autoteste (25/12, leva 25): a gravação passo a passo no fim do maior padrão (256 passos) volta ao começo.
// Antes a nota seguinte ia para o tick 61440, depois do fim do padrão: tocava no lugar errado ou sumia no SONG.

#include "SelfTestKit.h"

namespace whynot::selftest
{

void runStepRecordWrapSelfTest (SelfTestContext& ctx)
{
    auto& rep = ctx.rep;
    auto& app = ctx.app;
    auto& model = ctx.model;

    rep.section ("Gravação passo a passo: no fim do padrão, o cursor volta ao começo (25/12)"_t);
    app.run ("project.new");
    const auto ch = app.run ("channel.addSynth", args ({ { "name", "Teclas" } })).value["channel"].toString();
    const auto on = app.run ("pianoroll.stepRecord", args ({ { "on", true }, { "channel", ch }, { "at", 61200 }, { "length", 240 } }));

    for (int key : { 60, 62 })
    {
        app.run ("live.note", args ({ { "key", key }, { "on", true }, { "channel", ch } }));
        app.run ("live.note", args ({ { "key", key }, { "on", false }, { "channel", ch } }));
    }

    app.run ("pianoroll.stepRecord", args ({ { "on", false } }));

    const auto* pat = model.get().currentPatternPtr();
    const auto* notes = pat != nullptr ? pat->notesFor (ch) : nullptr;
    juce::StringArray where;
    bool inside = notes != nullptr && notes->size() == 2;

    if (notes != nullptr)
        for (auto& n : *notes)
        {
            where.add (juce::String (n.start) + ":" + juce::String (n.key));
            inside = inside && n.start + n.length <= pat->lengthTicks();
        }

    rep.check (on.ok && inside && where.contains ("61200:60") && where.contains ("0:62"),
               "a última nota cabe no fim e a seguinte volta ao tick 0 ("_t + where.joinIntoString (" ") + ", padrão de "
                   + juce::String (pat != nullptr ? pat->lengthTicks() : -1) + " ticks)");
    app.run ("project.new");
}

} // namespace whynot::selftest
