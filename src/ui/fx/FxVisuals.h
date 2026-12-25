#pragma once

#include <JuceHeader.h>

#include "../../engine/WhynotFx.h"

namespace whynot
{

/** A parte "viva" da janela de um efeito: curva do EQ com o espectro, curva do compressor,
    medidores de loudness... Lê os medidores do plugin (atomics) a cada quadro e desenha a partir
    dos valores do modelo. Pode mexer em parâmetros (arrastar um ponto do EQ). */
class FxVisual : public juce::Component
{
public:
    explicit FxVisual (WhynotFxPlugin& p) : plugin (p) {}

    /** Valores atuais, na ordem dos parâmetros do efeito. */
    /** (23/12) Só repinta se algum valor mudou: o FxEditor chama a cada mudança do mixer, e a curva do EQ é cara. */
    virtual void setValues (const std::vector<float>& v)   { if (v != values) { values = v; repaint(); } }

    /** A cada quadro da tela, para medidores; dt = segundos desde o anterior. */
    virtual void tick (double /*dt*/) {}

    /** Quantas vezes o tick pediu para redesenhar o visual (o autoteste confere que parado não pede nada). */
    int getRedraws() const noexcept   { return redraws; }
    juce::Rectangle<int> getRedrawArea() const noexcept   { return redrawArea; }   // o que o último redraw pediu

    std::function<void (int index, float value)> onParam;
    std::function<void()> onGestureStart, onGestureEnd;

    /** Altura que o visual pede para cada efeito (0 = sem visual). */
    static int heightFor (const juce::String& type);
    static std::unique_ptr<FxVisual> create (WhynotFxPlugin&);

protected:
    float value (const char* id) const;
    int indexOf (const char* id) const   { return plugin.getInfo().indexOf (id); }
    void redraw()   { redraw (getLocalBounds()); }
    void redraw (juce::Rectangle<int> area)   { ++redraws; redrawArea = area; repaint (area); }

    WhynotFxPlugin& plugin;
    std::vector<float> values;
    int redraws = 0;
    juce::Rectangle<int> redrawArea;
};

} // namespace whynot
