// Autoteste de checar a mix (12/12; o painel Arquivo > Checar a mix):
// - project.checkMix dá o mesmo volume do checkLoudness e o mesmo mono do checkMono, com um render só, e o relatório em
//   texto com as duas partes;
// - mixReportText com um caso ruim (alto, pico, fase) mostra "alto" e "atenção"; sem som e alvo fora falham.

#include "SelfTestKit.h"
#include "../../commands/MixReport.h"

namespace whynot::selftest
{

void runCheckMixSelfTest (SelfTestContext& ctx)
{
    auto& rep = ctx.rep;
    auto& app = ctx.app;

    rep.section ("Checar a mix (12/12)"_t);
    app.run ("project.new");
    rep.check (! app.run ("project.checkMix").ok, "sem som, falha"_t);

    const auto ch = app.run ("channel.addSynth", args ({ { "name", "Pad" } })).value["channel"].toString();
    rep.check (ch.isNotEmpty(), "canal do WHYNOT Synth"_t);

    if (ch.isEmpty())
        return;

    app.run ("pianoroll.addNotes", args ({ { "channel", ch }, { "unit", "beats" },
                                           { "notes", juce::Array<juce::var> { noteVar (0, 4, 48, false), noteVar (0, 4, 60, false) } } }));

    const auto mix = app.run ("project.checkMix", args ({ { "song", false } }));
    const auto loud = app.run ("project.checkLoudness", args ({ { "song", false } }));
    const auto mono = app.run ("project.checkMono", args ({ { "song", false } }));
    rep.check (mix.ok && loud.ok && mono.ok
                   && mix.value["loudness"]["integrated"] == loud.value["integrated"]
                   && mix.value["loudness"]["verdict"] == loud.value["verdict"]
                   && mix.value["mono"]["correlation"] == mono.value["correlation"]
                   && mix.value["mono"]["ok"] == mono.value["ok"],
               "o mesmo volume e o mesmo mono das checagens separadas"_t);

    const auto report = mix.value["report"].toString();
    rep.check (report.contains ("Volume: ") && report.contains ("LUFS") && report.contains ("Mono: ")
                   && report.contains (loud.value["advice"].toString()) && report.contains (mono.value["advice"].toString()),
               "o relatório tem o volume, o mono e os dois conselhos"_t);

    auto bad = [] (std::initializer_list<std::pair<const char*, juce::var>> kv)
    {
        auto* o = new juce::DynamicObject();

        for (auto& [k, v] : kv)
            o->setProperty (k, v);

        return juce::var (o);
    };
    const auto text = mixReportText (bad ({ { "verdict", "alto" }, { "integrated", -7.2 }, { "target", -14.0 }, { "truePeak", 0.4 },
                                            { "advice", "baixe" } }),
                                     bad ({ { "ok", false }, { "correlation", -0.4 }, { "lowCorrelation", 0.3 }, { "monoLossDb", 6.5 },
                                            { "advice", "fase" } }));
    rep.check (text.contains ("Volume: alto (-7.2 LUFS; alvo -14 LUFS; pico 0.4 dBTP)") && text.contains ("Mono: atenção")
                   && text.contains ("cai 6.5 dB"),
               "o caso ruim aparece como alto e atenção"_t);

    rep.check (! app.run ("project.checkMix", args ({ { "target", -3.0 } })).ok, "alvo fora de -24 a -6 falha"_t);
    app.run ("project.new");
}

} // namespace whynot::selftest
