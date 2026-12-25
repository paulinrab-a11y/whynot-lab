#pragma once

#include <JuceHeader.h>

#include "Theme.h"
#include "../model/Project.h"

namespace whynot
{

class AppController;

/** Channel rack: um canal por linha, com mute, armar (notas ao vivo), nome, saída e os passos.
    Canal com notas no piano roll mostra a miniatura delas no lugar dos passos.
    Desenhado num componente só (hit-test por região) para ficar leve com muitos canais.
*/
class ChannelRack : public juce::Component,
                    public juce::FileDragAndDropTarget,
                    public juce::DragAndDropTarget,
                    public juce::TooltipClient
{
public:
    explicit ChannelRack (AppController&);
    ~ChannelRack() override;

    void refresh (const Project&);
    void setPlayheadStep (int step);
    /** A área que a agulha no passo `step` repinta (autoteste da fluidez: o custo de um quadro). */
    juce::Rectangle<int> playheadColumn (int step) const;
    /** O que o hover com o mouse neste ponto acende, e portanto o que se repinta quando ele entra ou sai (autoteste). */
    juce::Rectangle<int> hoverRepaintArea (juce::Point<int> mouse) const   { return hoverArea (hitTest (mouse)); }
    /** O começo do play no PAT (29/10), em ticks dentro do padrão; a marca fica sobre o passo (só quando não é o
        começo). -1 esconde (no SONG). */
    void setPatternStart (int ticks);
    /** O swing global (29/10), o knob no topo: um gesto de desfazer por arrasto. Público para o autoteste. */
    juce::Slider& getSwingKnob() noexcept   { return swingKnob; }
    /** O ponto da faixa de cima dos passos que marca o começo do play no passo `step` (autoteste). */
    juce::Point<int> stepRulerPoint (int step) const;
    void setSelectedChannel (const juce::String&);
    const juce::String& getSelectedChannel() const noexcept   { return selectedChannel; }
    /** Fatiar um beat em segundo plano pelo rack: o canal que chega fica selecionado se a seleção não mudou no meio. */
    void sliceInBackground (const juce::File& beat);
    /** Bloco por canal (16/11): "Pôr na playlist (só este canal)", no menu do nome do canal. Cria um bloco do padrão
        atual que toca só este canal (PlaylistItem::channel), na agulha (ou no começo do trecho selecionado), na
        primeira raia livre naquele trecho. false (com o motivo no status) se o canal não tem nada no padrão. */
    bool placeInPlaylist (const juce::String& channel);
    int getIdealHeight() const;
    /** Filtro de canais (11/12): só as linhas cujo nome contém o texto (sem diferença de maiúscula). Só a tela: o projeto
        não muda e o filtro não vai para o .wnl. Vazio = todos. A caixa "Filtrar canais" no rodapé chama isto. */
    void setChannelFilter (const juce::String&);
    juce::StringArray visibleChannels() const;   // os ids das linhas mostradas, em ordem (autoteste)
    /** Exportar o MIDI só deste canal (07/12): o que o item do menu faz depois de escolher o arquivo (público para o autoteste).
        O padrão atual no PAT, a música inteira no SONG. */
    bool exportChannelMidi (const juce::String& channel, const juce::File& file);

    std::function<void (const juce::String& message, bool isError)> onStatus;
    std::function<void (const juce::String& channel)> onChannelSelected;
    std::function<void (const juce::String& channel)> onOpenPianoRoll;

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;

    bool isInterestedInFileDrag (const juce::StringArray&) override;
    void fileDragEnter (const juce::StringArray&, int, int) override   { dragOver = true; repaint(); }
    void fileDragExit (const juce::StringArray&) override              { dragOver = false; repaint(); }
    void filesDropped (const juce::StringArray&, int x, int y) override;

    // instrumento arrastado do navegador de plugins ("plugin:<id>") ou som do navegador de sons ("sample:<caminho>")
    bool isInterestedInDragSource (const SourceDetails&) override;
    void itemDragEnter (const SourceDetails&) override   { dragOver = true; repaint(); }
    void itemDragExit (const SourceDetails&) override    { dragOver = false; repaint(); }
    void itemDropped (const SourceDetails&) override;

    juce::String getTooltip() override;

    /** O menu do "+" (o mesmo do clique): os favoritos primeiro (instrumentos VST3 e presets do WHYNOT Synth
        marcados com a estrela), sample, WHYNOT Synth e os instrumentos VST3 com estrela. Cada item escolhido roda
        actions[id - 1]. Público para o autoteste conferir a ordem. */
    juce::PopupMenu createAddMenu (std::vector<std::function<void()>>& actions);

    /** Submenu "Cor" do canal (07/12): as 8 cores da paleta, cada uma na própria cor, com a atual marcada, e a
        automática. Os ids vão de colourMenuBase; o último (base + colourMenuCount) é a automática. Público para o autoteste. */
    static constexpr int colourMenuBase = 70, colourMenuCount = 8;
    static juce::PopupMenu makeColourMenu (juce::Colour current);

private:
    struct Hit
    {
        enum class Kind { none, mute, arm, tape, output, step, notes, addButton, lengthBox, stepRuler } kind = Kind::none;
        int row = -1;
        int step = -1;
    };

    struct Row
    {
        juce::String id, name, output, outputName;
        juce::Colour colour;
        bool mute = false;
        bool cutItself = false;
        bool mono = false;
        bool oneShot = true;
        int chokeGroup = 0;       // grupo de corte (0 = nenhum)
        float swing = 0.0f;       // swing dos passos, em %
        bool isAudio = false;
        bool isPlugin = false;    // instrumento VST3
        bool isSynth = false;     // WHYNOT Synth
        bool isPiano = false;     // WHYNOT Piano
        int slices = 0;           // fatiador: quantas fatias (0 = o sample inteiro)
        juce::String pianoPreset;
        bool armed = false;       // gravação (3.5): as notas tocadas ao vivo entram neste canal
        bool frozen = false;      // a trilha do mixer por onde ele sai está congelada
        bool ownTrack = false;    // sai pela trilha que o mixer criou para ele (o padrão): a pílula fica cinza
        bool problem = false;
        juce::String problemText;
        std::vector<Step> steps;
        int grid = ticksPerStep;   // ticks de cada passo: 240 = 1/16, 160 = 1/16 tercina, 320 = 1/8 tercina (07/12)
        std::vector<Note> notes;   // do piano roll, no padrão atual

        bool operator== (const Row&) const = default;   // refresh repinta só as linhas que mudaram
    };

    void layoutRows();
    Hit hitTest (juce::Point<int>) const;
    juce::Rectangle<int> hoverArea (const Hit&) const;
    juce::Rectangle<int> rowBounds (int row) const;
    juce::Rectangle<int> muteBounds (int row) const;
    juce::Rectangle<int> armBounds (int row) const;
    juce::Rectangle<int> tapeBounds (int row) const;
    juce::Rectangle<int> outputBounds (int row) const;
    juce::Rectangle<int> stepBounds (int row, int step) const;   // o passo na grade da linha (a tercina cabe na mesma largura)
    juce::Rectangle<int> gridBounds (int row, int step) const;   // a casa de 1/16: régua, agulha e prévia das notas
    int stepsIn (int row) const;
    juce::Rectangle<int> notesBounds (int row) const;
    void paintNotesPreview (juce::Graphics&, int row);
    juce::Rectangle<int> addButtonBounds() const;
    juce::Rectangle<int> lengthBounds() const;
    juce::Rectangle<int> swingBounds() const;       // o knob do swing global e o texto ao lado
    juce::Rectangle<int> stepRulerBounds() const;   // a faixa dos números dos tempos: o clique marca o começo do play
    int stepAtX (int x) const;

    void setStep (int row, int step, bool on);
    void showTapeMenu (int row);
    void showStepMenu (int row, int step);   // Shift+botão direito num passo: chance, tom e pan (26/10)
public:
    /** Passos em tercina (07/12): o item "Grade dos passos" do menu do canal ("1/16", "1/16t" ou "1/8t"). */
    void setStepGrid (const juce::String& channel, const juce::String& grid);
    /** Preencher e girar passos (10/12): os itens do menu do canal. every = 2, 3, 4 ou 8; by = 1 (direita) ou -1. */
    void fillSteps (const juce::String& channel, int every);
    void shiftSteps (const juce::String& channel, int by);
    void rampSteps (const juce::String& channel, int from, int to);   // rampa de força (11/12): o item do menu do canal
    void transformSteps (const juce::String& channel, const juce::String& mode);   // espelhar ou inverter (11/12)
    static constexpr int fillChoices[] = { 2, 3, 4, 8 };
private:
    bool stepPanWorks (int row) const;        // o pan do passo só vale no sampler
    void showSamplerPanel (int row);
    void showOutputMenu (int row);
    void showLengthMenu();
    void chooseSamples (int row);
    void showAddMenu();
    void addSynth (const juce::String& preset = {});
    void addPluginChannel (const juce::String& pluginId);
    void addPiano();
    void chooseBeatToSlice();
    void chooseChannelMidi (const juce::String& channel);
    void slice (const juce::String& channel, const juce::var& how);
    void renameChannel (int row);

    AppController& app;
    std::vector<Row> rows;
    int numSteps = 16;
    int patternTicks = 16 * ticksPerStep;
    int playhead = -1;
    int startTicks = -1;          // o começo do play no PAT (-1 = SONG)
    float swing = 0.0f;           // o swing global, para o texto ao lado do knob
    juce::Slider swingKnob { juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::NoTextBox };
    juce::TextEditor filterBox;     // filtro de canais (11/12), no rodapé ao lado de "Adicionar canal"
    juce::String channelFilter;
    int totalChannels = 0;          // quantos canais o projeto tem (o rodapé diz "N de M" com o filtro)
    juce::Rectangle<int> filterBounds() const;
    bool swingDragging = false;
    int stepsLeft = 0, stepSize = 30;
    Hit hover;
    int selectedRow = -1;
    juce::String selectedChannel;
    juce::String selectionAtSlice;   // (revisão da #247) a seleção de quando o rack pediu o fatiar de fundo
    bool sliceAsked = false;

    // pintura de passos com arrasto
    int paintRow = -1, lastPaintedStep = -1;
    bool paintValue = true, painting = false;
    bool dragOver = false;
    bool recording = false;   // gravando agora: o armado fica vermelho

    std::unique_ptr<juce::FileChooser> chooser;

    static constexpr int headerHeight = theme::metric::toolbar, rowHeight = 40, footerHeight = 48;
    static constexpr int muteWidth = 28, armWidth = 20, tapeWidth = 150, outputWidth = 112;
    static constexpr int armLeft = 16 + muteWidth + 2, tapeLeft = armLeft + armWidth + 6;
};

} // namespace whynot
