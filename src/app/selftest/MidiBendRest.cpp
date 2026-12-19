// Autoteste (30/12, leva 32): exportar a música em MIDI com um bloco dobrado (o ajuste fino do passo vira curva de tom)
// seguido de um bloco sem curva. O bloco sem curva não mandava pitch wheel nenhum, e a nota dele saía no arquivo com o
// bend do bloco anterior (o motor já zerava: restPitch do projetor).

#include "SelfTestKit.h"

namespace whynot::selftest
{

void runMidiBendRestSelfTest (SelfTestContext& ctx)
{
    auto& rep = ctx.rep;
    auto& app = ctx.app;
    auto& model = ctx.model;

    rep.section ("MIDI: o bloco sem curva não herda o bend do anterior (30/12)"_t);

    app.run ("project.new");
    const auto a = model.get().currentPattern;
    const auto ch = app.run ("channel.addSynth").value["channel"].toString();
    app.run ("steps.set", args ({ { "channel", ch }, { "index", 0 }, { "on", true }, { "fine", 50 } }));   // +50 cents
    const auto b = app.run ("pattern.add").value["pattern"].toString();
    app.run ("steps.set", args ({ { "channel", ch }, { "index", 0 }, { "on", true } }));
    app.run ("playlist.addItem", args ({ { "track", 1 }, { "ref", a }, { "start", 0 }, { "unit", "bars" } }));
    app.run ("playlist.addItem", args ({ { "track", 1 }, { "ref", b }, { "start", 1 }, { "unit", "bars" } }));

    const auto file = ctx.work.getChildFile ("bend-descanso.mid");
    const auto exported = app.run ("project.exportMidi", args ({ { "path", file.getFullPathName() }, { "what", "song" },
                                                                 { "channels", juce::Array<juce::var> { ch } } }));

    // a última posição do pitch wheel antes de cada note-on, na ordem das notas
    juce::Array<int> bendAtNote;
    juce::MidiFile midi;

    if (juce::FileInputStream in (file); in.openedOk() && midi.readFrom (in))
        for (int t = 0; t < midi.getNumTracks(); ++t)
        {
            int bend = 8192;

            for (auto* e : *midi.getTrack (t))
            {
                if (e->message.isPitchWheel())
                    bend = e->message.getPitchWheelValue();
                else if (e->message.isNoteOn())
                    bendAtNote.add (bend);
            }
        }

    rep.check (exported.ok && bendAtNote.size() == 2 && bendAtNote[0] > 8192 && bendAtNote[1] == 8192,
               "a nota do bloco dobrado sai com bend e a do bloco seguinte, no centro (pitch wheel nas notas: "_t
                   + [&] { juce::StringArray s; for (int v : bendAtNote) s.add (juce::String (v)); return s.joinIntoString (", "); }() + ")");
}

} // namespace whynot::selftest
