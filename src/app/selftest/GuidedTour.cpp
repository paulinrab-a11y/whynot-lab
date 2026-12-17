// Autoteste do tour da primeira abertura (22/12): o GuidedTour sozinho, fora da área de trabalho.
// - anda pelos passos com Próximo (e com Enter/seta), o último botão é "Começar" e termina com finished = true;
// - "Pular o tour" e Esc fecham de vez com finished = false;
// - o cartão fica ao lado da área do passo, sem cobri-la, e dentro da tela; passo sem área: cartão no meio;
// - a área do passo fica clara e o resto escurecido (pixels da captura), com captura (tour.png).

#include "SelfTestKit.h"
#include "../../ui/GuidedTour.h"
#include "../../ui/Theme.h"

namespace whynot::selftest
{

void runGuidedTourSelfTest (SelfTestContext& ctx)
{
    auto& rep = ctx.rep;
    rep.section ("Tour da primeira abertura: 5 passos curtos, que dá para pular (22/12)"_t);

    theme::LookAndFeel laf;
    juce::Component screen;   // o "MainComponent" do teste, fora da área de trabalho
    screen.setLookAndFeel (&laf);
    screen.setSize (1440, 880);
    juce::Component rack;     // uma tela de mentira onde o passo 2 aponta
    screen.addAndMakeVisible (rack);
    rack.setBounds (200, 100, 600, 300);

    GuidedTour tour;
    screen.addChildComponent (tour);
    tour.setBounds (screen.getLocalBounds());

    int done = -1;
    tour.onDone = [&done] (bool finished) { done = finished ? 1 : 0; };

    auto steps = [&rack]
    {
        return std::vector<GuidedTour::Step> {
            { "Um"_t, "Sem área: o cartão no meio."_t, {} },
            { "Dois"_t, "A tela de mentira."_t, [&rack] { return rack.getBounds(); } },
            { "Três"_t, "O último."_t, [] { return juce::Rectangle<int> (1300, 760, 140, 120); } } };
    };

    // andar até o fim
    tour.start (steps());
    const auto centred = juce::Rectangle<int> (GuidedTour::cardWidth, GuidedTour::cardHeight).withCentre (screen.getLocalBounds().getCentre());
    juce::Image first = tour.createComponentSnapshot (tour.getLocalBounds(), true, 1.0f);
    const bool middle = first.getPixelAt (centred.getCentreX(), centred.getY() + 6) != first.getPixelAt (20, 20);
    tour.next();

    // passo 2: a área clara (o fundo da tela aparece) e o resto escuro
    auto image = juce::Image (juce::Image::ARGB, 1440, 880, true);
    {
        juce::Graphics g (image);
        g.fillAll (juce::Colour (0xff808080));   // a tela de baixo, cinza: no buraco fica cinza; fora, escurece
        g.drawImageAt (tour.createComponentSnapshot (tour.getLocalBounds(), true, 1.0f), 0, 0);
    }
    const auto inside = image.getPixelAt (500, 250), outside = image.getPixelAt (1300, 60);
    const bool hole = inside.getBrightness() > 0.45f && outside.getBrightness() < 0.35f;
    rep.check (tour.isRunning() && tour.stepIndex() == 1 && middle && hole,
               "passo 2 de 3: a área do passo fica clara ("_t + juce::String (inside.getBrightness(), 2) + ") e o resto escuro ("
                   + juce::String (outside.getBrightness(), 2) + "); o passo sem área tem o cartão no meio");

    {
        auto png = ctx.work.getChildFile ("tour.png");
        png.deleteFile();
        bool saved = false;

        if (juce::FileOutputStream out (png); out.openedOk())
            saved = juce::PNGImageFormat().writeImageToStream (image, out);

        rep.check (saved, "captura do passo 2 (tour.png)"_t);
    }

    tour.keyPressed (juce::KeyPress (juce::KeyPress::returnKey));
    rep.check (tour.stepIndex() == 2 && done == -1, "Enter anda para o último passo, sem terminar ainda"_t);
    tour.next();
    rep.check (done == 1 && ! tour.isVisible(), "no último, Começar termina o tour (finished) e ele some"_t);

    // pular
    done = -1;
    tour.start (steps());
    tour.skip();
    const bool skipped = done == 0 && ! tour.isVisible();
    done = -1;
    tour.start (steps());
    tour.next();
    tour.keyPressed (juce::KeyPress (juce::KeyPress::escapeKey));
    rep.check (skipped && done == 0 && ! tour.isVisible(), "Pular o tour e Esc fecham de vez, sem finished"_t);

    // o cartão ao lado da área, sem cobrir, dentro da tela (também no canto de baixo à direita)
    tour.start (steps());
    tour.next();
    bool placed = true;

    for (int k = 1; k <= 2; ++k)
    {
        juce::Rectangle<int> buttons;   // os botões visíveis do cartão (Próximo e Pular)

        for (auto* c : tour.getChildren())
            if (c->isVisible())
                buttons = buttons.isEmpty() ? c->getBounds() : buttons.getUnion (c->getBounds());

        const auto area = k == 1 ? rack.getBounds() : juce::Rectangle<int> (1300, 760, 140, 120);
        placed = placed && ! buttons.isEmpty() && screen.getLocalBounds().contains (buttons) && (k == 2 || ! area.intersects (buttons));

        if (k == 1)
            tour.next();
    }

    rep.check (placed, "os botões do cartão ficam dentro da tela e, no passo 2, fora da área que ele mostra"_t);
    tour.skip();
    screen.removeChildComponent (&tour);
    screen.setLookAndFeel (nullptr);
}

} // namespace whynot::selftest
