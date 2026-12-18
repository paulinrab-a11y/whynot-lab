// Autoteste (26/12, leva 26): o padrão vai até 256 passos (16 compassos). Antes o pianoroll.addNotes e o
// pianoroll.updateNotes aceitavam uma nota depois disso: o comando dava certo, mas a nota nunca tocava. Agora ele
// recusa com o motivo, e a nota que passa do fim é cortada nele, como na captura da gravação.

#include "SelfTestKit.h"

namespace whynot::selftest
{

void runPatternEndNotesSelfTest (SelfTestContext& ctx)
{
    auto& rep = ctx.rep;
    auto& app = ctx.app;
    auto& model = ctx.model;

    rep.section ("Notas depois do fim do padrão (26/12)"_t);

    app.run ("project.new");
    const auto synth = app.run ("channel.addSynth").value["channel"].toString();
    const int end = 256 * ticksPerStep;
    auto note = [] (int t, int len)
    {
        auto o = new juce::DynamicObject();
        o->setProperty ("t", t);
        o->setProperty ("len", len);
        o->setProperty ("key", 60);
        return juce::var (o);
    };
    auto notesNow = [&]() -> std::vector<Note>
    {
        if (const auto* pat = model.get().currentPatternPtr())
            if (auto it = pat->notes.find (synth); it != pat->notes.end())
                return it->second;

        return {};
    };

    const auto past = app.run ("pianoroll.addNotes", args ({ { "channel", synth }, { "notes", juce::Array<juce::var> { note (end, ticksPerStep) } } }));
    rep.check (! past.ok && notesNow().empty(), "a nota no passo 257 é recusada: "_t + (past.ok ? juce::String ("aceita") : past.error));

    const auto last = app.run ("pianoroll.addNotes", args ({ { "channel", synth }, { "notes", juce::Array<juce::var> { note (end - ticksPerStep, 4 * ticksPerStep) } } }));
    const auto kept = notesNow();
    const auto* pat = model.get().currentPatternPtr();
    rep.check (last.ok && kept.size() == 1 && kept[0].length == ticksPerStep && pat != nullptr && pat->lengthSteps == 256,
               "a nota no último passo fica e é cortada no fim do padrão ("_t + juce::String (kept.empty() ? -1 : kept[0].length) + " ticks)");

    const int id = kept.empty() ? -1 : kept[0].id;
    auto move = new juce::DynamicObject();
    move->setProperty ("id", id);
    move->setProperty ("t", end + ticksPerStep);
    const auto moved = app.run ("pianoroll.updateNotes", args ({ { "channel", synth }, { "notes", juce::Array<juce::var> { juce::var (move) } } }));
    const auto after = notesNow();
    rep.check (! moved.ok && after.size() == 1 && after[0].start == end - ticksPerStep,
               "mover a nota para depois do fim é recusado e ela fica onde estava: "_t + (moved.ok ? juce::String ("aceito") : moved.error));

    app.run ("project.new");
}

} // namespace whynot::selftest
