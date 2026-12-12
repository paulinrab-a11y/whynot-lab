// Autoteste do teclado MIDI físico encaixando na escala (12/12; docs/fl-x-whynot-2026-12.md, seção 3):
// - com o encaixe ligado, as notas do controlador vão pelo caminho direto do RecordEngine; desligado, não;
// - uma nota do controlador em Lá menor (Dó# 61) sai Dó (60) no Capture MIDI, como a do teclado do computador;
// - desligar com a tecla apertada solta a nota que soou (nenhuma nota pendurada).
// Sem placa nem controlador no autoteste: a nota entra pelo simulateControllerNote, o mesmo onDirectNote do aparelho.

#include "SelfTestKit.h"
#include "../../record/RecordEngine.h"

namespace whynot::selftest
{

void runMidiScaleSnapSelfTest (SelfTestContext& ctx)
{
    auto& rep = ctx.rep;
    auto& app = ctx.app;
    auto& model = ctx.model;

    rep.section ("Teclado MIDI físico encaixando na escala (12/12)"_t);

    auto* rec = app.recorder();

    if (rec == nullptr)
    {
        rep.check (false, "o RecordEngine existe"_t);
        return;
    }

    app.run ("project.new");
    app.run ("project.setKey", args ({ { "root", "A" }, { "scale", "minor" } }));
    const auto ch = app.run ("channel.addSynth").value["channel"].toString();
    app.setLiveChannel (ch);

    app.run ("live.setScaleSnap", args ({ { "on", false } }));
    const bool offDirect = rec->directNotesOn();
    app.run ("live.setScaleSnap", args ({ { "on", true } }));
    const bool onDirect = rec->directNotesOn();
    rep.check (! offDirect && onDirect,
               "encaixe ligado: as notas do controlador vão pelo caminho direto (desligado, tocam pelo Tracktion)"_t);

    auto captured = [&]
    {
        juce::StringArray out;
        app.run ("pattern.add");

        if (app.run ("record.captureMidi", args ({ { "channel", ch } })).ok)
            if (const auto* pat = model.get().currentPatternPtr())
                if (const auto* notes = pat->notesFor (ch))
                    for (auto& n : *notes)
                        out.add (juce::String (n.key) + (n.length > 0 ? "" : "!"));

        return out.joinIntoString (" ");
    };

    app.clearCapture();
    rec->simulateControllerNote (61, 100, true);
    rec->simulateControllerNote (61, 0, false);
    rec->simulateControllerNote (69, 100, true);
    rec->simulateControllerNote (69, 0, false);
    const auto snapped = captured();
    rep.check (snapped == "60 69", "em Lá menor, o Dó# (61) e o Lá (69) do controlador saem "_t + snapped + " (esperado 60 69)");

    // desligar com a tecla apertada: a nota encaixada (Dó) solta na hora
    app.clearCapture();
    rec->simulateControllerNote (61, 100, true);
    app.run ("live.setScaleSnap", args ({ { "on", false } }));
    const auto released = captured();
    rep.check (released == "60" && ! rec->directNotesOn(),
               "desligar com a tecla apertada solta a nota que soou ("_t + released + "), sem ficar pendurada");
}

} // namespace whynot::selftest
