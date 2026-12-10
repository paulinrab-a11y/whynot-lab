// Autoteste da curva de andamento (08/12; docs/fl-x-whynot-2026-12.md item 7: o beat switch e a desaceleração do phonk):
// - o alvo "Andamento" no master (automation.targets), em BPM;
// - a música de 4 compassos a 120 BPM dura 8 s; com a troca para 60 BPM no compasso 2, 14 s; com uma rampa de 120 a
//   60 no compasso 2, os 4 tempos da rampa entre 8/3 e 4·ln 2 s (a rampa do Tracktion fica entre as duas retas);
// - o WAV da música: a nota do compasso 4 começa 10 s depois da primeira;
// - o MIDI da música leva o mapa de andamento; o do padrão, só o BPM do projeto;
// - salvar e abrir mantém a curva; Ctrl+Z desfaz; no PAT, vale o BPM do projeto;
// - a tela: a raia de andamento em BPM, em andamento-curva.png.

#include "SelfTestKit.h"
#include "../../automation/AutomationTarget.h"
#include "../../ui/AutomationLanes.h"
#include "../../ui/Theme.h"

namespace whynot::selftest
{

namespace
{
    bool savePng (juce::Component& c, const juce::File& file)
    {
        juce::Image image (juce::Image::ARGB, juce::jmax (1, c.getWidth()), juce::jmax (1, c.getHeight()), true);
        {
            juce::Graphics g (image);
            g.fillAll (theme::colour::panel);
            g.drawImageAt (c.createComponentSnapshot (c.getLocalBounds(), true, 1.0f), 0, 0);
        }
        file.deleteFile();

        if (juce::FileOutputStream out (file); out.openedOk())
        {
            juce::PNGImageFormat png;
            return png.writeImageToStream (image, out) && image.getWidth() > 0;
        }

        return false;
    }

    juce::var point (int t, double bpm)   { return args ({ { "t", t }, { "value", bpm } }); }

    /** Os andamentos do MIDI (tick, BPM), da trilha 0. */
    std::vector<std::pair<int, double>> midiTempos (const juce::File& file)
    {
        std::vector<std::pair<int, double>> out;
        juce::FileInputStream in (file);
        juce::MidiFile midi;

        if (! in.openedOk() || ! midi.readFrom (in) || midi.getNumTracks() == 0)
            return out;

        const auto* track = midi.getTrack (0);

        for (int i = 0; i < track->getNumEvents(); ++i)
        {
            const auto& m = track->getEventPointer (i)->message;

            if (m.isTempoMetaEvent())
                out.push_back ({ juce::roundToInt (m.getTimeStamp()), 60.0 / m.getTempoSecondsPerQuarterNote() });
        }

        return out;
    }

