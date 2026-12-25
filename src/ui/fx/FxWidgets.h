#pragma once

#include <JuceHeader.h>

#include "../../dsp/Processor.h"
#include "../../dsp/SpectrumTap.h"

#include <array>

namespace whynot
{

namespace fxui
{
    /** Texto de um valor com a unidade, em português ("1,2 kHz", "+3,0 dB", "Desligado"). */
    juce::String formatValue (const dsp::ParamInfo&, float value);

    /** Faixa do controle: logarítmica para frequências e tempos, inteira para listas. */
    juce::NormalisableRange<double> rangeFor (const dsp::ParamInfo&);

    juce::String utf8 (const char*);

    /** Maiúsculas com os acentos do português: o toUpperCase do JUCE não sobe "ç", "ã", "í"... no Windows
        ("AFINAçãO"). Como o caps do ShortcutEditor. */
    juce::String caps (const juce::String&);
}

/** Um juce::Slider cujo botão direito abre um menu (onMenu) em vez de começar a arrastar: o gesto não fica aberto
    por baixo do menu (bloco 4c, o "Ligar ao macro"). Sem onMenu, é um Slider comum. */
class MenuSlider : public juce::Slider
{
public:
    using juce::Slider::Slider;

    std::function<void()> onMenu;

    void mouseDown (const juce::MouseEvent& e) override
    {
        menuClick = e.mods.isPopupMenu() && onMenu != nullptr;

        if (menuClick)
            onMenu();
        else
            juce::Slider::mouseDown (e);
    }

    // só o clique que abriu o menu é engolido: arrastando com o esquerdo, o direito apertado no meio não deixa o
    // gesto preso (o JUCE manda o up do arraste com os botões de agora)
    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (! menuClick)
            juce::Slider::mouseDrag (e);
    }

    void mouseUp (const juce::MouseEvent& e) override
    {
        if (! std::exchange (menuClick, false))
            juce::Slider::mouseUp (e);
    }

private:
    bool menuClick = false;
};

/** Um parâmetro de efeito: knob (contínuo), botão (liga/desliga) ou lista (escolha).
    Nome em legenda em cima, valor em números embaixo. Mexer avisa por onChange; o começo e o
    fim do gesto viram um passo de desfazer só (onGestureStart / onGestureEnd). */
class ParamControl : public juce::Component,
                     public juce::SettableTooltipClient
{
public:
    explicit ParamControl (const dsp::ParamInfo&);

    void setValue (float value);   // sem avisar
    float getValue() const noexcept   { return value; }
    const dsp::ParamInfo& getInfo() const noexcept   { return info; }

    /** Arco laranja: o parâmetro está agindo agora (redução de ganho, por exemplo). */
    void setAccent (bool);

    /** Legenda mais curta que o nome (dentro de um grupo que já diz o contexto). */
    void setCaption (const juce::String& c)   { caption = c; repaint(); }

    std::function<void (float)> onChange;
    std::function<void()> onGestureStart, onGestureEnd;

    /** Botão direito no knob ou na legenda: o menu do parâmetro (ligar ao macro, controlador, automação). Sem ele, o
        botão direito oferece "Voltar ao padrão" (26/10, como no FL). */
    std::function<void()> onMenu;

    /** Volta ao valor padrão do parâmetro, como um gesto (um passo de desfazer). */
    void resetToDefault();

    /** "Voltar ao padrão (valor)" para o menu do botão direito. */
    juce::String resetLabel() const;

    static constexpr int cellWidth = 80, cellHeight = 84;

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;

private:
    void changed (float);
    void showMenu();

    const dsp::ParamInfo& info;
    juce::String caption;
    float value = 0.0f;
    MenuSlider knob { juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::NoTextBox };
    juce::TextButton toggle;
    juce::ComboBox list;
};

/** (22/12) Osciloscópio (o meio, L+R, preso na subida por zero) e vetorscópio (Lissajous: mono na vertical, fase
    invertida na horizontal), lado a lado. Quem tem as amostras chama setSignal 30 vezes por segundo. */
class ScopeView : public juce::Component
{
public:
    static constexpr int length = 2048;   // ~43 ms a 48 kHz: o vetorscópio usa todas; o osciloscópio, a janela
    static constexpr int window = 1024;   // ~21 ms: dois ciclos de um grave de 100 Hz

