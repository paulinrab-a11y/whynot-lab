// Autoteste (29/12, leva 31): duplicar (Ctrl+B) um bloco de áudio com ganho, fades, tom, reverso e curva. A cópia ia
// pelo playlist.addItem, que não tinha esses campos: saía a 0 dB, sem fades nem curva, sem o tom e sem o reverso
// (e a de um bloco invertido, com o offset contado no arquivo invertido, tocava outro trecho do arquivo).

#include "SelfTestKit.h"
#include "../../ui/Playlist.h"
#include "../../ui/Theme.h"

namespace whynot::selftest
{

void runCopyClipSettingsSelfTest (SelfTestContext& ctx)
{
    auto& rep = ctx.rep;
    auto& app = ctx.app;
    auto& model = ctx.model;

    rep.section ("Cópia de um bloco de áudio leva tudo (29/12)"_t);

    // 2 s de seno
    const double rate = 48000.0;
    juce::AudioBuffer<float> sine (1, (int) (2.0 * rate));

    for (int i = 0; i < sine.getNumSamples(); ++i)
        sine.setSample (0, i, (float) (0.25 * std::sin (juce::MathConstants<double>::twoPi * 330.0 * i / rate)));

    const auto wav = ctx.work.getChildFile ("copia-bloco.wav");
    wav.deleteFile();

    if (std::unique_ptr<juce::OutputStream> stream (wav.createOutputStream().release()); stream != nullptr)
    {
        juce::WavAudioFormat format;

        if (auto w = format.createWriterFor (stream, juce::AudioFormatWriterOptions{}.withSampleRate (rate).withNumChannels (1).withBitsPerSample (24)))
            w->writeFromAudioSampleBuffer (sine, 0, sine.getNumSamples());
    }

    app.run ("project.new");
    app.run ("transport.setBpm", args ({ { "bpm", 120.0 } }));
    const auto id = app.run ("playlist.addItem", args ({ { "kind", "audio" }, { "path", wav.getFullPathName() }, { "track", 1 }, { "start", 0 } }))
                        .value["item"].toString();
    app.run ("audio.setProperties", args ({ { "item", id }, { "gainDb", -6.0 }, { "fadeIn", 0.3 }, { "fadeOut", 0.25 }, { "semitones", 3 } }));
    app.run ("audio.setGainCurve", args ({ { "item", id }, { "points", juce::Array<juce::var> { args ({ { "ms", 0 }, { "db", 0.0 } }),
                                                                                                 args ({ { "ms", 1000 }, { "db", -12.0 } }) } } }));
    const auto reversed = app.run ("audio.reverse", args ({ { "item", id } }));

    juce::String differs = "a cópia não apareceu";
    {
        theme::LookAndFeel laf;
        juce::Component host;
        host.setLookAndFeel (&laf);
        host.setBounds (0, 0, 1200, 600);
        PlaylistGrid grid (app);
        host.addAndMakeVisible (grid);
        grid.setBounds (host.getLocalBounds());
        grid.refresh (model.get());
        grid.selectAll();
        grid.runShortcut ("playlist.duplicate", {});   // Ctrl+B
        host.removeChildComponent (&grid);
        host.setLookAndFeel (nullptr);
    }

    const auto& items = model.get().playlistItems;
    const auto* original = model.get().findItem (id);

    for (auto& copy : items)
    {
        if (copy.id == id || original == nullptr)
            continue;

        differs.clear();
        auto check = [&differs] (bool same, const char* what) { if (! same) differs << what << " "; };
        check (copy.gainDb == original->gainDb, "ganho");
        check (copy.fadeIn == original->fadeIn && copy.fadeOut == original->fadeOut, "fades");
        check (copy.pitch == original->pitch, "tom");
        check (copy.reversed == original->reversed, "reverso");
        check (copy.offsetSeconds == original->offsetSeconds, "offset");
        check (copy.gainCurve == original->gainCurve, "curva");
    }

    rep.check (reversed.ok && items.size() == 2 && original != nullptr && original->reversed && differs.isEmpty(),
               "Ctrl+B num bloco de áudio invertido, com ganho, fades, tom e curva: a cópia sai igual"_t
                   + (differs.isEmpty() ? juce::String() : " (diferem: " + differs.trim() + ")"));

    app.run ("project.new");
}

} // namespace whynot::selftest
