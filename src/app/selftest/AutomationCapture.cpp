// Autoteste do Capturar automação (22/12, pesquisa FL/Ableton item 7): com o AUTO desligado e a música tocando no
// SONG, o que o fader e o pan fizeram fica guardado, e o automation.capture escreve como se tivesse sido gravado.
// Relógio de mentira, sem placa de som, como o autoteste da automação completa.

#include "SelfTestKit.h"
#include "../AutomationRecording.h"
#include "../../automation/AutomationTarget.h"
#include "../../model/WnlFormat.h"

namespace whynot::selftest
{

namespace
{
    bool writeTone (const juce::File& f, double seconds)
    {
        constexpr double rate = 48000.0;
        juce::AudioBuffer<float> b (1, (int) (seconds * rate));

        for (int i = 0; i < b.getNumSamples(); ++i)
            b.setSample (0, i, 0.3f * (float) std::sin (juce::MathConstants<double>::twoPi * 220.0 * i / rate));

        f.getParentDirectory().createDirectory();
        f.deleteFile();
        std::unique_ptr<juce::OutputStream> stream (f.createOutputStream().release());

        if (stream == nullptr)
            return false;

        juce::WavAudioFormat wav;
        auto w = wav.createWriterFor (stream, juce::AudioFormatWriterOptions{}.withSampleRate (rate).withNumChannels (1).withBitsPerSample (24));
        return w != nullptr && w->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
    }