    /** As últimas `length` amostras de cada lado, da mais antiga para a mais nova. Devolve se o desenho muda: o mesmo
        sinal, ou silêncio depois de silêncio, não repinta (a placa escreve zeros parada). */
    bool setSignal (const float* left, const float* right);
    /** Para o autoteste: o tamanho da imagem dos pontos do vetorscópio (em pixels físicos). */
    juce::Point<int> dotsSize() const noexcept { return { dots.getWidth(), dots.getHeight() }; }
    void paint (juce::Graphics&) override;

private:
    std::array<float, length> l {}, r {};
    bool silent = true;
    juce::Image dots;           // (25/12) os 2048 pontos do vetorscópio, refeitos só com sinal novo ou outro tamanho
    bool dotsDirty = true;
    juce::Colour dotsColour;    // a cor do tema com que os pontos foram desenhados
};

/** (25/12) Quando o afinador mede. O YIN lê as últimas 8192 amostras (186 ms a 44,1 kHz, 85 ms a 96 kHz) e o scope
    só as últimas 2048: quando o scope diz "nada novo", a janela do afinador ainda pode ter o som de antes. Por isso
    cada sinal novo garante mais `reads` medidas a 10 Hz (1 s): a janela termina de passar e o afinador vê as 6
    leituras sem tom que apagam a nota. Parado e sem sinal novo, ele não mede (nem apaga a nota que está certa). */
struct TunerGate
{
    static constexpr int reads = 10;
    int left = reads;
    double clock = 1.0;   // segundos desde a última medida; quem desenha soma o dt

    bool due (bool signalChanged) noexcept
    {
        if (signalChanged)
            left = reads;

        if (left <= 0 || clock < 0.1 - 1.0e-6)
            return false;

        clock = 0.0;
        --left;
        return true;
    }
};

/** (25/12) Quanto tempo a tela está sem áudio novo. A placa entrega em blocos (4096 amostras a 44,1 kHz = 93 ms)
    e a tela anda a 60 ou 144 Hz: entre um bloco e outro há quadros sem nada novo, que não são silêncio. Os medidores
    só caem ou param depois de `hold` segundos sem bloco. */
struct AudioGap
{
    double hold = 0.2;
    double since = 1.0;

    /** fresh = chegou áudio novo desde o quadro anterior. Devolve se já passou o tempo de espera. */
    bool idle (bool fresh, double dt) noexcept
    {
        since = fresh ? 0.0 : since + dt;
        return since >= hold;
    }
};

/** Barra vertical de redução de ganho (de cima para baixo, laranja), com escala em dB. */
class ReductionMeter : public juce::Component
{
public:
    explicit ReductionMeter (float maxDb = 24.0f) : range (maxDb) {}

    /** dt = segundos desde a leitura anterior (o pico fica 1,5 s e desce a 15 dB/s, em qualquer taxa de quadros). */
    void setReduction (float db, double dt = 1.0 / 30.0);
    float getShown() const noexcept   { return current; }
    float getPeakHold() const noexcept   { return peakHold; }
    void paint (juce::Graphics&) override;

private:
    float range, current = 0.0f, peakHold = 0.0f;
    double holdLeft = 0.0;   // segundos que o pico ainda fica parado
};

/** Barra horizontal de -1 a +1 (correlação de fase). */
class CorrelationMeter : public juce::Component
{
public:
    void setValue (float v)   { if (std::abs (v - value) > 0.005f) { value = v; repaint(); } }
    void paint (juce::Graphics&) override;

private:
    float value = 1.0f;
};

/** (22/12, pesquisa FL/Ableton item 5) Afinador do Medidor: a nota que soa (nome em português), quanto ela está fora
    em cents e uma agulha de -50 a +50, laranja quando cabe em ±5 cents. Quem tem as amostras chama setSignal 10
    vezes por segundo, com o meio (L+R)/2; sem tom, a última nota fica meio segundo e some. */
class TunerView : public juce::Component
{
public:
    static constexpr float inTuneCents = 5.0f;

    /** As últimas `count` amostras do meio, da mais antiga para a mais nova, na taxa `sampleRate`. */
    void setSignal (const float* mid, int count, double sampleRate);
    /** O meio das últimas ~170 ms (dois períodos do Mi grave do baixo) das duas derivações do Medidor, a qualquer taxa. */
    void setFromTaps (const dsp::SpectrumTap& left, const dsp::SpectrumTap& right, double sampleRate);
    void paint (juce::Graphics&) override;

    bool hasNote() const noexcept   { return key >= 0; }
    int noteKey() const noexcept    { return key; }
    float noteCents() const noexcept { return cents; }

private:
    int key = -1, misses = 0;
    std::vector<float> tapLeft, tapRight, decimated;   // reaproveitados a cada leitura
    float cents = 0.0f;
};

} // namespace whynot
