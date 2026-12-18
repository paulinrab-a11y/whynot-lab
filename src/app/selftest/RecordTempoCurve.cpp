// Autoteste (28/12, leva 28): gravar com a curva de andamento. A contagem, o tick de record.state e o lugar de um
// take recuperado depois de uma queda usavam o BPM do projeto: com a curva em 60 e o projeto em 120, a contagem
// durava metade e o take recuperado caía em outro compasso.

#include "SelfTestKit.h"

namespace whynot::selftest
{

void runRecordTempoCurveSelfTest (SelfTestContext& ctx)
{
    auto& rep = ctx.rep;
    auto& app = ctx.app;

    rep.section ("Gravar com a curva de andamento: contagem e take recuperado (28/12)"_t);

    auto* rec = app.recorder();
    rep.check (rec != nullptr, "o app tem gravador"_t);

    if (rec == nullptr)
        return;

    const int countInBefore = rec->settings().countInBars;
    rec->simulateDevice (48000.0, 128, 352);

    // projeto a 120, curva em 60 do começo ao fim: um compasso 4/4 dura 4 s
    app.run ("project.new");
    app.run ("transport.setBpm", args ({ { "bpm", 120.0 } }));
    app.run ("playlist.addItem", args ({ { "kind", "pattern" }, { "track", 1 }, { "start", 0 }, { "length", 16 }, { "unit", "bars" }, { "muted", true } }));
    app.run ("transport.setSongMode", args ({ { "on", true } }));
    const auto lane = app.run ("automation.addLane", args ({ { "target", args ({ { "kind", "tempo" }, { "param", "bpm" } }) } }))
                          .value["lane"].toString();
    app.run ("automation.setPoints", args ({ { "lane", lane }, { "points", juce::Array<juce::var> { args ({ { "t", 0 }, { "value", 60.0 } }) } } }));

    const auto voz = app.run ("mixer.addTrack", args ({ { "name", "Voz" } })).value["track"].toString();
    app.run ("record.arm", args ({ { "track", voz } }));
    app.run ("record.setCountIn", args ({ { "bars", 1 } }));
    app.run ("transport.setPosition", args ({ { "at", 2 }, { "unit", "bars" } }));   // compasso 3: 8 s a 60 BPM

    app.run ("transport.record", args ({ { "on", true } }));
    app.run ("transport.play");
    const int recordFrom = (int) app.run ("record.state").value["recordFrom"];
    const double start = app.getEdit().getTransport().getPosition().inSeconds();
    const bool recording = rec->isRecording();
    app.run ("record.cancel");
    app.run ("transport.record", args ({ { "on", false } }));

    // a contagem: 1 compasso (4 s) e meio tempo (0,5 s) antes dos 8 s
    rep.check (recording && recordFrom == 2 * ticksPerBar4 && std::abs (start - 3.5) < 0.01,
               "com a curva em 60, o take começa no compasso 3 (tick "_t + juce::String (recordFrom)
                   + ") e o transporte 4,5 s antes, em " + juce::String (start, 3) + " s (esperado 3,500)");

    // o take que uma queda deixou: começou aos 8 s, que a 60 BPM é o compasso 3
    AppController::RecoveredTake take;
    take.file = ctx.work.getChildFile ("take-curva.wav");
    take.sampleRate = 48000.0;
    take.numChannels = 1;
    take.numSamples = 4 * 48000;
    take.info.playFromSeconds = 8.0;
    take.info.recordFromSeconds = 8.0;
    const auto question = app.recoveredTakeQuestion (take);
    rep.check (question.contains ("compasso 3"), "o take recuperado que começou aos 8 s entra no compasso 3: "_t + question.replace ("\n", " "));

    app.run ("record.setCountIn", args ({ { "bars", countInBefore } }));
    app.run ("project.new");
}

} // namespace whynot::selftest
