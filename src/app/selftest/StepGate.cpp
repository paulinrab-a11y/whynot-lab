// Autoteste da duração (gate) por passo (11/12; docs/fl-x-whynot-2026-12.md 2.1, "release por passo" do graph editor):
// - steps.set gate: a nota do passo dura gate % do passo (lido no MIDI exportado); 0 = automática, até o próximo passo;
// - no roll, cada golpe dura gate % do golpe; sem gate o som é o de antes, amostra por amostra;
// - os limites (0 a 100), o desfazer, e o .wnl grava "gate" só nos passos com duração e reabre igual.

#include "SelfTestKit.h"
#include "../../model/WnlFormat.h"

namespace whynot::selftest
{

namespace
{
    // as notas do arquivo: (começo, duração), em semínimas, na ordem
    std::vector<std::pair<double, double>> noteLengths (const juce::File& file)
    {
        std::vector<std::pair<double, double>> out;
        juce::MidiFile midi;
        juce::FileInputStream in (file);

        if (! in.openedOk() || ! midi.readFrom (in))
            return out;

        const double tpq = juce::jmax (1, (int) midi.getTimeFormat());

        for (int t = 0; t < midi.getNumTracks(); ++t)
        {
            juce::MidiMessageSequence seq (*midi.getTrack (t));
            seq.updateMatchedPairs();

            for (auto* e : seq)
                if (e->message.isNoteOn() && e->noteOffObject != nullptr)
                    out.push_back ({ e->message.getTimeStamp() / tpq,
                                     (e->noteOffObject->message.getTimeStamp() - e->message.getTimeStamp()) / tpq });
        }

        std::sort (out.begin(), out.end());
        return out;
    }

    juce::String describe (const std::vector<std::pair<double, double>>& notes)
    {
        juce::StringArray s;

        for (auto [start, length] : notes)
            s.add (juce::String (start, 3) + "+" + juce::String (length, 3));

        return s.joinIntoString (", ");
    }
}

void runStepGateSelfTest (SelfTestContext& ctx)
{
    auto& rep = ctx.rep;
    auto& app = ctx.app;
    auto& model = ctx.model;
    const auto& work = ctx.work;

    rep.section ("Duração (gate) por passo no channel rack (pesquisa FL x WHYNOT, 11/12)"_t);
    app.run ("project.new");
    app.run ("pattern.setLength", args ({ { "steps", 16 } }));

    const auto ch = app.run ("channel.addSynth", args ({ { "name", "Gate" } })).value["channel"].toString();
    rep.check (ch.isNotEmpty(), "canal do WHYNOT Synth"_t);

    if (ch.isEmpty())
        return;

    app.run ("steps.setGrid", args ({ { "channel", ch }, { "grid", "x...x...x...x..." } }));

    int files = 0;
    const auto exportMidi = [&]
    {
        const auto f = work.getChildFile ("gate_" + juce::String (++files) + ".mid");
        f.deleteFile();
        app.run ("project.exportMidi", args ({ { "path", f.getFullPathName() }, { "what", "pattern" }, { "channels", juce::Array<juce::var> { ch } } }));
        return noteLengths (f);
    };
    const auto render = [&]
    {
        const auto f = work.getChildFile ("gate_" + juce::String (++files) + ".wav");
        app.run ("project.exportWav", args ({ { "path", f.getFullPathName() }, { "loops", 1 }, { "what", "pattern" } }));
        return readWav (f);
    };
    const auto near = [] (double a, double b) { return std::abs (a - b) < 0.01; };
    const auto stepAt = [&] (int index) -> const Step& { return model.get().currentPatternPtr()->steps.at (ch)[(size_t) index]; };

    const auto plain = render();
    auto notes = exportMidi();
    rep.check (notes.size() == 4 && near (notes[0].second, 1.0) && near (notes[1].second, 1.0),
               "sem gate: cada passo dura até o próximo, 1 tempo ("_t + describe (notes) + ")");

    app.run ("steps.set", args ({ { "channel", ch }, { "index", 4 }, { "gate", 0 } }));
    rep.check (plain.valid && maxDiff (plain, render()) == 0.0f, "gate 0: o som é o de antes, amostra por amostra"_t);

    const auto set = app.run ("steps.set", args ({ { "channel", ch }, { "index", 4 }, { "gate", 50 } }));
    app.run ("steps.set", args ({ { "channel", ch }, { "index", 8 }, { "gate", 100 } }));
    notes = exportMidi();
    rep.check (set.ok && notes.size() == 4 && near (notes[1].first, 1.0) && near (notes[1].second, 0.125),
               "gate 50%: o passo 5 dura meio 1/16 (0,125 tempo)"_t);
    rep.check (notes.size() == 4 && near (notes[2].second, 0.25) && near (notes[0].second, 1.0),
               "gate 100% dura um 1/16 inteiro; os passos sem gate seguem automáticos ("_t + describe (notes) + ")");

    // no roll, cada golpe dura gate % do golpe
    app.run ("steps.set", args ({ { "channel", ch }, { "index", 12 }, { "roll", 2 }, { "gate", 50 } }));
    notes = exportMidi();
    rep.check (notes.size() == 5 && near (notes[3].second, 0.0625) && near (notes[4].first, 3.125) && near (notes[4].second, 0.0625),
               "roll 2 com gate 50%: dois golpes de 1/32 pela metade ("_t + describe (notes) + ")");

    app.run ("steps.set", args ({ { "channel", ch }, { "index", 4 }, { "gate", 250 } }));
    rep.check (stepAt (4).gate == 100, "fora da faixa: 250 vira 100%"_t);
    app.run ("edit.undo");
    rep.check (stepAt (4).gate == 50, "desfazer volta a duração de antes"_t);

    {
        const auto wnl = work.getChildFile ("Gate Teste").getChildFile ("Gate Teste.wnl");
        rep.check (wnl::toJson (model.get()).contains ("\"gate\"") && app.run ("project.save", args ({ { "path", wnl.getFullPathName() } })).ok,
                   "o .wnl grava a duração do passo"_t);
        app.run ("project.new");
        rep.check (app.run ("project.open", args ({ { "path", wnl.getFullPathName() } })).ok && stepAt (4).gate == 50 && stepAt (0).gate == 0,
                   "reabre com a duração em 50% (e o passo sem gate em automática)"_t);
    }

    app.run ("project.new");
    rep.check (! wnl::toJson (model.get()).contains ("\"gate\""), "projeto sem gate: o .wnl não ganha campo novo"_t);
}

} // namespace whynot::selftest
