// Autoteste de checar o mono e a fase (12/12):
// - dsp::measureMono em sinais feitos à mão: mono puro (correlação 1, perda 0), fase invertida (correlação -1, some em
//   mono), um lado só (correlação 0, cai uns 3 dB: metade do sinal nos dois lados) e grave invertido com agudo em fase
//   (o grave aberto aparece só na correlação do grave);
// - project.checkMono na mix do synth (no centro): ok, sem conselho de problema; sem som falha.

#include "SelfTestKit.h"
#include "../../dsp/MixCheck.h"

namespace whynot::selftest
{

void runCheckMonoSelfTest (SelfTestContext& ctx)
{
    auto& rep = ctx.rep;
    auto& app = ctx.app;

    rep.section ("Checar o mono e a fase (12/12)"_t);
    const double rate = 48000.0;
    const int n = (int) rate * 4;
    const auto make = [&] (auto left, auto right)
    {
        juce::AudioBuffer<float> b (2, n);

        for (int i = 0; i < n; ++i)
        {
            const double t = i / rate;
            b.setSample (0, i, (float) left (t));
            b.setSample (1, i, (float) right (t));
        }

        return b;
    };
    const auto sine = [] (double hz) { return [hz] (double t) { return 0.25 * std::sin (juce::MathConstants<double>::twoPi * hz * t); }; };
    const auto negSine = [] (double hz) { return [hz] (double t) { return -0.25 * std::sin (juce::MathConstants<double>::twoPi * hz * t); }; };

    const auto same = dsp::measureMono (make (sine (440), sine (440)), rate);
    rep.check (same.correlation > 0.99f && same.lowCorrelation > 0.99f && same.monoLossDb < 0.1f,
               "mono puro: correlação 1 e nada cai ("_t + juce::String (same.monoLossDb, 2) + " dB)");

    const auto inverted = dsp::measureMono (make (sine (440), negSine (440)), rate);
    rep.check (inverted.correlation < -0.99f && inverted.monoLossDb > 30.0f,
               "fase invertida: correlação -1 e o som some em mono ("_t + juce::String (inverted.monoLossDb, 1) + " dB)");

    const auto oneSide = dsp::measureMono (make (sine (440), [] (double) { return 0.0; }), rate);
    rep.check (std::abs (oneSide.correlation) < 0.01f && oneSide.monoLossDb > 2.0f && oneSide.monoLossDb < 4.0f,
               "um lado só: correlação 0 e cai uns 3 dB ("_t + juce::String (oneSide.monoLossDb, 1) + " dB)");

    const auto lowOpen = dsp::measureMono (make ([&] (double t) { return sine (50) (t) + sine (2000) (t); },
                                                 [&] (double t) { return negSine (50) (t) + sine (2000) (t); }), rate);
    rep.check (lowOpen.lowCorrelation < -0.9f && lowOpen.correlation > -0.5f,
               "grave invertido e agudo em fase: só a correlação do grave acusa ("_t + juce::String (lowOpen.lowCorrelation, 2) + ")");

    app.run ("project.new");
    rep.check (! app.run ("project.checkMono").ok, "sem som, falha"_t);
    const auto ch = app.run ("channel.addSynth", args ({ { "name", "Pad" } })).value["channel"].toString();

    if (ch.isEmpty())
        return;

    app.run ("pianoroll.addNotes", args ({ { "channel", ch }, { "unit", "beats" },
                                           { "notes", juce::Array<juce::var> { noteVar (0, 4, 36, false), noteVar (0, 4, 60, false) } } }));
    const auto res = app.run ("project.checkMono", args ({ { "song", false } }));
    rep.check (res.ok && (double) res.value["correlation"] > 0.5 && (double) res.value["monoLossDb"] < 3.0
                   && res.value["advice"].toString().isNotEmpty(),
               "a mix do synth: correlação "_t + res.value["correlation"].toString() + ", perde " + res.value["monoLossDb"].toString()
                   + " dB em mono, ok = " + res.value["ok"].toString());
    app.run ("project.new");
}

} // namespace whynot::selftest
