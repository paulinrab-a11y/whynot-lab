// Autoteste do ajuste fino do tom por passo (11/12; docs/fl-x-whynot-2026-12.md 2.1, "fine pitch por passo" do graph editor):
// - steps.set fine: o passo toca alguns cents acima ou abaixo (medido na frequência do WAV exportado);
// - sem ajuste o som é o de antes, amostra por amostra; os limites (-100 a 100 cents) e o desfazer;
// - o .wnl grava "fine" só nos passos ajustados e reabre igual.

#include "SelfTestKit.h"
#include "../../model/WnlFormat.h"

namespace whynot::selftest
{

namespace
{
    // a frequência média entre t0 e t1: do primeiro ao último cruzamento para cima (interpolados)
    double meanFreq (const Audio& a, double t0, double t1)
    {
        const auto* x = a.buffer.getReadPointer (0);
        const int from = (int) (t0 * a.sampleRate), to = juce::jmin (a.buffer.getNumSamples() - 1, (int) (t1 * a.sampleRate));
        double first = -1.0, last = -1.0;
        int cycles = -1;

        for (int i = from; i < to; ++i)
            if (x[i] <= 0.0f && x[i + 1] > 0.0f)
            {
                last = i + x[i] / (double) (x[i] - x[i + 1]);

                if (first < 0.0)
                    first = last;

                ++cycles;
            }

        return cycles > 0 ? cycles * a.sampleRate / (last - first) : 0.0;
    }
}

void runStepFineSelfTest (SelfTestContext& ctx)
{
    auto& rep = ctx.rep;
    auto& app = ctx.app;
    auto& model = ctx.model;
    const auto& work = ctx.work;

    rep.section ("Ajuste fino do tom por passo no channel rack (pesquisa FL x WHYNOT, 11/12)"_t);
    app.run ("project.new");

    const auto tone = work.getChildFile ("fino_220.wav");
    {
        constexpr double rate = 48000.0;
        juce::AudioBuffer<float> buf (1, (int) (1.0 * rate));

        for (int i = 0; i < buf.getNumSamples(); ++i)
            buf.setSample (0, i, (float) (0.5 * std::sin (juce::MathConstants<double>::twoPi * 220.0 * i / rate)));

        tone.deleteFile();
        std::unique_ptr<juce::OutputStream> stream (tone.createOutputStream().release());
        juce::WavAudioFormat wav;
        auto writer = wav.createWriterFor (stream, juce::AudioFormatWriterOptions{}.withSampleRate (rate).withNumChannels (1).withBitsPerSample (24));
        rep.check (writer != nullptr && writer->writeFromAudioSampleBuffer (buf, 0, buf.getNumSamples()), "WAV de teste (seno de 220 Hz)"_t);
    }

    const auto added = app.run ("channel.addSampler", args ({ { "path", tone.getFullPathName() }, { "name", "Fino" }, { "rootKey", 57 }, { "detectRoot", false } }));
    const auto ch = added.value["channel"].toString();
    app.run ("steps.set", args ({ { "channel", ch }, { "index", 0 }, { "on", true } }));

    int renders = 0;
    const auto render = [&]
    {
        const auto f = work.getChildFile ("fino_" + juce::String (++renders) + ".wav");
        app.run ("project.exportWav", args ({ { "path", f.getFullPathName() }, { "loops", 1 }, { "what", "pattern" } }));
        return readWav (f);
    };
    const auto stepAt = [&] (int index) -> const Step& { return model.get().currentPatternPtr()->steps.at (ch)[(size_t) index]; };
    const auto cents = [] (double hz) { return 1200.0 * std::log2 (hz / 220.0); };

    const auto plain = render();
    const double plainHz = meanFreq (plain, 0.02, 0.09);
    rep.check (plain.valid && std::abs (cents (plainHz)) < 2.0, "sem ajuste: o passo toca em 220 Hz ("_t + juce::String (plainHz, 2) + " Hz)");

    app.run ("steps.set", args ({ { "channel", ch }, { "index", 0 }, { "fine", 0 } }));
    rep.check (maxDiff (plain, render()) == 0.0f, "ajuste 0: o som é o de antes, amostra por amostra"_t);

    const auto up = app.run ("steps.set", args ({ { "channel", ch }, { "index", 0 }, { "fine", 50 } }));
    const double upHz = meanFreq (render(), 0.02, 0.09);
    rep.check (up.ok && stepAt (0).fine == 50 && std::abs (cents (upHz) - 50.0) < 3.0,
               "+50 cents: "_t + juce::String (upHz, 2) + " Hz (" + juce::String (cents (upHz), 1) + " cents)");

    app.run ("steps.set", args ({ { "channel", ch }, { "index", 0 }, { "fine", -25 } }));
    const double downHz = meanFreq (render(), 0.02, 0.09);
    rep.check (std::abs (cents (downHz) + 25.0) < 3.0, "-25 cents: "_t + juce::String (downHz, 2) + " Hz (" + juce::String (cents (downHz), 1) + " cents)");

    app.run ("steps.set", args ({ { "channel", ch }, { "index", 0 }, { "fine", 300 } }));
    rep.check (stepAt (0).fine == 100, "fora da faixa: 300 vira 100 cents"_t);
    app.run ("edit.undo");
    rep.check (stepAt (0).fine == -25, "desfazer volta o ajuste de antes"_t);

    app.run ("steps.set", args ({ { "channel", ch }, { "index", 0 }, { "fine", 0 } }));
    rep.check (! wnl::toJson (model.get()).contains ("\"fine\""), "sem ajuste: o .wnl não ganha campo novo"_t);
    app.run ("steps.set", args ({ { "channel", ch }, { "index", 0 }, { "fine", 35 } }));
    {
        const auto wnl = work.getChildFile ("Fino Teste").getChildFile ("Fino Teste.wnl");
        const auto heard = render();
        rep.check (wnl::toJson (model.get()).contains ("\"fine\"") && app.run ("project.save", args ({ { "path", wnl.getFullPathName() } })).ok,
                   "o .wnl grava o ajuste fino do passo"_t);
        app.run ("project.new");
        rep.check (app.run ("project.open", args ({ { "path", wnl.getFullPathName() } })).ok && stepAt (0).fine == 35, "reabre com +35 cents"_t);
        rep.check (maxDiff (heard, render()) < 1.0e-4f, "e soa igual depois de reabrir"_t);
    }

    app.run ("project.new");
}

} // namespace whynot::selftest
