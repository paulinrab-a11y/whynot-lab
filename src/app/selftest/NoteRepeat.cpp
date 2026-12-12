// Autoteste do note repeat no piano roll (12/12; docs/fl-x-whynot-2026-12.md, seção 3):
// - pianoroll.transform op=repeat rate=1/16 numa nota de um tempo: no piano roll ela fica uma nota só, e toca 4 golpes
//   de 1/16 (240 ticks) no mesmo lugar e com a mesma tecla;
// - a nota esticada para 2 tempos toca 8 golpes, sem refazer nada; rate=off volta a 1 golpe;
// - o campo vai no .wnl (opcional, toJson igual ao toJsonReference) e volta igual; Ctrl+Z desfaz o repeat.

#include "SelfTestKit.h"
#include "../../engine/Projector.h"
#include "../../model/WnlFormat.h"

namespace whynot::selftest
{

void runNoteRepeatSelfTest (SelfTestContext& ctx)
{
    auto& rep = ctx.rep;
    auto& app = ctx.app;
    auto& model = ctx.model;

    rep.section ("Note repeat no piano roll (12/12)"_t);

    app.run ("project.new");
    const auto ch = app.run ("channel.addSynth").value["channel"].toString();
    addNotes (app, ch, { juce::var (args ({ { "t", 0 }, { "len", 1 }, { "key", 64 }, { "vel", 90 } })) });

    auto played = [&]
    {
        const auto& p = model.get();
        const auto* pat = p.currentPatternPtr();
        const auto* c = p.findChannel (ch);
        return pat != nullptr && c != nullptr ? Projector::notesFor (p, *pat, *c, pat->lengthTicks()) : std::vector<Note>();
    };

    auto noteCount = [&]
    {
        const auto* pat = model.get().currentPatternPtr();
        const auto* notes = pat != nullptr ? pat->notesFor (ch) : nullptr;
        return notes != nullptr ? (int) notes->size() : -1;
    };

    const auto set = app.run ("pianoroll.transform", args ({ { "channel", ch }, { "op", "repeat" }, { "rate", "1/16" } }));
    const auto hits = played();
    bool grid = hits.size() == 4;

    for (size_t i = 0; grid && i < hits.size(); ++i)
        grid = hits[i].start == (int) i * 240 && hits[i].length == 240 && hits[i].key == 64 && hits[i].velocity == 90;

    rep.check (set.ok && (int) set.value["changed"] == 1 && noteCount() == 1 && grid,
               "repeat 1/16 numa nota de um tempo: no piano roll continua 1 nota, e toca "_t + juce::String ((int) hits.size())
                   + " golpes de 240 ticks (esperado 4)");

    // esticar a nota: os golpes acompanham, sem refazer o repeat
    const auto* pat = model.get().currentPatternPtr();
    const int id = pat != nullptr && pat->notesFor (ch) != nullptr && ! pat->notesFor (ch)->empty() ? pat->notesFor (ch)->front().id : -1;
    app.run ("pianoroll.updateNotes", args ({ { "channel", ch },
                                              { "notes", juce::Array<juce::var> { juce::var (args ({ { "id", id }, { "len", 2 * ticksPerBeat } })) } } }));
    const auto longer = played();
    rep.check (longer.size() == 8, "a nota esticada para 2 tempos toca "_t + juce::String ((int) longer.size()) + " golpes (esperado 8)");

    // .wnl: o campo é opcional e volta igual
    const auto json = wnl::toJson (model.get());
    Project back;
    const bool loaded = wnl::fromJson (json, back).wasOk();
    const auto* bpat = back.currentPatternPtr();
    const auto* bnotes = bpat != nullptr ? bpat->notesFor (ch) : nullptr;
    rep.check (json.contains ("\"repeat\": 240") && json == wnl::toJsonReference (model.get()) && loaded
                   && bnotes != nullptr && bnotes->size() == 1 && bnotes->front().repeat == 240,
               "no .wnl: campo opcional \"repeat\", toJson igual ao toJsonReference, e volta igual"_t);

    // desligar e desfazer
    const auto off = app.run ("pianoroll.transform", args ({ { "channel", ch }, { "op", "repeat" }, { "rate", "off" } }));
    const auto single = played();
    app.run ("edit.undo");
    const auto undone = played();
    const auto bad = app.run ("pianoroll.transform", args ({ { "channel", ch }, { "op", "repeat" }, { "rate", "1/5" } }));
    rep.check (off.ok && single.size() == 1 && undone.size() == 8 && ! bad.ok,
               "rate off volta a 1 golpe; desfazer traz o repeat de volta ("_t + juce::String ((int) undone.size())
                   + " golpes); rate desconhecido dá erro");
}

} // namespace whynot::selftest
