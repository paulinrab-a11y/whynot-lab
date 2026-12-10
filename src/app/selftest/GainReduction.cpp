// Autoteste do medidor de redução de ganho na trilha do mixer (07/12; docs/fl-x-whynot-2026-12.md):
// - MixerStrip::reductionOf com áudio de verdade passando pelos efeitos: compressor e limitador marcam redução
//   com o sinal forte e voltam a 0 no silêncio; EQ e gate (fechado no silêncio) não marcam nada;
// - a trilha lê os inserts dela (parada, 0; em bypass fica de fora), a barra sobe na hora e desce aos poucos;
// - a dica da trilha explica a barra; captura de três trilhas com 9, 6 e 15 dB.

#include "SelfTestKit.h"
#include "../../dsp/FxCatalog.h"
#include "../../dsp/FxHost.h"
#include "../../engine/Projector.h"
#include "../../engine/WhynotFx.h"
#include "../../ui/MixerView.h"
#include "../../ui/Theme.h"

namespace whynot::selftest
{

namespace
{
    // `seconds` de seno de 100 Hz com o pico `peak` (0 = silêncio), em blocos de 512, pelo efeito
    void feed (dsp::FxHost& host, float peak, double seconds)
    {
        constexpr double rate = 48000.0;
        std::vector<float> l (512), r (512);
        double phase = 0.0;

        for (int done = 0; done < (int) (seconds * rate); done += 512)
        {
            for (size_t i = 0; i < l.size(); ++i, phase += 100.0 / rate)
                l[i] = r[i] = peak * (float) std::sin (juce::MathConstants<double>::twoPi * phase);

            host.process (l.data(), r.data(), 512);
        }
    }

    std::unique_ptr<dsp::FxHost> hostFor (const char* type, std::initializer_list<std::pair<const char*, float>> params)
    {
        auto host = std::make_unique<dsp::FxHost> (dsp::createProcessor (type));

        for (auto& [id, v] : params)
            host->setParam (host->info().indexOf (id), v);

        host->prepare (48000.0, 512);
        return host;
    }

    bool savePng (juce::Component& c, const juce::File& file)
    {
        juce::Image image (juce::Image::ARGB, juce::jmax (1, c.getWidth()), juce::jmax (1, c.getHeight()), true);
        {
            juce::Graphics g (image);
            g.fillAll (theme::colour::panel);
            g.drawImageAt (c.createComponentSnapshot (c.getLocalBounds(), true, 1.0f), 0, 0);
        }
        file.deleteFile();

        if (juce::FileOutputStream out (file); out.openedOk())
        {
            juce::PNGImageFormat png;
            return png.writeImageToStream (image, out) && image.getWidth() > 0;
        }

        return false;
    }
}

void runGainReductionSelfTest (SelfTestContext& ctx)
{
    auto& rep = ctx.rep;
    auto& app = ctx.app;
    auto& model = ctx.model;

    rep.section ("Medidor de redução de ganho no mixer (pesquisa FL x WHYNOT, 07/12)"_t);

    // áudio passando: compressor com limiar -30 dB e 8:1 num seno a -1 dBFS
    {
        auto comp = hostFor ("comp", { { "threshold", -30.0f }, { "ratio", 8.0f } });
        feed (*comp, 0.9f, 0.5);
        const float loud = MixerStrip::reductionOf ("comp", comp->processor());
        feed (*comp, 0.0f, 1.5);
        const float quiet = MixerStrip::reductionOf ("comp", comp->processor());
        rep.check (loud > 15.0f && loud < 40.0f && quiet < 0.5f,
                   "compressor: "_t + juce::String (loud, 1) + " dB com o seno forte, " + juce::String (quiet, 1) + " dB no silêncio");

        auto limiter = hostFor ("limiter", { { "gain", 12.0f } });
        feed (*limiter, 0.9f, 0.5);
        const float limited = MixerStrip::reductionOf ("limiter", limiter->processor());
        rep.check (limited > 6.0f, "limitador com +12 dB de ganho: "_t + juce::String (limited, 1) + " dB de redução");

        auto eq = hostFor ("eq", {});
        auto gate = hostFor ("gate", {});
        feed (*eq, 0.9f, 0.2);
        feed (*gate, 0.0f, 0.5);
        rep.check (MixerStrip::reductionOf ("eq", eq->processor()) == 0.0f && MixerStrip::reductionOf ("gate", gate->processor()) == 0.0f,
                   "EQ e gate fechado no silêncio não marcam redução"_t);
    }

    // a trilha: lê os compressores dela no projeto
    app.run ("project.new");
    const auto mx = app.run ("channel.addSynth", args ({ { "name", "Voz" } })).value["mixerTrack"].toString();
    const auto ins = app.run ("mixer.addInsert", args ({ { "track", mx }, { "type", "comp" } })).value["insert"].toString();
    app.run ("mixer.addInsert", args ({ { "track", mx }, { "type", "eq" } }));
    const auto* track = model.get().findMixer (mx);
    rep.check (track != nullptr && ins.isNotEmpty() && track->inserts.size() == 2, "trilha com compressor e EQ"_t);

    if (track == nullptr)
        return;

    theme::LookAndFeel laf;
    juce::Component parent;   // fora da área de trabalho: não rouba o foco de ninguém
    parent.setLookAndFeel (&laf);
    parent.setSize (3 * 96, 520);
    {
        juce::OwnedArray<MixerStrip> strips;

        for (int i = 0; i < 3; ++i)
        {
            auto* s = strips.add (new MixerStrip (app, mx));
            parent.addAndMakeVisible (s);
            s->setBounds (i * 96, 0, 96, 520);
            s->update (model.get(), *model.get().findMixer (mx));
        }

        auto& strip = *strips[0];
        strip.tick();
        rep.check (strip.getReductionDb() == 0.0f && strip.getTooltip().contains ("barra laranja"),
                   "parada: a trilha mostra 0 dB, e a dica explica a barra laranja"_t);

        strip.showReduction (9.0f);
        const float held = strip.getReductionDb();
        strip.showReduction (0.0f);
        rep.check (held == 9.0f && strip.getReductionDb() > 5.0f && strip.getReductionDb() <= 9.0f,
                   "a barra sobe na hora (9 dB) e desce aos poucos ("_t + juce::String (strip.getReductionDb(), 1) + " dB logo depois)");

        strip.showReduction (9.0f);
        app.run ("mixer.setInsertBypass", args ({ { "track", mx }, { "insert", ins }, { "on", true } }));
        auto* fx = app.getProjector().fxFor (mx, ins);
        rep.check (fx != nullptr && fx->getHost().isBypassed(), "compressor em bypass no efeito vivo (fica fora da soma)"_t);

        strips[1]->showReduction (6.0f);
        strips[2]->showReduction (15.0f);
        rep.check (savePng (parent, ctx.work.getChildFile ("reducao-mixer.png")), "captura de três trilhas com 9, 6 e 15 dB (reducao-mixer.png)"_t);

        for (auto* s : strips)
            parent.removeChildComponent (s);
    }
    parent.setLookAndFeel (nullptr);
    app.run ("project.new");
}

} // namespace whynot::selftest