    juce::String db (double v)   { return juce::String (v, 1).replaceCharacter ('.', ','); }
}

void runAutomationCaptureSelfTest (SelfTestContext& ctx)
{
    auto& rep = ctx.rep;
    auto& app = ctx.app;
    auto& model = ctx.model;
    auto* recorder = app.automationRecorder();

    rep.section ("Automação: capturar o que o fader fez sem estar gravando (22/12, pesquisa FL/Ableton)"_t);

    if (recorder == nullptr)
    {
        rep.check (false, "o app tem o gravador de automação"_t);
        return;
    }

    const auto realClock = recorder->clock;
    int now = -1;
    recorder->clock = [&now]() -> std::optional<int> { return now >= 0 ? std::optional<int> (now) : std::nullopt; };
    auto at = [&] (int tick) { now = tick; recorder->poll(); };

    app.run ("automation.setRecording", args ({ { "on", false } }));
    app.run ("project.new");
    app.run ("transport.setSongMode", args ({ { "on", true } }));

    const auto tone = ctx.work.getChildFile ("captura-automacao").getChildFile ("tom.wav");
    writeTone (tone, 4.0);
    const auto added = app.run ("playlist.addItem", args ({ { "path", tone.getFullPathName() }, { "track", 1 }, { "start", 0 },
                                                            { "length", 4 }, { "unit", "bars" } }));
    const auto* ch = model.get().findChannel (added.value["ref"].toString());
    const auto mx = ch != nullptr ? ch->output : juce::String();
    app.run ("mixer.setVolume", args ({ { "track", mx }, { "db", -6.0 } }));

    AutomationTarget volume;
    volume.kind = "mixer";
    volume.track = mx;
    volume.param = "volume";
    const automation::Range fader { -100.0f, 6.0f, automation::Range::Scale::fader };

    const auto nothing = app.run ("automation.capture");
    rep.check (added.ok && mx.isNotEmpty() && ! nothing.ok && nothing.error.contains ("Nada para capturar"),
               "sem ter mexido em nada, capturar explica o que fazer: "_t + nothing.error);

    // a passada: o AUTO desligado, a música tocando; o fader sobe de -30 a 0 dB no 1º compasso, na mão (num gesto de
    // arrasto, como o mixer faz), e fica parado no 2º
    const int lapsBefore = recorder->lapsWritten();   // conta as voltas das seções de gravação de antes
    at (0);
    app.getCommands().beginGesture ("Volume"_t);

    for (int i = 0; i <= 80; ++i)
    {
        const int tick = i * 96;

        if (tick <= ticksPerBar4)
            app.run ("mixer.setVolume", args ({ { "track", mx }, { "db", -30.0 + 30.0 * tick / ticksPerBar4 } }));

        at (tick);
    }

    app.getCommands().endGesture();
    at (-1);   // parou
    rep.check (model.get().laneFor (volume) == nullptr && recorder->lapsWritten() == lapsBefore && ! app.isAutomationRecording(),
               "tocando com o AUTO desligado, mexer no fader não escreve curva nenhuma"_t);

    // outra passada sem mexer em nada (o loop voltou, ou deu play de novo): não apaga a que mexeu
    at (0);
    at (ticksPerBar4);
    at (-1);

    const auto beforeCapture = wnl::toJson (model.get());
    const auto captured = app.run ("automation.capture");
    const auto* lane = model.get().laneFor (volume);
    const auto points = lane != nullptr ? automation::pointsOf (*lane) : std::vector<automation::Point>();
    rep.check (captured.ok && lane != nullptr && points.size() >= 2,
               "capturar depois: a curva do volume nasce com "_t + juce::String ((int) points.size()) + " pontos, da passada que mexeu (a de depois, parada, não apaga)"
                   + (captured.ok ? juce::String() : " " + captured.error));

    if (lane != nullptr)
    {
        auto dbAt = [&] (double tick) { return automation::valueAt (points, fader, tick, 0.0f); };
        const double start = dbAt (0), half = dbAt (ticksPerBar4 / 2), end = dbAt (ticksPerBar4 + ticksPerBar4 / 2);
        rep.check (std::abs (start + 30.0) < 0.6 && std::abs (half + 15.0) < 1.0 && std::abs (end) < 0.2,
                   "a curva capturada: "_t + db (start) + " dB no começo, " + db (half) + " no meio do 1º compasso, " + db (end)
                       + " no 2º (a mão fez -30, -15 e 0)");
    }

    const auto* m = model.get().findMixer (mx);
    rep.check (m != nullptr && std::abs (m->volumeDb + 6.0f) < 0.01f, "o fader (fora da curva) volta ao de antes de mexer: -6 dB"_t);
    rep.check (app.getCommands().undoDescription() == "Capturar automação"_t, "o desfazer diz \"Capturar automação\""_t);
    app.run ("edit.undo");
    rep.check (wnl::toJson (model.get()) == beforeCapture, "um Ctrl+Z tira a curva capturada (o projeto volta igual)"_t);
    app.run ("edit.redo");

    const auto again = app.run ("automation.capture");
    rep.check (! again.ok, "capturar de novo sem mexer não repete a mesma curva"_t);

    // a IA mexendo no fader tocando não é a mão da pessoa: não vira captura
    at (0);
    at (96);
    app.getCommands().beginGesture ("IA: volume"_t);
    app.run ("mixer.setVolume", args ({ { "track", mx }, { "db", -20.0 } }));
    app.getCommands().endGesture();
    at (192);
    at (288);
    at (-1);
    rep.check (! app.run ("automation.capture").ok, "o fader mexido pela IA tocando não vira captura"_t);

    // tocando ainda: capturar no meio pega a passada que está tocando (o pan, aqui)
    AutomationTarget pan = volume;
    pan.param = "pan";
    at (0);
    at (96);
    app.run ("mixer.setPan", args ({ { "track", mx }, { "pan", -0.8 } }));
    at (192);
    app.run ("mixer.setPan", args ({ { "track", mx }, { "pan", 0.8 } }));
    at (288);
    const auto mid = app.run ("automation.capture");
    rep.check (mid.ok && model.get().laneFor (pan) != nullptr, "capturar com a música ainda tocando pega a passada de agora: a curva do pan"_t);
    at (-1);

    // (VST3) a mão no knob do plugin, tocando com o AUTO desligado: capturar escreve a curva dele, e apagar a curva
    // devolve o knob ao valor de antes da passada
    juce::String gainId;

    if (const auto listed = app.run ("plugins.list"); auto* list = listed.value["plugins"].getArray())
        for (auto& d : *list)
            if (d["name"].toString() == "WHYNOT Teste Ganho")
                gainId = d["id"].toString();

    const auto insAdded = gainId.isNotEmpty() ? app.run ("mixer.addPluginInsert", args ({ { "track", mx }, { "plugin", gainId } }))
                                              : CommandResult::fail ("sem plugin");
    const auto ins = insAdded.value["insert"].toString();
    auto* plugin = ins.isNotEmpty() ? app.getProjector().insertPlugin (mx, ins) : nullptr;
    auto gainParam = plugin != nullptr ? plugin->getAutomatableParameterByID ("0") : nullptr;
    rep.check (insAdded.ok && gainParam != nullptr, "o WHYNOT Teste Ganho entra como efeito na trilha (parâmetro 0)"_t
                                                        + (insAdded.ok ? juce::String() : ": " + insAdded.error));

    if (gainParam != nullptr)
    {
        gainParam->setParameter (0.25f, juce::sendNotification);
        at (0);

        for (int i = 0; i <= 40; ++i)
        {
            gainParam->setParameter (0.25f + 0.5f * (float) i / 40.0f, juce::sendNotification);   // como a mão no knob do plugin
            at (i * 48);
        }

        at (-1);
        const auto gainCaptured = app.run ("automation.capture");
        AutomationTarget g;
        g.kind = "insert";
        g.track = mx;
        g.insert = ins;
        g.param = "0";
        const auto* gainLane = model.get().laneFor (g);
        const auto gainPoints = gainLane != nullptr ? automation::pointsOf (*gainLane) : std::vector<automation::Point>();
        rep.check (gainCaptured.ok && gainLane != nullptr && std::abs (automation::positionAt (gainPoints, 960, 0.0f) - 0.5f) < 0.02f,
                   "mexer no knob do VST3 tocando, sem o AUTO, e capturar escreve a curva dele ("_t + juce::String ((int) gainPoints.size())
                       + " pontos, 0,5 no meio)" + (gainCaptured.ok ? juce::String() : " " + gainCaptured.error));

        // a captura que não escreve esquece a base que guardou; com a curva no lugar, a base é dela e fica
        auto& projector = app.getProjector();
        projector.forgetPluginBase (g);
        const auto keptBase = projector.pluginBaseFor (g);

        if (gainLane != nullptr)
            app.run ("automation.removeLane", args ({ { "lane", gainLane->id } }));

        rep.check (std::abs (gainParam->getCurrentValue() - 0.25f) < 0.01f,
                   "apagar a curva capturada: o VST3 volta ao 0,25 de antes da passada ("_t + juce::String (gainParam->getCurrentValue(), 2) + ")");

        projector.rememberPluginBase (g, 0.1f);
        projector.forgetPluginBase (g);
        rep.check (keptBase.has_value() && std::abs (*keptBase - 0.25f) < 0.01f && ! projector.pluginBaseFor (g).has_value(),
                   "captura que não escreve: a base guardada do VST3 sem curva é esquecida (com curva, fica a 0,25 dela)"_t);
    }

    recorder->clock = realClock;
}

} // namespace whynot::selftest
