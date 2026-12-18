// Autoteste (26/12, leva 26): reamostrar, renderizar o canal e consolidar passam o trecho em ticks para o render, que
// converte pela curva de andamento. Antes eles convertiam com o BPM do projeto: com 120 BPM no compasso 1 e 60 do 2 em
// diante, o compasso 2 reamostrado saía com 2 s (o pedaço errado da música) num bloco de 4 s.

#include "SelfTestKit.h"

namespace whynot::selftest
{

void runRenderRangeTempoSelfTest (SelfTestContext& ctx)
{
    auto& rep = ctx.rep;
    auto& app = ctx.app;

    rep.section ("Curva de andamento ao reamostrar (26/12)"_t);

    // 4 compassos na música, uma nota no começo de cada um; 120 BPM no compasso 1, 60 do 2 em diante
    app.run ("project.new");
    app.run ("transport.setBpm", args ({ { "bpm", 120.0 } }));
    const auto synth = app.run ("channel.addSynth").value["channel"].toString();
    addNotes (app, synth, { noteVar (0, 0.25, 60, false) });

    for (int b = 0; b < 4; ++b)
        app.run ("playlist.addItem", args ({ { "track", 1 }, { "start", b }, { "length", 1 }, { "unit", "bars" } }));

    const int bar = ticksPerBar4;
    const auto lane = app.run ("automation.addLane", args ({ { "target", args ({ { "kind", "tempo" }, { "param", "bpm" } }) } }))
                          .value["lane"].toString();
    auto point = [] (int t, double bpm) { return args ({ { "t", t }, { "value", bpm } }); };
    app.run ("automation.setPoints", args ({ { "lane", lane }, { "points", juce::Array<juce::var> { point (0, 120.0), point (bar - 1, 120.0),
                                                                                                    point (bar, 60.0) } } }));

    // o compasso 2 inteiro, a 60 BPM: 4 s
    const auto resampled = app.run ("project.resample", args ({ { "from", bar }, { "to", 2 * bar } }));
    const auto audio = resampled.ok ? readWav (juce::File (resampled.value["path"].toString())) : Audio();
    const double length = audio.valid ? audio.buffer.getNumSamples() / audio.sampleRate : 0.0;
    rep.check (resampled.ok && std::abs (length - 4.0) < 0.01,
               "o compasso 2 a 60 BPM reamostrado tem "_t + juce::String (length, 3) + " s (esperado 4)"
                   + (resampled.ok ? juce::String() : ": " + resampled.error));

    app.run ("project.new");
}

} // namespace whynot::selftest