    /** A primeira amostra acima de 10% do pico, a partir de `fromSeconds`, em segundos; -1 se não há. */
    double onsetAfter (const Audio& a, double fromSeconds)
    {
        float peak = 0.0f;

        for (int ch = 0; ch < a.buffer.getNumChannels(); ++ch)
            peak = juce::jmax (peak, a.buffer.getMagnitude (ch, 0, a.buffer.getNumSamples()));

        for (int i = juce::jmax (0, (int) (fromSeconds * a.sampleRate)); i < a.buffer.getNumSamples(); ++i)
            for (int ch = 0; ch < a.buffer.getNumChannels(); ++ch)
                if (std::abs (a.buffer.getSample (ch, i)) > 0.1f * peak)
                    return i / a.sampleRate;

        return -1.0;
    }
}

void runTempoSelfTest (SelfTestContext& ctx)
{
    auto& rep = ctx.rep;
    auto& app = ctx.app;
    auto& model = ctx.model;
    auto P = [&model]() -> const Project& { return model.get(); };
    auto seconds = [&app] { return app.getProjector().lengthSeconds(); };

    rep.section ("Curva de andamento: beat switch e rampa (pesquisa FL x WHYNOT, 08/12)"_t);

    // 4 compassos na música, uma nota curta no começo de cada um, a 120 BPM
    app.run ("project.new");
    app.run ("transport.setBpm", args ({ { "bpm", 120.0 } }));
    const auto synth = app.run ("channel.addSynth").value["channel"].toString();
    addNotes (app, synth, { noteVar (0, 0.25, 60, false) });

    for (int b = 0; b < 4; ++b)
        app.run ("playlist.addItem", args ({ { "track", 1 }, { "start", b }, { "length", 1 }, { "unit", "bars" } }));

    app.run ("transport.setSongMode", args ({ { "on", true } }));
    const int bar = ticksPerBar4;
    const double plain = seconds();

    // o alvo, no master
    const auto targets = app.run ("automation.targets", args ({ { "track", masterTrackId } }));
    juce::String listed = targets.ok ? juce::String ("sem o alvo") : "erro: "_t + targets.error;
    juce::StringArray kinds;
    bool tempoOk = false;

    if (auto* list = targets.value["targets"].getArray())
        for (auto& t : *list)
        {
            kinds.add (t["target"]["kind"].toString());

            if (t["target"]["kind"].toString() == "tempo")
            {
                listed = t["name"].toString() + ", " + juce::String ((double) t["value"], 0) + " " + t["unit"].toString();
                tempoOk = t["name"].toString() == "Andamento"_t && std::abs ((double) t["value"] - 120.0) < 1.0e-3 && t["unit"].toString() == "BPM";
            }
        }

    if (listed == "sem o alvo")
        listed << " (" << kinds.joinIntoString (", ") << ")";

    rep.check (synth.isNotEmpty() && tempoOk && std::abs (plain - 8.0) < 1.0e-3,
               "o master oferece o Andamento ("_t + listed + "); sem curva, a música de 4 compassos dura " + juce::String (plain, 3)
                   + " s" + (synth.isEmpty() ? " (sem o canal de synth)" : ""));

    const auto laneId = app.run ("automation.addLane", args ({ { "target", args ({ { "kind", "tempo" }, { "param", "bpm" } }) } }))
                            .value["lane"].toString();

    auto setPoints = [&] (const juce::String& lane, juce::Array<juce::var> pts)
    {
        return app.run ("automation.setPoints", args ({ { "lane", lane }, { "points", pts } })).ok;
    };

    // beat switch: 120 no primeiro compasso, 60 do segundo em diante
    const bool switched = setPoints (laneId, { point (0, 120.0), point (bar - 1, 120.0), point (bar, 60.0) });
    const double afterSwitch = seconds();
    rep.check (laneId.isNotEmpty() && switched && std::abs (afterSwitch - 14.0) < 2.0e-3,
               "troca para 60 BPM no compasso 2: 2 s + 3 compassos de 4 s = "_t + juce::String (afterSwitch, 3) + " s (esperado 14)");

    // o WAV: a nota do compasso 4 sai 10 s depois da primeira
    {
        const auto wav = ctx.work.getChildFile ("andamento.wav");
        app.run ("project.exportWav", args ({ { "path", wav.getFullPathName() }, { "what", "song" } }));
        const auto audio = readWav (wav);
        const double first = audio.valid ? onsetAfter (audio, 0.0) : -1.0;
        const double fourth = audio.valid ? onsetAfter (audio, 9.0) : -1.0;
        const double length = audio.valid ? audio.buffer.getNumSamples() / audio.sampleRate : 0.0;
        rep.check (first >= 0.0 && std::abs (fourth - first - 10.0) < 0.01 && length >= 14.0,
                   "no WAV, a nota do compasso 4 começa "_t + juce::String (fourth - first, 3) + " s depois da primeira (esperado 10); "
                       + juce::String (length, 2) + " s de arquivo");
    }

    // o MIDI da música leva a troca; o do padrão fica no BPM do projeto
    {
        const auto mid = ctx.work.getChildFile ("andamento.mid");
        app.run ("project.exportMidi", args ({ { "path", mid.getFullPathName() }, { "what", "song" } }));
        const auto song = midiTempos (mid);
        app.run ("project.exportMidi", args ({ { "path", mid.getFullPathName() }, { "what", "pattern" } }));
        const auto pattern = midiTempos (mid);
        const bool songOk = song.size() == 3 && song.back().first == bar && std::abs (song.back().second - 60.0) < 0.01
                            && std::abs (song.front().second - 120.0) < 0.01;
        rep.check (songOk && pattern.size() == 1 && std::abs (pattern.front().second - 120.0) < 0.01,
                   "o MIDI da música leva o mapa ("_t + juce::String ((int) song.size()) + " andamentos, 60 BPM no tick "
                       + juce::String (song.empty() ? -1 : song.back().first) + "); o do padrão, só 120 BPM");
    }

    // salvar e abrir de novo: a curva volta e a música continua com 14 s
    {
        const auto file = ctx.work.getChildFile ("andamento.wnl");
        const bool saved = app.run ("project.save", args ({ { "path", file.getFullPathName() } })).ok;
        const bool opened = app.run ("project.open", args ({ { "path", file.getFullPathName() } })).ok;
        app.run ("transport.setSongMode", args ({ { "on", true } }));
        rep.check (saved && opened && P().laneFor (automation::tempoTarget()) != nullptr && std::abs (seconds() - 14.0) < 2.0e-3,
                   "salvar e abrir: a curva de andamento volta ("_t + juce::String (seconds(), 3) + " s)");
    }

    // rampa: 120 até o compasso 2, cai reta a 60 até o compasso 3; os 4 tempos da rampa duram 4·ln 2 s
    const auto* lane = P().laneFor (automation::tempoTarget());
    const auto reopenedId = lane != nullptr ? lane->id : juce::String();
    const bool ramped = setPoints (reopenedId, { point (0, 120.0), point (bar, 120.0), point (2 * bar, 60.0) });
    // A rampa do Tracktion fica entre a reta no tempo (4 tempos em 8/3 s) e a reta nos tempos musicais (4·ln 2 s).
    const double ramp = seconds() - 10.0;
    rep.check (ramped && ramp > 8.0 / 3.0 - 0.01 && ramp < 4.0 * std::log (2.0) + 0.01,
               "rampa de 120 a 60 BPM no compasso 2: os 4 tempos levam "_t + juce::String (ramp, 3) + " s (entre 2,667 e 2,773; a 120 seriam 2, a 60 seriam 4)");

    // Ctrl+Z volta à troca; no PAT, a curva não vale (um andamento só no motor, o do projeto)
    app.run ("edit.undo");
    const double undone = seconds();
    app.run ("transport.setSongMode", args ({ { "on", false } }));
    auto& tempos = app.getEdit().tempoSequence;
    const bool patternPlain = tempos.getNumTempos() == 1 && std::abs (tempos.getTempos()[0]->getBpm() - 120.0) < 1.0e-6;
    app.run ("transport.setSongMode", args ({ { "on", true } }));
    rep.check (std::abs (undone - 14.0) < 2.0e-3 && patternPlain && tempos.getNumTempos() > 1,
               "Ctrl+Z volta à troca ("_t + juce::String (undone, 3) + " s); no PAT, o motor toca só a 120 BPM; de volta ao SONG, a curva vale"_t);

    // a tela: a raia de andamento com uma rampa, em BPM
    {
        setPoints (reopenedId, { point (0, 140.0), point (2 * bar, 140.0), point (3 * bar, 70.0) });
        theme::LookAndFeel laf;
        juce::Component parent;   // fora da área de trabalho: não rouba o foco de ninguém
        parent.setLookAndFeel (&laf);
        AutomationLanes lanes (app);
        parent.setSize (1100, 400);
        parent.addAndMakeVisible (lanes);
        lanes.refresh (P());
        lanes.setView (0.0, 1000.0f / (float) (4 * bar));
        lanes.setBounds (0, 0, 1100, lanes.getIdealHeight());
        rep.check (savePng (lanes, ctx.work.getChildFile ("andamento-curva.png")), "captura da raia de andamento (andamento-curva.png)"_t);
        parent.removeChildComponent (&lanes);
        parent.setLookAndFeel (nullptr);
    }

    app.run ("project.new");
}

} // namespace whynot::selftest
