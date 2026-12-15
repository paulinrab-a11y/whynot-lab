// Autoteste do controlador de fórmula (20/12; docs/fl-x-whynot-2026-12.md, seção 3, Formula Controller):
// - a conta: precedência, potência à direita, funções, variáveis, divisão por zero vira 0, e os erros com a posição;
// - mixer.setFormula aceita a conta certa, recusa a errada e recusa num efeito que não é o controlador; Ctrl+Z volta;
// - mixer.linkController aceita o controlador de fórmula; no .wnl a fórmula vai no efeito (toJson == toJsonReference) e
//   volta igual; num efeito de outro tipo ela some no normalise;
// - no render: ruído constante, "floor(t/8)" ligado ao corte de um passa-baixas: escuro nos 8 primeiros tempos, claro
//   depois.

#include "SelfTestKit.h"
#include "../../dsp/Color.h"
#include "../../model/WnlFormat.h"

namespace whynot::selftest
{

void runFormulaControllerSelfTest (SelfTestContext& ctx)
{
    auto& rep = ctx.rep;
    auto& app = ctx.app;
    auto& model = ctx.model;
    namespace fm = dsp::formula;
    rep.section ("Controlador de fórmula: uma conta move qualquer parâmetro (20/12)"_t);

    // a conta
    {
        auto value = [] (const char* text, double t, float a = 0.0f, float b = 0.0f)
        {
            fm::Program p;
            fm::Vars v;
            v.t = t;
            v.a = a;
            v.b = b;
            return fm::compile (text, p).empty() ? fm::eval (p, v) : -1.0f;
        };
        auto error = [] (const std::string& text) { fm::Program p; return fm::compile (text, p); };
        auto near = [] (float x, float y) { return std::abs (x - y) < 0.001f; };

        const bool math = near (value ("0.5 + 0.5*sin(2*pi*t)", 0.0), 0.5f) && near (value ("0.5 + 0.5*sin(2*pi*t)", 0.25), 1.0f)
                          && near (value ("frac(t)", 2.25), 0.25f) && near (value ("min(a, b)", 0, 0.3f, 0.7f), 0.3f)
                          && near (value ("2^3^2/1000", 0), 0.512f) && near (value ("1 - 2*0.25", 0), 0.5f)
                          && near (value ("-(0.5) + 1", 0), 0.5f) && value ("1/0", 0) == 0.0f && value ("5", 0) == 1.0f
                          && value ("floor(t/8)", 7.9) == 0.0f && value ("floor(t/8)", 8.0) == 1.0f;
        const auto e1 = error ("sin t"), e2 = error ("(1+2"), e3 = error ("x + 1"), e4 = error ("1 2"), e5 = error (std::string (201, '1'));
        rep.check (math && ! e1.empty() && ! e2.empty() && e3.find ("Nome desconhecido") == 0 && e4.find ("posição 3") != std::string::npos
                       && ! e5.empty(),
                   "a conta: precedência, 2^3^2 = 512, funções e variáveis certas, 1/0 vira 0, e os erros dizem onde ("_t
                       + juce::String::fromUTF8 (e4.c_str()) + ")");
    }

    // pelo app
    app.run ("project.new");
    app.run ("transport.setBpm", args ({ { "bpm", 140.0 } }));
    app.run ("transport.setSongMode", args ({ { "on", true } }));
    const double songEnd = 4.0 * ticksToSeconds (ticksPerBar4, 140.0);   // 16 tempos, 6,86 s
    const double half = songEnd / 2.0;
    const auto noiseFile = ctx.work.getChildFile ("formula-ruido.wav");
    {
        juce::AudioBuffer<float> b (1, (int) (7.0 * 48000.0));
        juce::Random random (13);

        for (int i = 0; i < b.getNumSamples(); ++i)
            b.setSample (0, i, (random.nextFloat() - 0.5f) * 0.5f);

        noiseFile.deleteFile();
        std::unique_ptr<juce::OutputStream> stream (noiseFile.createOutputStream().release());
        juce::WavAudioFormat wav;

        if (auto w = wav.createWriterFor (stream, juce::AudioFormatWriterOptions {}.withSampleRate (48000.0).withNumChannels (1).withBitsPerSample (24)))
            w->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
    }

    const auto added = app.run ("playlist.addItem", args ({ { "path", noiseFile.getFullPathName() }, { "track", 1 }, { "start", 0 },
                                                            { "length", 4 }, { "unit", "bars" } }));
    const auto* ch = model.get().findChannel (added.value["ref"].toString());
    const auto mx = ch != nullptr ? ch->output : juce::String();
    const auto formula = app.run ("mixer.addInsert", args ({ { "track", mx }, { "type", "formula" } })).value["insert"].toString();
    const auto filter = app.run ("mixer.addInsert", args ({ { "track", mx }, { "type", "filter" } })).value["insert"].toString();
    auto setFormula = [&] (const juce::String& insert, const char* text)
    {
        return app.run ("mixer.setFormula", args ({ { "track", mx }, { "insert", insert }, { "formula", text } }));
    };
    auto stored = [&] (const Project& p)
    {
        const auto* m = p.findMixer (mx);
        const auto* ins = m != nullptr ? m->findInsert (formula) : nullptr;
        return ins != nullptr ? ins->formula : juce::String ("?");
    };

    const auto bad = setFormula (formula, "sin(t");
    const auto notFormula = setFormula (filter, "t");
    const auto first = setFormula (formula, "frac(t)");
    const auto good = setFormula (formula, "floor(t/8)");
    app.run ("edit.undo");
    const auto undone = stored (model.get());
    app.run ("edit.redo");
    const auto linked = app.run ("mixer.linkController", args ({ { "track", mx }, { "controller", formula }, { "insert", filter },
                                                                 { "param", "cutoff" }, { "min", 200 }, { "max", 8000 } }));
    rep.check (! bad.ok && bad.error.contains ("posi") && ! notFormula.ok && first.ok && good.ok && undone == "frac(t)"
                   && stored (model.get()) == "floor(t/8)" && linked.ok,
               "mixer.setFormula recusa a conta errada ("_t + bad.error + ") e o efeito que não é o controlador; aceita a certa; "
                   "Ctrl+Z volta; mixer.linkController liga ao controlador de fórmula");

    // .wnl
    {
        const auto json = wnl::toJson (model.get());
        Project back;
        const bool read = wnl::fromJson (json, back).wasOk();
        Project stray;
        const auto onFilter = json.replace ("\"type\": \"filter\"", "\"type\": \"filter\", \"formula\": \"t\"");
        const bool strayRead = wnl::fromJson (onFilter, stray).wasOk();
        const auto* sm = stray.findMixer (mx);
        const auto* sf = sm != nullptr ? sm->findInsert (filter) : nullptr;
        rep.check (json.contains ("\"formula\": \"floor(t/8)\"") && json == wnl::toJsonReference (model.get()) && read
                       && stored (back) == "floor(t/8)" && onFilter != json && strayRead && sf != nullptr && sf->formula.isEmpty(),
                   "no .wnl: a fórmula vai no controlador, toJson e toJsonReference iguais, volta igual, e num filtro ela some"_t);
    }

    // o render
    const auto file = ctx.work.getChildFile ("formula.wav");
    app.run ("project.exportWav", args ({ { "path", file.getFullPathName() }, { "what", "song" } }));
    const auto audio = readWav (file);
    auto meanHz = [&] (double from, double to)
    {
        double sum = 0.0;
        int n = 0;

        for (double t = from; t + 0.5 <= to; t += 0.5, ++n)
            sum += measureHz (audio, t, t + 0.5);

        return n > 0 ? sum / n : 0.0;
    };
    const double dark = meanHz (0.3, half - 0.2), bright = meanHz (half + 0.3, songEnd - 0.2);
    rep.check (audio.valid && bright > 3.0 * dark,
               "no render, floor(t/8) no corte: "_t + juce::String (dark, 0) + " cruzamentos/s nos 8 primeiros tempos e "
                   + juce::String (bright, 0) + " depois (" + juce::String (bright / juce::jmax (1.0, dark), 1) + " vezes)");
}

} // namespace whynot::selftest
