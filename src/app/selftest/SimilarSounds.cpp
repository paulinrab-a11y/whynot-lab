// Autoteste dos sons parecidos (08/12; docs/fl-x-whynot-2026-12.md item 10), com 4 sons feitos aqui:
// - a impressão (envelope, bandas, brilho) põe os dois "booms" graves mais perto entre si que do hat e do pad;
// - browser.find similarTo: o mais parecido primeiro, com a distance, sem o próprio som de referência;
// - o cache grava e lê a impressão; uma entrada antiga (sem impressão) é lida de novo;
// - o navegador: "Sons parecidos com este" ordena a lista, e tirar o filtro volta ao normal (parecidos-navegador.png).

#include "SelfTestKit.h"
#include "../../engine/SoundInfo.h"
#include "../../ui/SampleBrowser.h"
#include "../../ui/Theme.h"

namespace whynot::selftest
{

namespace
{
    /** Um som de 1 canal a 44,1 kHz: cada amostra sai da função (i, segundos). */
    bool writeSound (const juce::File& f, double seconds, const std::function<float (int, double)>& sample)
    {
        constexpr double rate = 44100.0;
        juce::AudioBuffer<float> b (1, (int) (seconds * rate));

        for (int i = 0; i < b.getNumSamples(); ++i)
            b.setSample (0, i, sample (i, i / rate));

        f.getParentDirectory().createDirectory();
        f.deleteFile();
        std::unique_ptr<juce::OutputStream> stream (f.createOutputStream().release());

        if (stream == nullptr)
            return false;

        juce::WavAudioFormat wav;
        auto w = wav.createWriterFor (stream, juce::AudioFormatWriterOptions{}.withSampleRate (rate).withNumChannels (1).withBitsPerSample (24));
        return w != nullptr && w->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
    }

