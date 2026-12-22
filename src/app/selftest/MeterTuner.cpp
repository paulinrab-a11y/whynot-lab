// Autoteste do afinador do Medidor (22/12, pesquisa FL/Ableton item 5: o detector existia, faltava a tela):
// - pelas derivações do Medidor, como a janela lê: o Mi grave do baixo, o Lá da guitarra e a voz saem na nota e nos
//   cents certos, a 48 e a 96 kHz;
// - silêncio e ruído não inventam nota (a última some depois de meio segundo);
// - a tela, fora da área de trabalho: a agulha fica laranja no meio quando afinado e cinza fora dele
//   (pixels da captura), com captura (medidor-afinador.png);
// - o custo de uma leitura, que roda 10 vezes por segundo na thread da tela.

#include "SelfTestKit.h"
#include "../../dsp/Master.h"
#include "../../ui/NoteNames.h"
#include "../../ui/fx/FxWidgets.h"
#include "../../ui/Theme.h"

#include <cmath>
#include <vector>

namespace whynot::selftest
{

namespace
{
    /** Passa `seconds` de um seno (ou ruído, com hz = 0) pelo Medidor, em blocos de 512, como a placa. */
    void feed (dsp::MeterProcessor& meter, double rate, double hz, double seconds, float amp = 0.5f)
    {
        juce::Random random (7);
        const int n = (int) (rate * seconds);
        std::vector<float> l (512), r (512);

        for (int at = 0; at < n; at += 512)
        {
            for (int i = 0; i < 512; ++i)
            {
                const double t = (at + i) / rate;
                l[(size_t) i] = r[(size_t) i] = hz > 0.0 ? amp * (float) std::sin (2.0 * juce::MathConstants<double>::pi * hz * t)
                                                         : amp * (random.nextFloat() * 2.0f - 1.0f);
            }

            dsp::AudioBlock block { l.data(), r.data(), 512 };
            meter.process (block);
        }
    }

