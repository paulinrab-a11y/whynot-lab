// (25/12) Medida, sem meta: soltar um som no rack (channel.addSampler) custava 53,9 ms no CI com o Ctrl+Z junto.
// Separa por etapa onde vai o tempo: a análise do som (nota e papel), o comando sem análise, o motor e o desfazer.

#include "SelfTestKit.h"
#include "../../engine/Projector.h"
#include "../../engine/SampleAnalysis.h"
#include "../../model/WnlFormat.h"

#include <algorithm>
#include <vector>

namespace whynot::selftest
{
namespace
{
    double nowMs() { return juce::Time::getMillisecondCounterHiRes(); }

    template <typename F>
    double timed (F&& f) { const double t0 = nowMs(); f(); return nowMs() - t0; }

    double median (std::vector<double> v) { std::sort (v.begin(), v.end()); return v.empty() ? 0.0 : v[v.size() / 2]; }

    juce::String ms (double v) { return juce::String (v, 2) + " ms"; }

    juce::String syncParts (AppController& app)
    {
        juce::String s;
        for (const auto& [name, t] : app.getProjector().lastSyncTimes)
            s << juce::String::fromUTF8 (name) << " " << juce::String (t, 2) << ", ";
        return s.dropLastCharacters (2);
    }
}

void runRackDropSelfTest (SelfTestContext& ctx)
{
    auto& rep = ctx.rep;
    auto& app = ctx.app;
    rep.section ("Medida: soltar um som no rack, por etapa"_t);

    // um 808 de 2 s (seno de 55 Hz caindo), como o do kit
    const auto file = ctx.work.getChildFile ("soltar-rack").getChildFile ("808 medida.wav");
    file.getParentDirectory().createDirectory();
    {
        juce::WavAudioFormat wav;
        std::unique_ptr<juce::OutputStream> stream (file.createOutputStream().release());
        auto w = stream != nullptr ? wav.createWriterFor (stream, juce::AudioFormatWriterOptions {}.withSampleRate (44100.0).withNumChannels (1).withBitsPerSample (24))
                                   : nullptr;

        if (w != nullptr)
        {
            juce::AudioBuffer<float> b (1, 44100 * 2);
            for (int i = 0; i < b.getNumSamples(); ++i)
                b.setSample (0, i, 0.8f * std::exp (-(float) i / 30000.0f) * std::sin (juce::MathConstants<float>::twoPi * 55.0f * (float) i / 44100.0f));
            w->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
        }
    }

    const auto path = file.getFullPathName();
    std::vector<double> analysis, bare, bareUndo, full, fullUndo, notifyAll, json;
    juce::String syncAdd, syncUndo;

    for (int i = 0; i < 7; ++i)
    {
        analysis.push_back (timed ([&] { (void) analyseSample (file); }));
        bare.push_back (timed ([&] { app.run ("channel.addSampler", args ({ { "path", path }, { "detectRoot", false }, { "detectRole", false } })); }));
        syncAdd = syncParts (app);
        bareUndo.push_back (timed ([&] { app.run ("edit.undo"); }));
        syncUndo = syncParts (app);
        full.push_back (timed ([&] { app.run ("channel.addSampler", args ({ { "path", path } })); }));
        fullUndo.push_back (timed ([&] { app.run ("edit.undo"); }));
        notifyAll.push_back (timed ([&] { ctx.model.changed(); }));
        json.push_back (timed ([&] { (void) wnl::toJson (ctx.model.get()); }));
    }

    rep.check (true, "medida (mediana de 7, "_t + juce::String ((int) ctx.model.get().channels.size()) + " canais): análise do som "
                         + ms (median (analysis)) + "; soltar sem análise " + ms (median (bare)) + ", desfazer " + ms (median (bareUndo))
                         + "; soltar completo " + ms (median (full)) + ", desfazer " + ms (median (fullUndo))
                         + "; avisar todos " + ms (median (notifyAll)) + "; toJson sem cache " + ms (median (json)));
    rep.check (true, "motor ao soltar: "_t + syncAdd + "; ao desfazer: " + syncUndo);
}

} // namespace whynot::selftest
