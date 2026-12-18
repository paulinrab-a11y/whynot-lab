// Autoteste (27/12, leva 27): o relógio da gravação de automação (o tick onde cai o ponto de quem mexe no fader) com a
// curva de andamento. Ele convertia a posição do transporte com o BPM do projeto: com a curva em 60 e o projeto em
// 120, o ponto caía no dobro do tick e tocava atrasado.

#include "SelfTestKit.h"
#include "../AutomationRecording.h"

namespace whynot::selftest
{

void runAutomationRecordTempoSelfTest (SelfTestContext& ctx)
{
    auto& rep = ctx.rep;
    auto& app = ctx.app;

    rep.section ("Gravar automação com a curva de andamento (27/12)"_t);

    auto* recorder = app.automationRecorder();
    rep.check (recorder != nullptr, "o app tem o gravador de automação"_t);

    if (recorder == nullptr)
        return;

    app.run ("project.new");
    app.run ("transport.setBpm", args ({ { "bpm", 120.0 } }));
    const auto synth = app.run ("channel.addSynth").value["channel"].toString();
    addNotes (app, synth, { noteVar (0, 0.25, 60, false) });
    app.run ("playlist.addItem", args ({ { "track", 1 }, { "start", 0 }, { "length", 8 }, { "unit", "bars" } }));
    app.run ("transport.setSongMode", args ({ { "on", true } }));
    const auto lane = app.run ("automation.addLane", args ({ { "target", args ({ { "kind", "tempo" }, { "param", "bpm" } }) } }))
                          .value["lane"].toString();
    app.run ("automation.setPoints", args ({ { "lane", lane }, { "points", juce::Array<juce::var> { args ({ { "t", 0 }, { "value", 60.0 } }) } } }));

    // sem placa de som o transporte não toca: a agulha parada em 4 s dá o mesmo tick que o relógio daria tocando
    app.getEdit().getTransport().setPosition (te::TimePosition::fromSeconds (4.0));
    const int tick = recorder->transportTick();
    const double expected = app.positionInSteps() * ticksPerStep;   // pelo mapa de tempo, como o Projector põe os pontos

    rep.check (std::abs (tick - expected) < 1.0,
               "aos 4 s, com a curva em 60 BPM, o ponto gravado cai no tick "_t + juce::String (tick)
                   + " (esperado " + juce::String (juce::roundToInt (expected)) + ")");

    app.run ("project.new");
}

} // namespace whynot::selftest
