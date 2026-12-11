// Autoteste da rampa de força nos passos (11/12; docs/fl-x-whynot-2026-12.md 2.1, "graph editor: força por passo"):
// - steps.ramp: os passos ligados vão da força "from" à "to" em linha reta, na ordem; os desligados não mudam;
// - crescendo e decrescendo no som (o pico do último golpe contra o do primeiro);
// - limites (fora de 1 a 127), canal sem passo ligado falha, e o desfazer.

#include "SelfTestKit.h"

namespace whynot::selftest
{

void runStepRampSelfTest (SelfTestContext& ctx)
{
    auto& rep = ctx.rep;
    auto& app = ctx.app;
    auto& model = ctx.model;
    const auto& work = ctx.work;

    rep.section ("Rampa de força nos passos (pesquisa FL x WHYNOT, 11/12)"_t);
    app.run ("project.new");
    app.run ("pattern.setLength", args ({ { "steps", 16 } }));
    const auto ch = app.run ("channel.addSynth", args ({ { "name", "Rampa" } })).value["channel"].toString();
    rep.check (ch.isNotEmpty(), "canal do WHYNOT Synth"_t);

    if (ch.isEmpty())
        return;

    const auto steps = [&] { return model.get().currentPatternPtr()->steps.at (ch); };
    const auto velocities = [&]
    {
        juce::StringArray v;

        for (auto& s : steps())
            if (s.on)
                v.add (juce::String (s.velocity));

        return v.joinIntoString (" ");
    };

    rep.check (! app.run ("steps.ramp", args ({ { "channel", ch }, { "from", 40 }, { "to", 127 } })).ok,
               "canal sem passo ligado: a rampa falha com o motivo"_t);

    app.run ("steps.setGrid", args ({ { "channel", ch }, { "grid", "x...x...x...x..." } }));
    app.run ("steps.set", args ({ { "channel", ch }, { "index", 2 }, { "velocity", 55 } }));   // desligado, com força própria
    auto res = app.run ("steps.ramp", args ({ { "channel", ch }, { "from", 40 }, { "to", 127 } }));
    rep.check (res.ok && (int) res.value["on"] == 4 && velocities() == "40 69 98 127", "crescendo 40 a 127 nos 4 golpes ("_t + velocities() + ")");
    rep.check (! steps()[2].on && steps()[2].velocity == 55, "o passo desligado fica como estava"_t);

    int files = 0;
    const auto render = [&]
    {
        const auto f = work.getChildFile ("rampa_" + juce::String (++files) + ".wav");
        app.run ("project.exportWav", args ({ { "path", f.getFullPathName() }, { "loops", 1 }, { "what", "pattern" } }));
        return readWav (f);
    };
    // o pico de cada golpe: a janela do passo 0, 4, 8 e 12 (um tempo cada a 140 bpm)
    const auto hitPeaks = [&] (const Audio& a)
    {
        std::vector<float> peaks;
        const int beat = (int) (beat140 * a.sampleRate);

        for (int i = 0; i < 4 && a.valid; ++i)
            peaks.push_back (a.buffer.getMagnitude (i * beat, juce::jmin (beat, a.buffer.getNumSamples() - i * beat)));

        return peaks;
    };

    const auto up = hitPeaks (render());
    app.run ("steps.ramp", args ({ { "channel", ch }, { "from", 127 }, { "to", 40 } }));
    rep.check (velocities() == "127 98 69 40", "decrescendo 127 a 40 ("_t + velocities() + ")");
    const auto down = hitPeaks (render());

    // do 2º ao 4º golpe: o 1º, no começo do render, sai mais baixo (o synth ainda abrindo), seja qual for a força
    const auto peaks = [] (const std::vector<float>& v)
    {
        juce::StringArray s;

        for (auto x : v)
            s.add (juce::String (x, 3));

        return s.joinIntoString (" ");
    };
    rep.check (up.size() == 4 && up[1] < up[2] && up[2] < up[3], "no som, o crescendo sobe (picos "_t + peaks (up) + ")");
    rep.check (down.size() == 4 && down[1] > down[2] && down[2] > down[3], "e o decrescendo desce (picos "_t + peaks (down) + ")");

    app.run ("steps.ramp", args ({ { "channel", ch }, { "from", -5 }, { "to", 400 } }));
    rep.check (velocities() == "1 43 85 127", "fora da faixa: vira 1 a 127 ("_t + velocities() + ")");
    app.run ("edit.undo");
    rep.check (velocities() == "127 98 69 40", "desfazer volta a rampa de antes"_t);

    app.run ("steps.setGrid", args ({ { "channel", ch }, { "grid", "....x..........." } }));
    app.run ("steps.ramp", args ({ { "channel", ch }, { "from", 33 }, { "to", 127 } }));
    rep.check (velocities() == "33", "um golpe só fica com a força do começo"_t);
    app.run ("project.new");
}

} // namespace whynot::selftest
