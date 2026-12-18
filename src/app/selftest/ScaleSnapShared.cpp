// Autoteste (25/12, leva 25): com o encaixe na escala, duas teclas que caem na mesma nota não cortam uma à outra.
// Antes, soltar uma delas mandava o note-off da nota que a outra ainda segurava, tirava a nota do acorde ao vivo e
// a captura de MIDI guardava duas notas cortadas no lugar de uma.

#include "SelfTestKit.h"

namespace whynot::selftest
{

void runScaleSnapSharedSelfTest (SelfTestContext& ctx)
{
    auto& rep = ctx.rep;
    auto& app = ctx.app;
    auto& model = ctx.model;

    rep.section ("Encaixar na escala: duas teclas na mesma nota (25/12)"_t);
    app.run ("project.new");
    app.run ("project.setKey", args ({ { "root", "C" }, { "scale", "major" } }));
    const auto ch = app.run ("channel.addSynth").value["channel"].toString();
    app.run ("live.setScaleSnap", args ({ { "on", true } }));
    app.clearCapture();

    // Dó# (61) cai em Dó; com Mi e Sol é um Dó maior. Depois o Dó (60) de verdade, e o Dó# solta.
    for (int key : { 61, 64, 67, 60 })
        app.liveNote (ch, key, 100, true);

    const auto before = app.liveChordName();
    app.liveNote (ch, 61, 0, false);
    const auto after = app.liveChordName();

    for (int key : { 64, 67, 60 })
        app.liveNote (ch, key, 0, false);

    rep.check (before == "C" && after == "C" && app.liveChordName().isEmpty(),
               "soltar o Dó# com o Dó ainda apertado mantém o acorde: "_t + before + " -> " + after + " (esperado C -> C)");

    app.run ("pattern.add");
    int dos = 0;

    if (app.run ("record.captureMidi", args ({ { "channel", ch } })).ok)
        if (const auto* pat = model.get().currentPatternPtr())
            if (const auto* notes = pat->notesFor (ch))
                for (auto& n : *notes)
                    dos += n.key == 60 ? 1 : 0;

    rep.check (dos == 1, "a captura guarda um Dó só, do primeiro aperto até a última soltura ("_t + juce::String (dos) + ")");
    app.run ("live.setScaleSnap", args ({ { "on", false } }));
    app.run ("project.new");
}

} // namespace whynot::selftest
