// Autoteste do glide em VST3 (item 5 da pesquisa, 06/12): o slide do piano roll e o bend por nota chegam a um
// instrumento de terceiros. O WHYNOT Teste Synth (build/test_plugins) registra o MIDI que recebe quando
// WHYNOT_TESTE_MIDI_LOG aponta para um arquivo; aqui o render é lido de volta por esse registro.
// Depende do scan da área Plugins (o catálogo do teste já tem o Teste Synth).

#include "SelfTestKit.h"
#include "../../model/NoteCurves.h"
#include "../../model/WnlFormat.h"

#include <cstdlib>

namespace whynot::selftest
{

namespace
{
    void setMidiLogVariable (const char* value)
    {
       #if JUCE_WINDOWS
        _putenv_s ("WHYNOT_TESTE_MIDI_LOG", value);
       #else
        setenv ("WHYNOT_TESTE_MIDI_LOG", value, 1);
       #endif
    }

    struct MidiLine
    {
        juce::int64 at = 0;
        juce::String type;
        int a = 0, b = 0;
    };

    std::vector<MidiLine> readLog (const juce::File& f)
    {
        std::vector<MidiLine> out;

        for (auto& line : juce::StringArray::fromLines (f.loadFileAsString()))
        {
            auto tokens = juce::StringArray::fromTokens (line, " ", {});

            if (tokens.size() >= 3)
                out.push_back ({ tokens[0].getLargeIntValue(), tokens[1], tokens[2].getIntValue(), tokens[3].getIntValue() });
        }

        return out;
    }

    /** Índice da primeira linha do tipo (com o primeiro número `a` e o segundo `b`, quando >= 0); -1 se não tem. */
    int find (const std::vector<MidiLine>& log, const char* type, int a = -1, int b = -1)
    {
        for (size_t i = 0; i < log.size(); ++i)
            if (log[i].type == type && (a < 0 || log[i].a == a) && (b < 0 || log[i].b == b))
                return (int) i;

        return -1;
    }

