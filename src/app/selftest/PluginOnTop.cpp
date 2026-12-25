// Autoteste do "Na frente" da janela de plugin (09/12; docs/pesquisa-comunidade-2026-12.md item 37):
// - a faixa com o botão fica em cima do editor e acompanha o tamanho dele;
// - o botão avisa a janela (que chama o setAlwaysOnTop) e o plugin.setOnTop guarda a escolha para as próximas;
// - captura sem janela (plugin-na-frente.png). A janela de verdade não abre aqui: tomaria o foco do usuário.

#include "SelfTestKit.h"
#include "../../ui/PluginWindow.h"
#include "../../ui/Theme.h"

namespace whynot::selftest
{

void runPluginOnTopSelfTest (SelfTestContext& ctx)
{
    auto& rep = ctx.rep;
    rep.section ("Janela do plugin na frente (pesquisa da comunidade, 09/12)"_t);

    const bool before = PluginWindow::onTopByDefault();   // a preferência é do usuário: volta no fim

    auto r = ctx.app.run ("plugin.setOnTop", args ({ { "on", true } }));
    rep.check (r.ok && PluginWindow::onTopByDefault() && (bool) r.value["on"],
               "plugin.setOnTop { on: true } guarda a escolha para as próximas janelas"_t);
    r = ctx.app.run ("plugin.setOnTop", args ({ { "on", false } }));
    rep.check (r.ok && ! PluginWindow::onTopByDefault() && ! (bool) ctx.app.run ("plugin.setOnTop").value["on"],
               "desligar também fica guardado; sem \"on\" só lê"_t);

    {
        struct FakeEditor : juce::Component
        {
            void paint (juce::Graphics& g) override
            {
                g.fillAll (juce::Colour (0xff2a3140));
                g.setColour (juce::Colours::white);
                g.drawText ("Editor do plugin", getLocalBounds(), juce::Justification::centred);
            }
        } editor;

        editor.setSize (420, 260);
        theme::LookAndFeel laf;
        juce::Component host;   // fora da área de trabalho: não rouba o foco de ninguém
        host.setLookAndFeel (&laf);
        PluginFrame frame (editor);
        host.addAndMakeVisible (frame);
        host.setSize (frame.getWidth(), frame.getHeight());

        rep.check (frame.getWidth() == 420 && frame.getHeight() == 260 + PluginFrame::barHeight && editor.getY() == PluginFrame::barHeight,
                   "a faixa do \"Na frente\" fica em cima do editor ("_t + juce::String (frame.getWidth()) + " x " + juce::String (frame.getHeight()) + ")");

        editor.setSize (520, 300);   // um plugin que muda de tamanho sozinho
        rep.check (frame.getWidth() == 520 && frame.getHeight() == 300 + PluginFrame::barHeight,
                   "o editor mudou de tamanho e a janela foi junto"_t);

        int calls = 0;
        bool last = false;
        frame.onOnTopChanged = [&] (bool on) { ++calls; last = on; };
        frame.getOnTopButton().triggerClick();

        // (25/12) O triggerClick chega pela fila. No Mac do CI, 50 ms fixos às vezes não bastavam (4 falhas em 16 runs, com o
        // código do botão igual): espera o aviso chegar, até 2 s, e mostra o que chegou. Botão quebrado continua falhando.
        const auto waitStart = juce::Time::getMillisecondCounterHiRes();

        while (calls == 0 && juce::Time::getMillisecondCounterHiRes() - waitStart < 2000.0)
            juce::MessageManager::getInstance()->runDispatchLoopUntil (10);

        const double waited = juce::Time::getMillisecondCounterHiRes() - waitStart;
        rep.check (calls == 1 && last && frame.getOnTopButton().getToggleState(),
                   "clicar no \"Na frente\" liga e avisa a janela ("_t + juce::String (calls) + " aviso(s), ligado "
                       + (frame.getOnTopButton().getToggleState() ? juce::String ("sim") : "não"_t) + ", chegou em " + juce::String (waited, 0) + " ms)");

        host.setSize (frame.getWidth(), frame.getHeight());
        const auto png = ctx.work.getChildFile ("plugin-na-frente.png");
        const auto image = juce::SoftwareImageType().convert (host.createComponentSnapshot (host.getLocalBounds(), true, 1.0f));
        png.deleteFile();
        bool saved = false;

        if (juce::FileOutputStream out (png); out.openedOk())
            saved = juce::PNGImageFormat().writeImageToStream (image, out);

        rep.check (saved, "captura da faixa com o botão ligado (plugin-na-frente.png)"_t);
        host.removeChildComponent (&frame);
        host.setLookAndFeel (nullptr);
    }

    PluginWindow::setOnTopByDefault (before);
}

} // namespace whynot::selftest
