#pragma once

#include <JuceHeader.h>

#include "Controls.h"
#include "LevelMeter.h"
#include "fx/FxWidgets.h"
#include "fx/InsertPanel.h"
#include "../model/Project.h"

namespace whynot
{

class AppController;
namespace dsp { class Processor; }

class MixerStrip : public juce::Component,
                   public juce::SettableTooltipClient
{
public:
    MixerStrip (AppController&, const juce::String& trackId);
    ~MixerStrip() override;

    const juce::String& getTrackId() const noexcept   { return trackId; }
    void update (const Project&, const MixerTrack&);
    void tick();
    void setSelected (bool);

    /** Redução de ganho (07/12, docs/fl-x-whynot-2026-12.md): quanto os compressores nativos da trilha estão
        abaixando agora, em dB positivos (a soma da cadeia, sem os que estão em bypass). Barra laranja ao lado do medidor. */
    float getReductionDb() const noexcept              { return reductionDb; }
    void showReduction (float db);
    /** A redução de um efeito nativo agora (dB positivos); 0 nos que não comprimem (e no gate, que fecha no silêncio). */
    static float reductionOf (const juce::String& fxType, const dsp::Processor&);

    /** Gravação (3.5): a trilha armada mostra o pico da entrada (0 a 1+) e pisca o armar enquanto grava. */
    bool isArmed() const noexcept                      { return armed; }
    void setRecordState (float inputPeak, bool recording);

    std::function<void (const juce::String&, bool)> onStatus;
    std::function<void()> onSelect;

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;

private:
    juce::Rectangle<int> tapeArea() const     { return { 6, 8, getWidth() - 12, 28 }; }
    juce::Rectangle<int> outputArea() const   { return { 6, 42, getWidth() - 12, 24 }; }
    juce::Rectangle<int> fxArea() const       { return { 6, 70, getWidth() - 12, 20 }; }
    juce::Rectangle<int> foldArea() const     { return { 6, 70, 30, 20 }; }   // grupos (04/12): recolher, no começo da linha dos efeitos
    void toggleCollapsed();
    void showOutputMenu();
    void showNameMenu();
    void showMonitorMenu();   // botão direito no armar: monitorar a entrada (gravar voz)
    void toggleFrozen();
    void rename();
    /** (leva 46) O volume que se ouve: o do fader ou, com a curva de volume valendo, o da curva sob a agulha. */
    float heardVolumeDb() const;

    AppController& app;
    const juce::String trackId;
    juce::String name, outputName;
    juce::Colour colour;
    bool isMaster = false, selected = false;
    bool outputIsMaster = false;   // destino padrão: a pílula sai em cinza
    float volumeDb = 0.0f;
    juce::String fxSummary;
    int fxCount = 0;
    bool armed = false, frozen = false;
    int groupSize = 0;             // grupos (04/12): quantas trilhas saem por esta; > 0 = é um grupo
    bool collapsed = false;
    juce::Array<juce::Colour> groupColours;   // os grupos por onde ela sai, do mais perto ao mais longe (as faixas no topo)
    juce::String monitor;          // MixerTrack::monitor: "" = quando armada, "off", "on"
    bool armMenuClick = false;
    int openGestures = 0;          // arrastes abertos do fader e do pan: o destrutor fecha os que sobrarem     // o botão direito no armar abriu o menu: o clique dele não arma
    float inputLevel = 0.0f;   // 0 a 1 na escala do medidor
    double lastInputTick = -1.0;   // ms: a queda do medidor da entrada conta o tempo, não os quadros
    juce::StringArray dynamicsInserts;   // inserts nativos que comprimem (os ids), lidos a cada tique
    float reductionDb = 0.0f;
    double lastReductionTick = -1.0;
    juce::Rectangle<int> reductionArea() const   { return meter.getBounds().translated (meter.getWidth() + 1, 0).withWidth (3); }

    LevelMeter meter { true };
    MenuSlider fader { juce::Slider::LinearVertical, juce::Slider::NoTextBox };   // botão direito: o controlador MIDI
    MenuSlider pan { juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::NoTextBox };
    juce::TextButton muteButton { "M" }, soloButton { "S" };
    IconButton armButton { "Armar", Icon::record, {}, IconButton::Style::filled };   // o terceiro da linha: M S ●
};

class MixerView : public juce::Component,
                  public juce::DragAndDropContainer
{
public:
    explicit MixerView (AppController&);

    void refresh (const Project&);
    void tick();

    std::function<void (const juce::String&, bool)> onStatus;

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;

    /** Trilha cujos efeitos aparecem no painel da direita. */
    void selectTrack (const juce::String& mixerId);

    /** O LUFS do master na barra de cima (bloco 1, 22/10): o texto de agora, para o autoteste. */
    juce::String getLoudnessText() const;
    /** O alvo de loudness (0 = nenhum), escolhido no clique do LUFS. */
    static void setLoudnessTarget (float lufs, const juce::String& name);
    /** Comparar com e sem efeitos (mixer.compare): "off", "bypass" ou "matched". */
    void setCompareMode (const juce::String& mode);
    const juce::String& getCompareMode() const noexcept   { return compareMode; }

private:
    void showStyleMenu();
    void showCompareMenu();
    void showLoudnessMenu();
    juce::Rectangle<int> loudnessArea() const;

    AppController& app;
    juce::Viewport viewport;
    juce::Component stripHolder;
    juce::OwnedArray<MixerStrip> strips;
    std::unique_ptr<MixerStrip> masterStrip;
    InsertPanel insertPanel;
    juce::Viewport panelViewport;
    IconButton styleButton { "Estilo de mixagem: aplica a receita de um gênero em todas as trilhas e no master"_t, Icon::mixer,
                             "Estilo de mixagem" };
    IconButton compareButton { "Comparar com e sem efeitos", Icon::speaker, "Comparar" };
    juce::String selectedTrack;
    juce::String compareMode { "off" };

    // o LUFS do master: o que está na tela (repinta só quando muda) e o alvo escolhido (vale para a sessão)
    float shownLufs = -100.0f, shownPeak = -100.0f;
    bool shownLive = false, wasPlaying = false;
    static inline float targetLufs = 0.0f;   // 0 = sem alvo
    static inline juce::String targetName;

    static constexpr int stripWidth = 96, headerHeight = theme::metric::toolbar;
};

} // namespace whynot