    double hzOf (int key, double cents)   { return 440.0 * std::pow (2.0, (key - 69 + cents / 100.0) / 12.0); }
}

void runMeterTunerSelfTest (SelfTestContext& ctx)
{
    auto& rep = ctx.rep;
    rep.section ("Medidor: afinador (22/12, pesquisa FL/Ableton)"_t);

    struct Case { int key; double cents; double rate; const char* what; };
    const Case cases[] = { { 28, 0.0, 48000.0, "Mi grave do baixo" }, { 45, 10.0, 48000.0, "Lá da guitarra +10 cents" },
                           { 69, -20.0, 48000.0, "voz no Lá 440 −20 cents" }, { 52, -35.0, 96000.0, "Mi da guitarra −35 cents a 96 kHz" } };

    for (const auto& c : cases)
    {
        dsp::MeterProcessor meter;
        meter.prepare (c.rate, 512);
        feed (meter, c.rate, hzOf (c.key, c.cents), 0.3);
        TunerView tuner;
        tuner.setFromTaps (meter.scopeLeft(), meter.scopeRight(), meter.sampleRate());
        rep.check (tuner.hasNote() && tuner.noteKey() == c.key && std::abs (tuner.noteCents() - c.cents) <= 2.0,
                   juce::String::fromUTF8 (c.what) + ": " + (tuner.hasNote() ? noteNamePt (tuner.noteKey()) + " " + juce::String (tuner.noteCents(), 1) + " cents"
                                                                             : juce::String ("sem nota"))
                       + " (esperado " + noteNamePt (c.key) + " " + juce::String (c.cents, 1) + ")");
    }

    // silêncio e ruído
    {
        dsp::MeterProcessor meter;
        meter.prepare (48000.0, 512);
        feed (meter, 48000.0, hzOf (45, 0.0), 0.3);
        TunerView tuner;
        tuner.setFromTaps (meter.scopeLeft(), meter.scopeRight(), 48000.0);
        const bool had = tuner.hasNote();

        feed (meter, 48000.0, 0.0, 0.3, 0.0f);
        int kept = 0;
        for (int i = 0; i < 10 && tuner.hasNote(); ++i, ++kept)
            tuner.setFromTaps (meter.scopeLeft(), meter.scopeRight(), 48000.0);

        dsp::MeterProcessor noisy;
        noisy.prepare (48000.0, 512);
        feed (noisy, 48000.0, 0.0, 0.3);
        TunerView noise;
        for (int i = 0; i < 3; ++i)
            noise.setFromTaps (noisy.scopeLeft(), noisy.scopeRight(), 48000.0);

        rep.check (had && kept >= 5 && kept <= 6 && ! tuner.hasNote() && ! noise.hasNote(),
                   "no silêncio a nota fica "_t + juce::String (kept) + " leituras (meio segundo) e some; ruído não vira nota"
                       + (noise.hasNote() ? " (deu " + noteNamePt (noise.noteKey()) + ")" : juce::String()));
    }

    // custo de uma leitura na thread da tela
    {
        dsp::MeterProcessor meter;
        meter.prepare (48000.0, 512);
        feed (meter, 48000.0, hzOf (28, 0.0), 0.3);
        TunerView tuner;
        const auto start = juce::Time::getMillisecondCounterHiRes();
        for (int i = 0; i < 20; ++i)
            tuner.setFromTaps (meter.scopeLeft(), meter.scopeRight(), 48000.0);
        const double ms = (juce::Time::getMillisecondCounterHiRes() - start) / 20.0;
        rep.check (ms < 8.0, "uma leitura do afinador custa "_t + juce::String (ms, 2) + " ms (10 por segundo na thread da tela; limite 8 ms)");
    }

    // a tela
    {
        theme::LookAndFeel laf;
        juce::Component parent;   // fora da área de trabalho
        parent.setLookAndFeel (&laf);
        TunerView view;
        parent.setSize (380, 44);
        parent.addAndMakeVisible (view);
        view.setBounds (parent.getLocalBounds());

        auto needle = [&view] (int key, double cents)
        {
            dsp::MeterProcessor meter;
            meter.prepare (48000.0, 512);
            feed (meter, 48000.0, hzOf (key, cents), 0.3);
            view.setFromTaps (meter.scopeLeft(), meter.scopeRight(), 48000.0);
            return view.createComponentSnapshot (view.getLocalBounds(), true, 1.0f);
        };

        // a agulha no meio da barra (depois dos 64 px do nome): laranja quando afinado
        const auto inTune = needle (45, 0.0);
        const auto off = needle (45, 30.0);
        const int cx = 8 + 64 + (380 - 16 - 64) / 2, cy = (44 - 8 - 14) / 2 + 4;
        auto orange = [] (juce::Colour c) { return c.getRed() > 200 && c.getGreen() > 80 && c.getGreen() < 150 && c.getBlue() < 80; };
        int lit = 0, litOff = 0;
        for (int dx = -2; dx <= 2; ++dx)
        {
            lit += orange (inTune.getPixelAt (cx + dx, cy)) ? 1 : 0;
            litOff += orange (off.getPixelAt (cx + dx, cy)) ? 1 : 0;
        }

        rep.check (lit >= 2 && litOff == 0,
                   "afinado, a agulha laranja fica no meio ("_t + juce::String (lit) + " pixels); a +30 cents ela sai do meio e fica cinza ("
                       + juce::String (litOff) + " laranja no meio)");

        juce::Image image (juce::Image::ARGB, 380, 44, true);
        {
            juce::Graphics g (image);
            g.fillAll (theme::colour::panel);
            g.drawImageAt (inTune, 0, 0);
        }
        const auto png = ctx.work.getChildFile ("medidor-afinador.png");
        png.deleteFile();
        bool saved = false;

        if (juce::FileOutputStream out (png); out.openedOk())
            saved = juce::PNGImageFormat().writeImageToStream (image, out);

        rep.check (saved, "captura do afinador com um Lá afinado (medidor-afinador.png)"_t);
        parent.removeChildComponent (&view);
        parent.setLookAndFeel (nullptr);
    }
}

} // namespace whynot::selftest