    int count (const std::vector<MidiLine>& log, const char* type)
    {
        return (int) std::count_if (log.begin(), log.end(), [type] (const MidiLine& l) { return l.type == type; });
    }
}

void runPluginGlideSelfTest (SelfTestContext& ctx)
{
    auto& rep = ctx.rep;
    auto& app = ctx.app;
    auto& model = ctx.model;

    rep.section ("Glide em VST3: comandos, desfazer e o .wnl"_t);

    juce::String synthId;
    const auto listed = app.run ("plugins.list");

    if (auto* list = listed.value["plugins"].getArray())
        for (auto& d : *list)
            if (d["name"].toString() == "WHYNOT Teste Synth")
                synthId = d["id"];

    if (synthId.isEmpty())
    {
        rep.check (false, "WHYNOT Teste Synth no catálogo (a área Plugins escaneia build/test_plugins)"_t);
        return;
    }

    // antes de abrir o plugin: ele lê a variável no construtor
    const auto log = ctx.work.getChildFile ("glide-midi.txt");
    setMidiLogVariable (log.getFullPathName().toRawUTF8());

    app.run ("project.new");
    const auto added = app.run ("channel.addPlugin", args ({ { "plugin", synthId } }));
    const auto ch = added.value["channel"].toString();
    app.run ("mixer.setSolo", args ({ { "track", added.value["mixerTrack"].toString() }, { "on", true } }));
    app.run ("channel.setMono", args ({ { "channel", ch }, { "on", true } }));
    auto channel = [&] { return model.get().findChannel (ch); };

    rep.check (added.ok && channel() != nullptr && channel()->glideMode == "bend", "canal de VST3 novo: o slide vira pitch bend (padrão)"_t);

    auto r = app.run ("channel.setGlide", args ({ { "channel", ch }, { "mode", "cc" } }));
    const auto json = wnl::toJson (model.get());
    Project back;
    rep.check (r.ok && channel()->glideMode == "cc" && channel()->glideMs == 80.0f && json.contains ("\"glideMode\": \"cc\"")
                   && json == wnl::toJsonReference (model.get()) && wnl::fromJson (json, back).wasOk()
                   && back.findChannel (ch) != nullptr && back.findChannel (ch)->glideMode == "cc",
               "channel.setGlide com mode cc muda só o modo, vai e volta no .wnl"_t);

    app.run ("edit.undo");
    rep.check (channel()->glideMode == "bend" && ! wnl::toJson (model.get()).contains ("glideMode"),
               "desfazer volta ao bend, que não ocupa o .wnl (campo opcional)"_t);

    const auto synth = app.run ("channel.addSynth", args ({ { "preset", "3osc-sub" } })).value["channel"].toString();
    rep.check (! app.run ("channel.setGlide", args ({ { "channel", ch }, { "mode", "mpe" } })).ok
                   && ! app.run ("channel.setGlide", args ({ { "channel", synth }, { "mode", "cc" } })).ok
                   && app.run ("channel.setGlide", args ({ { "channel", synth }, { "ms", 120 } })).ok,
               "recusa modo desconhecido e o modo num instrumento da WHYNOT; o tempo continua valendo em todos"_t);
    app.run ("channel.remove", args ({ { "channel", synth } }));

    Project odd;
    rep.check (wnl::fromJson (json.replace ("\"glideMode\": \"cc\"", "\"glideMode\": \"xyz\""), odd).wasOk()
                   && odd.findChannel (ch) != nullptr && odd.findChannel (ch)->glideMode == "bend",
               "modo estranho no arquivo volta ao bend"_t);

    //--------------------------------------------------------------------------
    rep.section ("Glide em VST3: o MIDI que o plugin recebe"_t);

    // Dó 2 por 2 tempos e um slide para o Sol 2 (7 semitons)
    addNotes (app, ch, { noteVar (0, 2, 36, false), noteVar (2, 2, 43, true) });

    auto render = [&] (const juce::String& name, double* rate = nullptr)
    {
        log.deleteFile();
        const auto wav = ctx.work.getChildFile (name);
        app.run ("project.exportWav", args ({ { "path", wav.getFullPathName() }, { "loops", 1 }, { "what", "pattern" } }));

        if (rate != nullptr)
            *rate = readWav (wav).sampleRate;

        return readLog (log);
    };

    // bend, com o alcance do canal em 12: uma nota só e o pitch wheel sobe 7 st no tempo do glide (80 ms)
    app.run ("channel.setBendRange", args ({ { "channel", ch }, { "semitones", 12 } }));
    {
        double rate = 0.0;
        const auto events = render ("glide-bend.wav", &rate);
        const int target = curves::toWheel (7.0f, 12.0f);
        juce::int64 rampStart = -1, rampEnd = -1;
        bool rising = true;
        int last = curves::wheelCentre;

        for (auto& e : events)
        {
            if (e.type != "pw")
                continue;

            rising = rising && e.a >= last;
            last = e.a;

            if (e.a > curves::wheelCentre && rampStart < 0)
                rampStart = e.at;

            if (e.a == target && rampEnd < 0)
                rampEnd = e.at;
        }

        // o primeiro degrau já vem stepTicks depois do começo: a rampa medida é um pouco menor que o glide
        const double glideMs = rate > 0 && rampStart >= 0 && rampEnd >= 0 ? (double) (rampEnd - rampStart) * 1000.0 / rate : -1.0;
        rep.check (count (events, "on") == 1 && find (events, "on", 36) >= 0,
                   "bend: o plugin recebe só o Dó 2 (o Sol 2 não reataca): "_t + juce::String (count (events, "on")) + " note-on");
        rep.check (rising && last == target && glideMs > 60.0 && glideMs < 100.0,
                   "bend: o pitch wheel sobe até "_t + juce::String (target) + " (+7 st em ±12) em " + juce::String (glideMs, 1) + " ms (80 ms)");
    }

    // alcance menor que o salto: o slide não cabe no pitch wheel e as notas tocam em legato, sem bend
    app.run ("channel.setBendRange", args ({ { "channel", ch }, { "semitones", 2 } }));
    {
        const auto events = render ("glide-curto.wav");
        rep.check (find (events, "on", 43) >= 0 && find (events, "off", 36) > find (events, "on", 43) && count (events, "pw") == 0,
                   "bend com alcance de 2 st e salto de 7: legato, o Dó 2 solta depois do Sol 2 entrar"_t);
    }

    // cc: as duas notas em legato, com o portamento por CC antes do Sol 2
    app.run ("channel.setGlide", args ({ { "channel", ch }, { "mode", "cc" } }));
    {
        const auto events = render ("glide-cc.wav");
        const int on36 = find (events, "on", 36), on43 = find (events, "on", 43);
        const int cc5 = find (events, "cc", 5), cc84 = find (events, "cc", 84);
        const int cc65off = find (events, "cc", 65, 0), cc65on = find (events, "cc", 65, 127);

        rep.check (cc5 >= 0 && events[(size_t) cc5].b == juce::roundToInt (80.0f / 2000.0f * 127.0f) && cc5 < on36,
                   "cc: o tempo do portamento (CC 5) chega antes da primeira nota"_t);
        rep.check (cc65off >= 0 && cc65off < on36 && cc65on > on36 && cc65on < on43 && cc84 > on36 && cc84 < on43
                       && events[(size_t) cc84].b == 36,
                   "cc: portamento desligado no Dó 2; ligado (CC 65) e a nota de origem (CC 84 = 36) antes do Sol 2"_t);
        rep.check (on36 >= 0 && on43 >= 0 && find (events, "off", 36) > on43 && count (events, "pw") == 0,
                   "cc: o plugin recebe as duas notas em legato, sem pitch wheel"_t);
    }

    // o bend por nota (26/10) no VST3: +1 st com o alcance em 12, numa nota sem slide
    app.run ("channel.setGlide", args ({ { "channel", ch }, { "mode", "bend" } }));
    app.run ("channel.setBendRange", args ({ { "channel", ch }, { "semitones", 12 } }));
    app.run ("pianoroll.clear", args ({ { "channel", ch } }));
    {
        const auto added45 = addNotes (app, ch, { noteVar (0, 2, 45, false) });
        auto* ids = added45.value["ids"].getArray();
        const int id = ids != nullptr && ! ids->isEmpty() ? (int) (*ids)[0] : -1;
        app.run ("pianoroll.setNoteCurve", args ({ { "channel", ch }, { "id", id }, { "curve", "pitch" },
                                                   { "points", juce::Array<juce::var> { args ({ { "t", 0 }, { "v", 1 } }) } } }));
        const auto events = render ("glide-nota.wav");
        const int pw = find (events, "pw");
        rep.check (pw >= 0 && events[(size_t) pw].a == curves::toWheel (1.0f, 12.0f) && pw < find (events, "on", 45),
                   "bend por nota: o VST3 recebe o pitch wheel da curva (+1 st em ±12 = "_t + juce::String (curves::toWheel (1.0f, 12.0f))
                       + ") antes da nota");
    }

    setMidiLogVariable ("");
}

} // namespace whynot::selftest
