// Autoteste do osciloscópio e do vetorscópio do Medidor (22/12, item da pesquisa: ver fase e mono do grave):
// - a subida por zero prende a onda; o ponto do vetorscópio: mono na vertical, fase invertida na horizontal;
// - o Medidor guarda os dois lados sem mudar o som;
// - a tela (ScopeView), fora da área de trabalho: mono acende a linha do meio em pé, fase invertida a deitada
//   (pixels da captura), com captura (medidor-scope.png).

#include "SelfTestKit.h"
#include "../../dsp/Master.h"
#include "../../dsp/Scope.h"
#include "../../ui/fx/FxWidgets.h"
#include "../../ui/Theme.h"

#include <array>
#include <cmath>

namespace whynot::selftest
{

namespace
{
    bool orange (juce::Colour c)   { return c.getRed() > 90 && c.getRed() > c.getBlue() + 60 && c.getRed() > c.getGreen() + 20; }

    /** Pixels "acesos" (laranja do vetorscópio) numa coluna ou numa linha do quadrado da direita. */
    int lit (const juce::Image& image, juce::Rectangle<int> box, bool vertical)
    {
        int count = 0;
        const auto c = box.getCentre();

        for (int k = box.getY() + 8; vertical && k < box.getBottom() - 8; ++k)
            count += orange (image.getPixelAt (c.x, k)) ? 1 : 0;

        for (int k = box.getX() + 8; ! vertical && k < box.getRight() - 8; ++k)
            count += orange (image.getPixelAt (k, c.y)) ? 1 : 0;

        return count;
    }
}

void runMeterScopeSelfTest (SelfTestContext& ctx)
{
    auto& rep = ctx.rep;
    rep.section ("Medidor: osciloscópio e vetorscópio (22/12, pesquisa)"_t);

    constexpr int n = ScopeView::length;
    std::array<float, n> sine {}, inverted {};

    for (int i = 0; i < n; ++i)
    {
        sine[(size_t) i] = 0.8f * (float) std::sin (2.0 * juce::MathConstants<double>::pi * 220.0 * (i + 37) / 48000.0);
        inverted[(size_t) i] = -sine[(size_t) i];
    }

    // as contas
    {
        const int t = dsp::scope::trigger (sine.data(), n, ScopeView::window);
        const auto mono = dsp::scope::vector (0.5f, 0.5f), phase = dsp::scope::vector (0.5f, -0.5f);
        std::array<float, 64> silence {};
        rep.check (t > 0 && t <= n - ScopeView::window && sine[(size_t) t - 1] <= 0.0f && sine[(size_t) t] > 0.0f
                       && dsp::scope::trigger (silence.data(), 64, 16) == 48
                       && std::abs (mono.x) < 1e-6f && std::abs (mono.y - 0.7071f) < 1e-3f && std::abs (phase.y) < 1e-6f,
                   "a subida por zero prende a onda (amostra "_t + juce::String (t) + "); mono vai na vertical e fase invertida na horizontal; silêncio não trava");
    }

    // o Medidor guarda os dois lados sem mudar o som
    {
        dsp::MeterProcessor meter;
        meter.prepare (48000.0, 512);
        std::array<float, n> l = sine, r = inverted;
        for (int at = 0; at < n; at += 512)
        {
            dsp::AudioBlock block { l.data() + at, r.data() + at, 512 };
            meter.process (block);
        }

        std::array<float, n> gotL {}, gotR {};
        meter.scopeLeft().read (gotL.data(), n);
        meter.scopeRight().read (gotR.data(), n);
        rep.check (l == sine && r == inverted && gotL == sine && gotR == inverted,
                   "o Medidor não muda o som e guarda os dois lados, amostra por amostra"_t);
    }

    // a tela
    {
        theme::LookAndFeel laf;
        juce::Component parent;   // fora da área de trabalho
        parent.setLookAndFeel (&laf);
        ScopeView view;
        parent.setSize (380, 150);
        parent.addAndMakeVisible (view);
        view.setBounds (parent.getLocalBounds());

        const auto vecBox = juce::Rectangle<int> (380 - 150, 0, 150, 150).reduced (6);
        view.setSignal (sine.data(), sine.data());
        const auto monoImage = view.createComponentSnapshot (view.getLocalBounds(), true, 1.0f);
        view.setSignal (sine.data(), inverted.data());
        const auto phaseImage = view.createComponentSnapshot (view.getLocalBounds(), true, 1.0f);

        const int monoUp = lit (monoImage, vecBox, true), monoSide = lit (monoImage, vecBox, false);
        const int phaseUp = lit (phaseImage, vecBox, true), phaseSide = lit (phaseImage, vecBox, false);
        rep.check (monoUp > 40 && monoSide < 6 && phaseSide > 40 && phaseUp < 6,
                   "vetorscópio: o mono acende a linha em pé ("_t + juce::String (monoUp) + " pixels, deitada " + juce::String (monoSide)
                       + "); a fase invertida, a deitada (" + juce::String (phaseSide) + ", em pé " + juce::String (phaseUp) + ")");

        juce::Image image (juce::Image::ARGB, 380, 150, true);
        {
            juce::Graphics g (image);
            g.fillAll (theme::colour::panel);
            g.drawImageAt (monoImage, 0, 0);
        }
        const auto png = ctx.work.getChildFile ("medidor-scope.png");
        png.deleteFile();
        bool saved = false;

        if (juce::FileOutputStream out (png); out.openedOk())
            saved = juce::PNGImageFormat().writeImageToStream (image, out);

        rep.check (saved, "captura do osciloscópio e do vetorscópio com um seno mono (medidor-scope.png)"_t);
        parent.removeChildComponent (&view);
        parent.setLookAndFeel (nullptr);
    }
}

} // namespace whynot::selftest
