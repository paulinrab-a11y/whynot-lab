#include "GuidedTour.h"
#include "Theme.h"

namespace whynot
{

using namespace theme;

GuidedTour::GuidedTour()
{
    setWantsKeyboardFocus (true);
    setInterceptsMouseClicks (true, true);
    addAndMakeVisible (nextButton);
    addAndMakeVisible (skipButton);
    nextButton.onClick = [this] { next(); };
    skipButton.onClick = [this] { skip(); };
    setVisible (false);
}

void GuidedTour::start (std::vector<Step> list)
{
    steps = std::move (list);
    index = 0;

    if (steps.empty())
        return;

    setVisible (true);
    toFront (true);
    resized();
    repaint();
}

void GuidedTour::next()
{
    if (++index >= (int) steps.size())
        return finish (true);

    resized();
    repaint();
}

void GuidedTour::skip()   { finish (false); }

void GuidedTour::finish (bool finished)
{
    index = (int) steps.size();
    setVisible (false);

    if (onDone)
        onDone (finished);
}

juce::Rectangle<int> GuidedTour::hole() const
{
    if (! juce::isPositiveAndBelow (index, (int) steps.size()) || ! steps[(size_t) index].area)
        return {};

    return steps[(size_t) index].area().getIntersection (getLocalBounds());
}

juce::Rectangle<int> GuidedTour::cardBounds() const
{
    const auto h = hole();
    auto card = juce::Rectangle<int> (cardWidth, cardHeight);

    if (h.isEmpty())
        return card.withCentre (getLocalBounds().getCentre());

    // ao lado da área, onde couber: embaixo, em cima, à direita, à esquerda; senão, dentro dela no canto
    const int g = metric::gap * 2;
    const juce::Rectangle<int> options[] {
        card.withPosition (h.getX() + g, h.getBottom() + g), card.withPosition (h.getX() + g, h.getY() - g - cardHeight),
        card.withPosition (h.getRight() + g, h.getY() + g), card.withPosition (h.getX() - g - cardWidth, h.getY() + g) };

    for (auto& o : options)
        if (getLocalBounds().reduced (metric::gap).contains (o))
            return o;

    return card.withPosition (h.getRight() - cardWidth - g, h.getY() + g).constrainedWithin (getLocalBounds());
}

void GuidedTour::resized()
{
    if (! juce::isPositiveAndBelow (index, (int) steps.size()))
        return;

    const bool last = index == (int) steps.size() - 1;
    nextButton.setLabel (last ? "Começar"_t : "Próximo"_t);
    skipButton.setVisible (! last);

    auto r = cardBounds().reduced (metric::pad).removeFromBottom (metric::control);
    nextButton.setBounds (r.removeFromRight (nextButton.getIdealWidth (metric::control)));
    r.removeFromRight (metric::gap);
    skipButton.setBounds (r.removeFromRight (skipButton.getIdealWidth (metric::control)));
}

void GuidedTour::paint (juce::Graphics& g)
{
    if (! juce::isPositiveAndBelow (index, (int) steps.size()))
        return;

    const auto h = hole();

    // o resto escurecido; a área do passo fica clara, com a borda laranja
    juce::Path dim;
    dim.addRectangle (getLocalBounds().toFloat());

    if (! h.isEmpty())
    {
        dim.addRoundedRectangle (h.toFloat().reduced (1.0f), metric::radiusCard);
        dim.setUsingNonZeroWinding (false);
    }

    g.setColour (juce::Colours::black.withAlpha (0.62f));
    g.fillPath (dim);

    if (! h.isEmpty())
    {
        g.setColour (colour::signal);
        g.drawRoundedRectangle (h.toFloat().reduced (1.0f), metric::radiusCard, 2.0f);
    }

    const auto card = cardBounds();
    g.setColour (colour::raised);
    g.fillRoundedRectangle (card.toFloat(), metric::radiusCard);
    g.setColour (colour::line);
    g.drawRoundedRectangle (card.toFloat().reduced (0.5f), metric::radiusCard, 1.0f);

    auto r = card.reduced (metric::pad);
    const auto& step = steps[(size_t) index];
    g.setColour (colour::textFaint);
    g.setFont (font (12.0f));
    g.drawText (juce::String (index + 1) + " de " + juce::String ((int) steps.size()), r.removeFromTop (16), juce::Justification::topLeft);
    g.setColour (colour::text);
    g.setFont (font (17.0f, Weight::semibold));
    g.drawText (step.title, r.removeFromTop (26), juce::Justification::centredLeft);
    r.removeFromBottom (metric::control + metric::gap);
    g.setColour (colour::textDim);
    g.setFont (font (14.0f));
    g.drawFittedText (step.text, r, juce::Justification::topLeft, 4, 1.0f);
}

bool GuidedTour::keyPressed (const juce::KeyPress& key)
{
    if (key == juce::KeyPress::escapeKey)
        skip();
    else if (key == juce::KeyPress::returnKey || key == juce::KeyPress::rightKey)
        next();
    else
        return false;

    return true;
}

} // namespace whynot
