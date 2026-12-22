// Autoteste (27/12, leva 27): a rampa da curva de andamento no MIDI exportado. O motor toca a rampa (120 a 60 BPM
// no compasso 2) em degraus de 1/4 de tempo; o MIDI segurava 120 até o fim dela e saltava para 60, e toda nota depois
// da rampa saía fora do lugar em relação ao WAV.

#include "SelfTestKit.h"

namespace whynot::selftest
{

void runMidiExportRampSelfTest (SelfTestContext& ctx)
{
    auto& rep = ctx.rep;
    auto& app = ctx.app;

    rep.section ("Rampa de andamento no MIDI exportado (27/12)"_t);

    // uma nota no começo de cada um dos 4 compassos; 120 BPM no compasso 1, rampa até 60 no 2, 60 depois
    app.run ("project.new");
    app.run ("transport.setBpm", args ({ { "bpm", 120.0 } }));
    const auto synth = app.run ("channel.addSynth").value["channel"].toString();
    addNotes (app, synth, { noteVar (0, 0.25, 60, false) });

    for (int b = 0; b < 4; ++b)
        app.run ("playlist.addItem", args ({ { "track", 1 }, { "start", b }, { "length", 1 }, { "unit", "bars" } }));

    app.run ("transport.setSongMode", args ({ { "on", true } }));
    const int bar = ticksPerBar4;
    const auto lane = app.run ("automation.addLane", args ({ { "target", args ({ { "kind", "tempo" }, { "param", "bpm" } }) } }))
                          .value["lane"].toString();
    auto point = [] (int t, double bpm) { return args ({ { "t", t }, { "value", bpm } }); };
    app.run ("automation.setPoints", args ({ { "lane", lane }, { "points", juce::Array<juce::var> { point (0, 120.0), point (bar, 120.0),
                                                                                                    point (2 * bar, 60.0) } } }));

    const auto file = ctx.work.getChildFile ("rampa.mid");
    file.deleteFile();
    const auto exported = app.run ("project.exportMidi", args ({ { "path", file.getFullPathName() }, { "what", "song" } }));

    juce::MidiFile midi;
    juce::FileInputStream in (file);
    const bool read = exported.ok && in.openedOk() && midi.readFrom (in);
    midi.convertTimestampTicksToSeconds();
    std::vector<double> starts;

    for (int t = 0; t < midi.getNumTracks(); ++t)
        for (auto* e : *midi.getTrack (t))
            if (e->message.isNoteOn())
                starts.push_back (e->message.getTimeStamp());

    std::sort (starts.begin(), starts.end());
    double worst = starts.size() == 4 ? 0.0 : 1.0e9;
    juce::String where;

    for (size_t i = 0; i < starts.size() && i < 4; ++i)
    {
        const double engine = app.secondsAt ((int) i * bar);
        const double diff = std::abs (starts[i] - engine);

        if (diff > worst)
        {
            worst = diff;
            where = "compasso "_t + juce::String ((int) i + 1) + ": MIDI " + juce::String (starts[i], 3) + " s, motor " + juce::String (engine, 3) + " s";
        }
    }

    rep.check (read && worst < 0.01, "as notas do MIDI caem onde o motor toca ("_t + juce::String ((int) starts.size()) + " notas; "
                                         + (where.isNotEmpty() ? where : juce::String ("todas iguais")) + ")"
                                         + (exported.ok ? juce::String() : ": " + exported.error));

    // (leva 45) dois blocos do mesmo padrão que se sobrepõem em faixas diferentes: a nota longa do primeiro não pode
    // cortar a do segundo. O corte na mesma tecla valia só dentro de cada bloco, e quem lia o MIDI pareava o note-off
    // do primeiro com a nota do segundo, que saía com metade do tamanho (e sobrava um note-off solto).
    {
        app.run ("project.new");
        app.run ("transport.setBpm", args ({ { "bpm", 120.0 } }));
        const auto lead = app.run ("channel.addSynth").value["channel"].toString();
        addNotes (app, lead, { noteVar (0, 4.0, 64, false) });   // 1 compasso inteiro = 2 s
        app.run ("playlist.addItem", args ({ { "track", 1 }, { "start", 0 }, { "length", 1 }, { "unit", "bars" } }));
        app.run ("playlist.addItem", args ({ { "track", 2 }, { "start", 2 }, { "length", 4 }, { "unit", "beats" } }));
        app.run ("transport.setSongMode", args ({ { "on", true } }));

        const auto overlap = ctx.work.getChildFile ("sobreposto.mid");
        overlap.deleteFile();
        const auto ex = app.run ("project.exportMidi", args ({ { "path", overlap.getFullPathName() }, { "what", "song" } }));
        juce::MidiFile m;
        juce::FileInputStream st (overlap);
        const bool ok = ex.ok && st.openedOk() && m.readFrom (st);
        m.convertTimestampTicksToSeconds();
        int ons = 0, offs = 0;
        double second = -1.0;

        for (int t = 0; t < m.getNumTracks(); ++t)
        {
            juce::MidiMessageSequence seq (*m.getTrack (t));
            seq.updateMatchedPairs();

            for (auto* e : seq)
            {
                ons += e->message.isNoteOn() ? 1 : 0;
                offs += e->message.isNoteOff() ? 1 : 0;

                if (e->message.isNoteOn() && std::abs (e->message.getTimeStamp() - 1.0) < 0.01 && e->noteOffObject != nullptr)
                    second = e->noteOffObject->message.getTimeStamp() - e->message.getTimeStamp();
            }
        }

        rep.check (ok && ons == 2 && offs == 2 && std::abs (second - 2.0) < 0.01,
                   "blocos sobrepostos no MIDI: a nota do segundo bloco dura 2 s e nenhum note-off sobra ("_t + juce::String (second, 3)
                       + " s; " + juce::String (ons) + " note-ons, " + juce::String (offs) + " note-offs)" + (ex.ok ? juce::String() : ": " + ex.error));
    }

    app.run ("project.new");
}

} // namespace whynot::selftest