    float boom (double hz, double decay, double t)
    {
        return (float) (0.8 * std::exp (-t / decay) * std::sin (juce::MathConstants<double>::twoPi * hz * t));
    }
}

void runSimilarSoundsSelfTest (SelfTestContext& ctx)
{
    auto& rep = ctx.rep;
    auto& app = ctx.app;

    rep.section ("Sons parecidos no navegador (pesquisa FL x WHYNOT, 08/12)"_t);

    auto* cache = app.soundInfo();
    rep.check (cache != nullptr, "o app tem o cache da leitura dos sons"_t);

    if (cache == nullptr)
        return;

    const auto dir = ctx.work.getChildFile ("parecidos");
    dir.deleteRecursively();
    const auto boomA = dir.getChildFile ("Boom A.wav"), boomB = dir.getChildFile ("Boom B.wav"),
               tss = dir.getChildFile ("Tss.wav"), pad = dir.getChildFile ("Pad.wav");
    juce::Random noise (7);
    float last = 0.0f;

    const bool written = writeSound (boomA, 1.0, [] (int, double t) { return boom (55.0, 0.30, t); })
                      && writeSound (boomB, 1.0, [] (int, double t) { return boom (62.0, 0.25, t); })
                      && writeSound (tss, 0.3, [&] (int, double t)
                         {
                             const float n = noise.nextFloat() * 2.0f - 1.0f, hp = n - last;   // ruído sem os graves
                             last = n;
                             return (float) (0.5 * std::exp (-t / 0.04)) * hp;
                         })
                      && writeSound (pad, 2.0, [] (int, double t)
                         {
                             const double env = juce::jmin (1.0, t / 0.8);
                             return (float) (0.3 * env * (std::sin (juce::MathConstants<double>::twoPi * 440.0 * t)
                                                          + std::sin (juce::MathConstants<double>::twoPi * 660.0 * t)));
                         });
    rep.check (written, "4 sons de teste gravados (dois booms graves, um hat e um pad)"_t);

    std::map<juce::String, std::vector<float>> prints;

    for (auto& f : { boomA, boomB, tss, pad })
        prints[f.getFileName()] = cache->waitFor (f, 15000).print;

    const auto& a = prints["Boom A.wav"];
    const float ab = soundinfo::distance (a, prints["Boom B.wav"]), at = soundinfo::distance (a, prints["Tss.wav"]),
                ap = soundinfo::distance (a, prints["Pad.wav"]);
    rep.check (a.size() == 16 && soundinfo::distance (a, a) == 0.0f && std::isinf (soundinfo::distance (a, {})),
               "a impressão tem 16 números; igual a si mesma dá 0, sem impressão dá infinito"_t);
    rep.check (ab < at && ab < ap,
               "o Boom A fica mais perto do Boom B ("_t + juce::String (ab, 3) + ") que do hat (" + juce::String (at, 3)
                   + ") e do pad (" + juce::String (ap, 3) + ")");

    // o comando da IA
    const auto found = app.run ("browser.find", args ({ { "similarTo", boomA.getFullPathName() }, { "folder", dir.getFullPathName() } }));
    const auto* sounds = found.value["sounds"].getArray();
    juce::StringArray order;

    if (sounds != nullptr)
        for (auto& s : *sounds)
            order.add (juce::File (s["path"].toString()).getFileNameWithoutExtension());

    rep.check (found.ok && sounds != nullptr && order.size() == 3 && order[0] == "Boom B" && ! order.contains ("Boom A")
                   && sounds->getReference (0).hasProperty ("distance"),
               "browser.find similarTo: o mais parecido primeiro, com a distância, sem a referência ("_t + order.joinIntoString (", ") + ")");
    rep.check (! app.run ("browser.find", args ({ { "similarTo", dir.getChildFile ("nao-existe.wav").getFullPathName() } })).ok,
               "browser.find similarTo com um som que não existe é recusado"_t);

    // o cache em disco: grava a impressão; uma entrada de antes da impressão não vale (o som é lido de novo)
    {
        const auto cacheFile = dir.getChildFile ("sons-analise.json");
        {
            SoundInfoCache first (cacheFile);
            first.waitFor (boomA, 15000);
            first.save();
        }
        bool kept = false;
        {
            SoundInfoCache second (cacheFile);
            const auto back = second.find (boomA);
            kept = back.has_value() && back->print.size() == 16 && soundinfo::distance (back->print, a) < 0.01f;
        }

        auto json = juce::JSON::parse (cacheFile);
        if (auto* list = json["sounds"].getArray())
            for (auto& s : *list)
                if (auto* o = s.getDynamicObject())
                    o->removeProperty ("print");

        cacheFile.replaceWithText (juce::JSON::toString (json));
        SoundInfoCache old (cacheFile);
        rep.check (kept && ! old.find (boomA).has_value(),
                   "o cache guarda a impressão; uma entrada de antes dela é lida de novo"_t);
    }

    // o navegador: "Sons parecidos com este"
    {
        theme::LookAndFeel laf;
        juce::Component host;   // fora da área de trabalho: não rouba o foco de ninguém
        host.setLookAndFeel (&laf);
        host.setSize (300, 360);
        SampleBrowser browser (app);
        host.addAndMakeVisible (browser);
        browser.setBounds (host.getLocalBounds());
        browser.setIndexForTest ({ boomA, boomB, tss, pad });

        browser.showSimilarTo (boomA);
        const int b = browser.rowOf (boomB), t = browser.rowOf (tss), p = browser.rowOf (pad);
        rep.check (browser.isFiltering() && browser.rowOf (boomA) < 0 && b > 0 && b < t && b < p,
                   "no navegador, o Boom B vem antes do hat e do pad, e a referência sai da lista"_t);

        const auto png = ctx.work.getChildFile ("parecidos-navegador.png");
        const auto image = juce::SoftwareImageType().convert (host.createComponentSnapshot (host.getLocalBounds(), true, 1.0f));
        png.deleteFile();
        bool saved = false;

        if (juce::FileOutputStream out (png); out.openedOk())
            saved = juce::PNGImageFormat().writeImageToStream (image, out);

        browser.showSimilarTo ({});
        rep.check (saved && ! browser.isFiltering(), "tirar o filtro volta a lista normal; captura em parecidos-navegador.png"_t);
        host.removeChildComponent (&browser);
        host.setLookAndFeel (nullptr);
    }
}

} // namespace whynot::selftest
