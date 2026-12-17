#pragma once

#include <JuceHeader.h>

#include "Controls.h"

namespace whynot
{

/** Tour da primeira abertura (22/12): 5 cartões curtos, um por parte da tela, com o resto escurecido.
    - "Próximo" anda, "Pular o tour" (ou Esc) fecha de vez; o último botão é "Começar".
    - Cobre o MainComponent inteiro; a área de cada passo vem de uma função, porque as telas mudam de lugar.
    - Fica só na janela do app (filho do MainComponent): não rouba o foco de outro programa. */
class GuidedTour : public juce::Component
{
public:
    struct Step
    {
        juce::String title, text;
        std::function<juce::Rectangle<int>()> area;   // em coordenadas do pai; vazia = cartão no meio, sem recorte
    };

    GuidedTour();

    void start (std::vector<Step>);
    void next();
    void skip();

    int stepIndex() const noexcept      { return index; }
    int stepCount() const noexcept      { return (int) steps.size(); }
    bool isRunning() const noexcept     { return isVisible() && index < (int) steps.size(); }

    /** finished = viu até o fim (false = pulou). Quem chama guarda que o tour já foi visto. */
    std::function<void (bool finished)> onDone;

    void paint (juce::Graphics&) override;
    void resized() override;
    bool keyPressed (const juce::KeyPress&) override;
    void mouseUp (const juce::MouseEvent&) override   {}   // o clique fora do cartão não atravessa para as telas

    static constexpr int cardWidth = 340, cardHeight = 176;

private:
    juce::Rectangle<int> hole() const;
    juce::Rectangle<int> cardBounds() const;
    void finish (bool finished);

    std::vector<Step> steps;
    int index = 0;
    IconButton nextButton { "Próximo"_t, Icon::none, "Próximo"_t, IconButton::Style::filled };
    IconButton skipButton { "Pular o tour"_t, Icon::none, "Pular o tour"_t };
};

} // namespace whynot
