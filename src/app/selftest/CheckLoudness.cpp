// Autoteste de checar o volume (12/12; o alvo de -14 LUFS do streaming para o iniciante):
// - project.checkLoudness: o integrado é o mesmo do renderLoudness (o do Comparar), o pico real não fica abaixo do pico
//   das amostras, diffDb = alvo - integrado, e o veredito e o conselho batem com a distância;
// - subir o master 6 dB sobe o integrado uns 6 dB; o alvo escolhido muda o diff; sem som e alvo fora de -24 a -6 falham.

#include "SelfTestKit.h"

namespace whynot::selftest
{

void runCheckLoudnessSelfTest (SelfTestContext& ctx)
{
    auto& rep = ctx.rep;
    auto& app = ctx.app;
    auto& model = ctx.model;

    rep.section ("Checar o volume da música (12/12)"_t);
    app.run ("project.new");
    rep.check (! app.run ("project.checkLoudness").ok, "sem som, falha"_t);

    const auto ch = app.run ("channel.addSynth", args ({ { "name", "Pad" } })).value["channel"].toString();
    rep.check (ch.isNotEmpty(), "canal do WHYNOT Synth"_t);

    if (ch.isEmpty())
        return;

    app.run ("pianoroll.addNotes", args ({ { "channel", ch }, { "unit", "beats" },
                                           { "notes", juce::Array<juce::var> { noteVar (0, 4, 48, false), noteVar (0, 4, 55, false),
                                                                               noteVar (0, 4, 60, false) } } }));

    const auto res = app.run ("project.checkLoudness", args ({ { "song", false } }));
    const double integrated = res.value["integrated"], truePeak = res.value["truePeak"], diff = res.value["diffDb"];
    const float reference = app.renderLoudness (model.get(), false, false, 0.0f);
    rep.check (res.ok && std::abs (integrated - reference) < 0.15,
               "o integrado é o mesmo do Comparar ("_t + juce::String (integrated, 1) + " e " + juce::String (reference, 1) + " LUFS)");
    rep.check (std::abs (diff - (-14.0 - integrated)) < 0.15 && (double) res.value["target"] == -14.0, "diffDb = -14 - integrado"_t);

    const auto verdict = res.value["verdict"].toString();
    const auto expected = std::abs (diff) <= 1.0 ? "no alvo" : diff > 0 ? "baixo" : "alto";
    rep.check (verdict == expected && res.value["advice"].toString().isNotEmpty(),
               "o veredito bate com a distância ("_t + verdict + ", " + juce::String (diff, 1) + " dB)");
    rep.check (truePeak > -60.0 && (bool) res.value["peakHigh"] == (truePeak > -1.0), "pico real medido e o aviso de pico bate"_t);

    // o master 6 dB acima: o integrado sobe uns 6 dB (o fader do master entra no render)
    app.run ("mixer.setVolume", args ({ { "track", masterTrackId }, { "db", 6.0 } }));
    const auto louder = app.run ("project.checkLoudness", args ({ { "song", false } }));
    const double rise = (double) louder.value["integrated"] - integrated;
    rep.check (louder.ok && rise > 5.0 && rise < 7.0, "o master 6 dB acima sobe o integrado "_t + juce::String (rise, 1) + " dB");
    app.run ("edit.undo");

    const auto other = app.run ("project.checkLoudness", args ({ { "song", false }, { "target", -9.0 } }));
    rep.check (other.ok && std::abs ((double) other.value["diffDb"] - (-9.0 - integrated)) < 0.15, "o alvo escolhido muda a distância"_t);
    rep.check (! app.run ("project.checkLoudness", args ({ { "target", -30.0 } })).ok
                   && ! app.run ("project.checkLoudness", args ({ { "target", 0.0 } })).ok,
               "alvo fora de -24 a -6 falha"_t);
    app.run ("project.new");
}

} // namespace whynot::selftest
