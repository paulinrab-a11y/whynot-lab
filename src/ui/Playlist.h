#pragma once

#include <JuceHeader.h>

#include "AutomationLanes.h"
#include "BlockProperties.h"
#include "Controls.h"
#include "TimeGrid.h"
#include "TimelineFollow.h"
#include "../model/PlaylistEdit.h"
#include "../model/Project.h"

#include <map>
#include <optional>
#include <set>

namespace whynot
{

class AppController;

/** A grade da playlist: raias à esquerda, régua de compassos em cima, blocos de padrão
    e clipes de áudio no meio. Edição só pelos comandos playlist.*, um gesto por arrasto.
*/
class PlaylistGrid : public juce::Component,
                     public juce::FileDragAndDropTarget,
                     public juce::DragAndDropTarget,
                     public juce::TooltipClient,
                     private juce::ScrollBar::Listener,
                     private juce::ChangeListener
{
public:
    explicit PlaylistGrid (AppController&);
    ~PlaylistGrid() override;

    /** A thread das miniaturas, para o autoteste parar a grade com ela ocupada (leva 52). */
    juce::TimeSliceThread& thumbThreadForTest() noexcept   { return thumbCache.getTimeSliceThread(); }

    void refresh (const Project&);
    /** A entrada de gravação (no cabeçalho da raia armada) não está no projeto: o timer da janela pergunta aqui. */
    void checkRecordInput();
    /** Ticks fixos (1 = sem grade) ou timegrid::snapAuto, snapBeat e snapBar. */
    void setSnap (int setting);
    /** O encaixe agora, em ticks (na grade automática, depende do zoom). */
    int getSnapTicks() const;
    /** A divisão da grade automática no zoom de agora ("tempo", "1/4 passo"...). */
    juce::String getAutoGridName() const;
    /** Zoom na horizontal em volta de `anchorX` (Ctrl+rodinha, ou a rodinha em cima da régua). */
    void zoomBy (float notches, float anchorX);
    float getPxPerTick() const noexcept   { return pxPerTick; }
    double getScrollTicks() const noexcept   { return scrollTicks; }
    void setPlayhead (double ticks);   // < 0 = parado
    void setNeedle (int ticks);        // a agulha com o transporte parado, no SONG; < 0 = não mostra

    /** (leva 53) Um quadro da tela, chamado pelo MainComponent no VBlank com a playlist à vista: anda a rolagem e o zoom
        até o alvo, desliza o bloco arrastado e aplica o último movimento do mouse. Sem quadros chegando (autoteste,
        janela escondida) tudo vai direto ao alvo, como antes. */
    void animate (double dt);

    bool pressedForTest = false;   // o autoteste não tem mouse de verdade: a mão na grade ou numa barra de rolagem

    /** Leva 53: a memória das imagens dos blocos iguais. */
    size_t getPictureBytes() const noexcept   { return pictureBytes; }
    size_t pictureLimit = 64 * 1024 * 1024;   // na placa, e o JUCE guarda outro tanto na memória; passou disto, saem as dos blocos fora da vista, e o que ainda não couber sai nota por nota
    int getPicturesMade() const noexcept      { return picturesMade; }
    int widestPicture = 4096;   // px da tela: mais largo que isto desenha nota por nota (0 = sempre, para o autoteste comparar)
    // No zoom, a imagem de antes esticada até parar. No Mac em Retina, esticar custava 48 ms por quadro contra 32 ms das notas
    // direto (25/12); no Windows é o contrário, 9 contra 13 ms.
   #if JUCE_MAC
    bool stretchPictures = false;
   #else
    bool stretchPictures = true;
   #endif

    /** Seguir a reprodução: tocando, quando a agulha sai da vista a tela pula uma página (TimelineFollow.h).
        Rolar ou dar zoom desliga sozinho até tocar de novo ou ligar aqui; a escolha do usuário fica gravada. */
    bool isFollowing() const noexcept   { return follower.isOn(); }
    void setFollowing (bool on);
    std::function<void()> onFollowChanged;   // ligou ou desligou (pelo botão, pela tecla ou sozinho)
    juce::String getBrushName() const;

    /** Ferramentas, com as teclas do FL (pedido do usuário, 21/10): P desenhar, B pintar, C cortar,
        D apagar, E selecionar, T mudo, S slip (o conteúdo anda dentro do bloco), Y tocar daqui.
        Z zoom (playlist fatia 6): arrastar uma caixa dá zoom no trecho, o clique aproxima, o botão direito volta. */
    enum class Tool { draw, paint, slice, erase, select, mute, slip, play, zoom };
    void setTool (Tool);
    Tool getTool() const noexcept   { return tool; }
    std::function<void()> onToolChanged;

    /** Seleção de tempo (Ctrl+arrastar na régua): o intervalo do Ctrl+B e o trecho de exportar.
        Vazia = nenhuma. Duplo clique na régua ou Esc limpa. */
    juce::Range<int> getTimeSelection() const noexcept   { return timeSelection; }
    void setTimeSelection (juce::Range<int>);

    /** Voz na playlist (27/10). Ctrl+E: corta na agulha, ou nas bordas da seleção de tempo (só nos blocos
        selecionados, se houver). Ctrl+Delete: apaga o trecho selecionado e puxa o resto. Ctrl+Insert: abre um
        espaço do tamanho do trecho. Cada um é um passo de desfazer. */
    void cutAtNeedle();
    void removeTimeSelection();
    void insertTimeSelection();
    int needleTicks() const;

    /** A prévia do "tirar silêncio e respiração": os trechos (ticks) que sairiam do bloco, em vermelho. Vazio = nenhum. */
    void setSilencePreview (const juce::String& item, std::vector<juce::Range<int>> regions);
    /** Abre a ferramenta de silêncio do bloco (CallOutBox ao lado dele). */
    void showSilenceTool (const juce::String& item);

    /** Blocos selecionados (Ctrl+arrastar ou a ferramenta Selecionar faz a caixa; Shift soma). */
    const std::set<juce::String>& getSelection() const noexcept   { return selection; }
    void selectAll();

    /** "Consolidar num WAV" do menu do bloco `item` (fluidez, 24/12): o comp do grupo de takes, ou o bloco e os outros
        selecionados, viram um WAV numa thread (a tela não para); quando ele chega, o bloco novo fica selecionado. */
    void consolidate (const juce::String& item);

    /** Bloco por canal (16/11): o bloco de padrão que toca um canal só (PlaylistItem::channel). O menu do bloco de
        padrão (a setinha do cabeçalho; o botão direito na grade apaga) tem "Tocar só o canal" e "Separar por canal".
        Os dois valem para `item` e, se ele está na seleção, para os outros blocos de padrão selecionados, num passo
        de desfazer; o travado fica de fora. `channel` vazio = o bloco volta a tocar todos os canais. */
    void setBlockChannel (const juce::String& item, const juce::String& channel);
    /** Troca cada bloco por um para cada canal com conteúdo no padrão (playlist.splitByChannel). `item` vazio = os
        blocos selecionados (a ação "playlist.splitByChannel" do KeyMap). Os blocos novos ficam selecionados. */
    void splitByChannel (const juce::String& item);
    /** O nome que o bloco mostra no cabeçalho ("Padrão 1", "Kick · Padrão 1", o nome do canal de áudio). */
    juce::String blockName (const juce::String& item) const;

    /** Playlist fatia 6 (27/10 noite): o painel de propriedades do bloco de áudio (duplo clique, ou o menu dele). */
    void showProperties (const juce::String& item);

    /** Zoom (fatia 6). `zoomToRange` enquadra o trecho na largura da grade (com uma folga); `zoomBack` volta ao
        enquadramento de antes (sem histórico, a música inteira). Shift+Z: na seleção (o trecho, ou os blocos
        selecionados); Alt+Z: a música inteira. Cada um guarda o enquadramento de antes no histórico. */
    void zoomToRange (int from, int to);
    bool zoomToSelection();
    void zoomToSong();
    void zoomBack();
    /** O trecho de ticks que cabe na grade agora. */
    juce::Range<double> visibleTicks() const;

    /** Marcadores (fatia 6): Alt+→ e Alt+← pulam para o próximo e o anterior (pelo playlist.gotoMarker);
        Shift+clique num segundo marcador seleciona o trecho entre os dois (Ctrl+Shift+clique, o laço). */
    bool gotoMarker (bool next);
    bool selectBetweenMarkers (const juce::String& from, const juce::String& to, bool loop);
    /** Seleciona os blocos que tocam no trecho [from, to) (o trecho entre dois marcadores). */
    int selectBlocksIn (juce::Range<int>);

    /** false com o teclado-piano ligado (Ctrl+T): as letras tocam nota em vez de trocar a ferramenta. */
    static inline bool singleKeyShortcuts = true;

    std::function<void (const juce::String&, bool isError)> onStatus;
    std::function<void (const juce::String& pattern)> onOpenPattern;
    std::function<void()> onBrushChanged;
    std::function<void()> onGridChanged;   // a grade automática mudou de divisão (zoom ou compasso)
    std::function<void()> onViewChanged;   // rolou ou mudou o zoom: a automação embaixo acompanha

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    bool keyPressed (const juce::KeyPress&) override;
    /** Roda uma ação do KeyMap do contexto da playlist ("playlist.tool.draw", "playlist.duplicate"...). false se
        ela não se aplica agora (a tecla segue para a janela). `key` é a tecla que a disparou. */
    bool runShortcut (const juce::String& actionId, const juce::KeyPress& key);
    bool keyStateChanged (bool isKeyDown) override;
    void focusLost (FocusChangeType) override;
    juce::String getTooltip() override;

    /** "×1,50": o esticar de um bloco de áudio, como aparece no cabeçalho e na barra de status. */
    static juce::String stretchLabel (double stretch);

    /** Takes e comping (gravar voz, 21/10): o grupo aberto mostra uma sub-raia por take embaixo da raia.
        A pílula "3 takes" no cabeçalho do bloco abre e fecha. */
    void setGroupOpen (const juce::String& group, bool open);
    bool isGroupOpen (const juce::String& group) const   { return openGroups.count (group) != 0; }

    bool isInterestedInFileDrag (const juce::StringArray&) override;
    void fileDragEnter (const juce::StringArray&, int x, int y) override;
    void fileDragMove (const juce::StringArray&, int x, int y) override;
    void fileDragExit (const juce::StringArray&) override;
    void filesDropped (const juce::StringArray&, int x, int y) override;

    // som arrastado do navegador de sons ("sample:<caminho>"): vira clipe de áudio, como um arquivo do Explorer
    bool isInterestedInDragSource (const SourceDetails&) override;
    void itemDragEnter (const SourceDetails&) override;
    void itemDragMove (const SourceDetails&) override;
    void itemDragExit (const SourceDetails&) override;
    void itemDropped (const SourceDetails&) override;

private:
    // stretchEnd e stretchStart: segurar A e arrastar a borda direita ou esquerda de um áudio estica no tempo
    enum class Drag { none, move, resize, trimStart, erase, moveMany, select, slice, mute, slip, paint, timeSelect,
                      stretchEnd, stretchStart, fadeIn, fadeOut, gain, marker, zoomBox, curvePoint };

    /** Miniatura de um padrão: posição em ticks e faixa vertical (0..1) de cada nota ou passo. */
    struct Mark
    {
        int start, length;
        float y, h;
        bool operator== (const Mark&) const = default;
    };
    // o miolo de um bloco já desenhado, com o que obriga a refazer: tamanho, escala do monitor e cores do tema
    struct Picture
    {
        juce::Image image;
        juce::Point<float> size;
        float scale = 0.0f;
        juce::Colour ink, seam;

        size_t bytes() const   { return (size_t) image.getWidth() * (size_t) image.getHeight() * 4; }
    };
    static constexpr int picturesPerPaint = 8;   // cada uma custa ~0,3 ms: 360 de uma vez travavam a tela
    int picturesMade = 0, picturesLeft = 0;
    bool picturesPending = false;                 // faltou refazer: o quadro seguinte continua
    size_t pictureBytes = 0;   // de todas as imagens guardadas
    bool hiddenDropped = false;                   // uma vez por pintura basta
    float pictureScale = 1.0f;                    // da pintura em curso: a escala do monitor e onde a grade está na janela
    juce::Point<float> pictureWindow;
    void dropHiddenPictures();
    struct Preview
    {
        int lengthTicks = ticksPerBar4;
        std::vector<Mark> marks;
        std::map<std::pair<int, int>, std::map<std::pair<int, int>, Picture>> pictures;   // por corte e duração do bloco, e dentro por fase (PictureSpot)
    };

    struct Block
    {
        PlaylistItem item;
        juce::String name;
        bool audio = false;
        int trackIndex = 0;
        bool takeRow = false;   // o pedaço de um take na sub-raia dele (o grupo está aberto); senão, no comp ou sozinho
        bool single = false;    // bloco por canal (16/11): toca um canal só; a pílula do cabeçalho leva a cor dele
        juce::Colour stripe;
        float slideX = 0.0f, slideY = 0.0f, slideW = 0.0f;   // leva 53: quanto falta (px) para o desenho chegar no lugar novo
    };

    /** Onde o miolo do bloco cai na tela: o pixel inteiro em que a imagem começa e a fase, quanto o miolo começa depois
        dele, em 1/64 de pixel. As notas saem só da fase e do tamanho: mesma fase, mesma imagem, pixel por pixel. */
    struct PictureSpot { juce::Point<float> origin, size; std::pair<int, int> phase; };
    static juce::Rectangle<float> noteArea (juce::Rectangle<float> block, float headH)   { return block.withTrimmedTop (headH).reduced (3.0f, 3.0f); }
    PictureSpot pictureSpot (juce::Rectangle<float> notes) const;

    struct Thumb
    {
        juce::File file;
        double seconds = 0.0;
        bool missing = false;   // visto uma vez ao abrir: perguntar ao disco no paint travava com o arquivo na rede
        std::unique_ptr<juce::AudioThumbnail> thumbnail;
    };

    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    void scrollBarMoved (juce::ScrollBar*, double) override;
    void updateScrollBars();
    void takeScrollBars();
    void clampScroll();
    void notifyViewChanged();
    void followPlayhead (bool started);

    // leva 53: a vista desliza até o alvo em vez de pular (rodinha, zoom, pular página, enquadrar)
    struct Goal { double scroll = 0.0, y = 0.0; float px = 0.0f; };
    Goal goal;
    bool gliding = false, followGlide = false;   // followGlide: quem pediu foi o seguir a agulha, não a pessoa
    double lastFrameMs = -1.0;
    bool animated() const;
    Goal view() const noexcept   { return gliding ? goal : Goal { scrollTicks, scrollY, pxPerTick }; }   // onde a vista vai parar
    Goal clamped (Goal) const;
    void glideTo (Goal);
    void viewMoved();
    void repaintView();                          // a grade e a régua; o cabeçalho das raias só se a rolagem vertical mudou
    double headerScrollY = -1.0;                 // a rolagem vertical com que o cabeçalho foi pintado
    void repaintSpan (int from, int to);         // só as colunas entre dois ticks, com a régua
    void repaintRange (juce::Range<int> before, juce::Range<int> after);
    void moveRubberBand (juce::Point<float>);

    // leva 53: arrastar mexe só no desenho; o comando (que refaz o grafo do motor) roda ao soltar ou ao parar o mouse
    struct Shown { PlaylistItem item; int track; };
    std::optional<juce::MouseEvent> dragEvent;
    std::map<juce::String, Shown> dragShown;
    bool dragWaiting = false, committing = false, sliding = false;
    double dragRest = 0.0;
    void applyDrag (const juce::MouseEvent&);
    bool showDragged (const PlaylistItem&, int start, int track, int length);
    void fitToLength (PlaylistItem&) const;   // o que o modelo encolhe junto com o bloco: a prévia não pula ao soltar
    static void showOn (Block&, const Shown&);
    void slideDragged();   // leva os blocos ao lugar do dragShown, deslizando de onde o desenho está
    void commitDrag();
    void settleDrag();     // antes de a vista mudar (a posição do mouse só vale na vista em que ele estava), de uma tecla e de comando de fora
    std::vector<PlaylistItem> heldItems;   // os blocos na mão, como o modelo os tinha depois do último passo do gesto
    std::vector<PlaylistItem> itemsInHand() const;
    bool lostGrip();       // outro comando mudou ou apagou um bloco na mão, ou o projeto trocou: larga, em vez de pôr por cima a posição de antes
    bool projectSwapped() const;   // o projeto foi trocado com o gesto aberto (abrir fecha o gesto no histórico)

    // o mesmo para os gestos de um bloco só (aparar, deslizar o conteúdo, esticar, fades, ganho, pontos) e o marcador
    struct DragCommand
    {
        juce::String id;
        juce::var params;
        PlaylistItem item;       // como o bloco aparece até o comando rodar
        juce::String marker {};  // ou o marcador, e onde
        int at = 0;
    };
    std::optional<DragCommand> dragCommand;
    void runOnRest (DragCommand);   // mostra agora; o comando roda ao soltar ou ao parar o mouse
    void showDragCommand();

    // leva 53: nomes já medidos e montados (montar o texto era a maior parte do quadro no zoom)
    struct Label { juce::GlyphArrangement glyphs; float width = 0.0f; };
    std::map<juce::String, Label> blockLabels, barLabels;
    const Label& labelFor (std::map<juce::String, Label>&, const juce::String&, const juce::Font&);
    std::vector<juce::String> laneSilences;   // o laneSilence de cada raia, uma vez por paint

    juce::Rectangle<int> gridArea() const;
    juce::Rectangle<int> headerArea() const;
    juce::Rectangle<int> rulerArea() const;
    float tickToX (double tick) const;
    double xToTick (float x) const;
    float trackToY (int index) const;
    int yToTrack (float y) const;
    juce::Rectangle<float> blockBounds (const Block&) const;
    timegrid::Meter meter() const noexcept   { return { stepsPerBeat, stepsPerBar }; }
    void notifyGridChange();
    int snapDown (double tick) const;
    int snapNearest (double tick) const;
    int contentTicks() const;
    double ticksToSeconds (double ticks) const;
    int offsetTicks (const PlaylistItem&) const;   // o corte do áudio na grade, no BPM atual
    int trackIndexOf (const juce::String& id) const;

    const Block* blockAt (juce::Point<float>, Drag& part) const;
    const Block* findBlock (const juce::String& id) const;
    bool stretchHeld() const;          // A segurado: a borda do áudio estica em vez de aparar
    void updateCursor();
    juce::Rectangle<float> menuButtonBounds (const Block&) const;   // a setinha do menu no cabeçalho do bloco
    void showBlockMenu (const juce::String& id);
    void showPatternMenu (const juce::String& id);                  // o menu do bloco de padrão (bloco por canal, 16/11)
    std::vector<PlaylistItem> patternTargets (const juce::String& id) const;   // o bloco e os de padrão selecionados com ele
    bool placeBrush (juce::Point<float>);
    void eraseAt (juce::Point<float>);
    void startDrag (const PlaylistItem&, Drag);
    void beginEdit (const juce::String&);
    void endEdit();
    void renameTrack (int index);
    void showLaneMenu (int index);   // botão direito no cabeçalho da raia: mudo, solo, cor, ordem e gravar nela

    // organizar a playlist (bloco 4, 23/10): o ponto do mudo no cabeçalho (clique = mudo, Ctrl+clique = solo)
    juce::Rectangle<float> laneLed (int index) const;
    void showFolderMenu (juce::PopupMenu&, const PlaylistTrack&);   // pastas (04/12): os itens 30 a 39 e 400+ do menu da raia
    void toggleLane (int index, bool solo);
    void laneMenuChoice (const juce::String& laneId, int index, int choice);
    juce::String laneSilence (const juce::String& laneId) const;   // "raia muda", "fora do solo" ou vazio (toca)

    // edição de vários blocos (um gesto, um passo de desfazer)
    std::vector<PlaylistItem> selectedItems() const;
    juce::String addCopy (const PlaylistItem&, int start, int trackIndex);
    void deleteSelection();
    void copySelection();
    void paste();
    void duplicateSelection();
    void moveSelectionBy (int deltaTicks, int deltaTracks);
    void sliceAt (juce::Point<float>);
    const PlaylistItem* modelItem (const juce::String& id) const;
    Preview buildPreview (const Project&, const Pattern&, const juce::String& onlyChannel = {}) const;

    void paintBlock (juce::Graphics&, const Block&, juce::Rectangle<float> clip);
    void paintTakePiece (juce::Graphics&, const Block&, juce::Rectangle<float> clip);

    // takes e comping: as sub-raias dos grupos abertos empurram as raias de baixo
    void layoutRows();
    int subRowHeight() const noexcept   { return juce::jmax (28, trackHeight * 6 / 10); }
    float laneSpan (int index) const;
    double contentHeight() const;
    juce::Rectangle<float> pillBounds (const Block&) const;

    // edição do clipe (gravar voz, fatia 4): as alças de fade nos cantos de cima e a de ganho embaixo, no meio
    struct Handles { juce::Rectangle<float> fadeIn, fadeOut, gain; };
    Handles handlesOf (const Block&) const;

    /** Curva de ganho no bloco (10/12): o mouse perto da linha laranja. index = o ponto debaixo dele (-1 = só a
        linha); ms e db = onde o mouse está, na escala do bloco. */
    bool gainCurveAt (const Block&, juce::Point<float>, int& index, int& ms, float& db) const;
    void setGainCurve (const juce::String& item, const std::vector<CurvePoint>&);
    int curvePoint = -1;   // o ponto da curva que o arrasto move

    // punch (3.5): a faixa vermelha na régua, onde a gravação vale
    enum class PunchEdge { none, in, out };
    PunchEdge punchEdgeAt (juce::Point<float>) const;
    void showRulerMenu (double tick);
    juce::String positionName (int tick) const;

    // marcadores na régua (bloco 1, 22/10): intro, verso, refrão. Clique pula a agulha, duplo clique seleciona
    // o trecho até o próximo, arrastar move, botão direito renomeia ou apaga.
    juce::Rectangle<float> markerBounds (const Marker&) const;
    const Marker* markerAt (juce::Point<float>) const;
    void showMarkerMenu (const Marker&);
    void renameMarker (const juce::String& id, const juce::String& current);
    void selectMarkerRange (const juce::String& id);
    void addMarkerMenu (juce::PopupMenu&, int at);
    juce::String anchorMarker;             // o último marcador clicado: o Shift+clique no outro faz o trecho entre os dois

    // playlist fatia 6: o painel aberto, a trava e o histórico do zoom
    juce::Component::SafePointer<BlockProperties> properties;
    bool isLocked (const juce::String& id) const;
    bool lockedFrom (int tick) const;   // algum travado passa por `tick` ou vem depois (o ripple mexeria nele)
    void lockedNotice();
    struct View { double scrollTicks; float pxPerTick; };
    std::vector<View> zoomHistory;
    void pushZoom();
    void applyView (double scroll, float px);

    AppController& app;
    std::vector<PlaylistTrack> tracks;
    std::vector<Block> blocks;
    std::map<juce::String, Preview> previews;   // por padrão; o bloco de um canal só tem a dele (previewKeyOf)
    static juce::String previewKeyOf (const PlaylistItem& i)   { return i.channel.isEmpty() ? i.ref : i.ref + "\n" + i.channel; }
    juce::AudioThumbnailCache thumbCache { 32 };
    std::map<juce::String, Thumb> thumbs;   // por canal de áudio, e "f:" + o arquivo próprio de um bloco (fatia 6)
    static juce::String thumbKeyOf (const PlaylistItem& i)   { return i.file.isNotEmpty() ? "f:" + i.file : i.ref; }

    juce::String brushKind { "pattern" }, brushRef, brushName, currentPattern;
    juce::String brushFile;                  // o arquivo próprio do bloco que virou pincel (o consolidado, fatia 6)
    juce::String brushChannel;               // o canal do bloco de padrão que virou pincel (bloco por canal, 16/11)
    juce::String selectedItem;               // o último bloco clicado (o pincel sai dele)
    std::set<juce::String> selection, selectionBefore;
    std::vector<PlaylistItem> originals;     // os blocos no começo de um arrasto de vários
    Tool tool = Tool::draw;
    juce::Rectangle<float> rubberBand;
    juce::Range<int> timeSelection;
    // o projeto da última pintura (fluidez, 25/12): trocar só o padrão atual não muda nada da grade, só a barra
    std::optional<Project> drawnFrom;
    std::pair<int, bool> drawnInput { -1, false };   // a entrada de gravação que o cabeçalho da raia armada mostra
    std::pair<int, bool> recordInput() const;
    int timeAnchor = 0;
    bool muteTarget = false;
    int sliceTick = 0;
    std::set<juce::String> slicedTracks;     // cada raia corta uma vez por arrasto da tesoura
    int paintTrack = 0, paintNext = 0;       // o pincel: a raia e onde entra o próximo bloco
    static inline std::vector<PlaylistItem> clipboard;   // Ctrl+C/Ctrl+V (posições relativas)
    double bpm = 140.0;
    int stepsPerBar = 16, stepsPerBeat = 4;

    double scrollTicks = 0.0, scrollY = 0.0;
    float pxPerTick = 96.0f / (float) ticksPerBar4;
    int trackHeight = 54;
    int snapSetting = timegrid::snapAuto;
    juce::String lastAutoName;             // para avisar só quando a grade automática muda

    // de 6 px por compasso a 2 px por tick (1/16 de passo com 30 px)
    static constexpr float minPxPerTick = 6.0f / (float) ticksPerBar4, maxPxPerTick = 2.0f;
    static constexpr timegrid::Spacing spacing { 16.0f, 16.0f };

    Drag drag = Drag::none;
    bool editing = false;
    std::function<void()> beforeAnythingElse;   // o CommandRegistry::beforeAnything que estava lá, guardado durante o gesto
    juce::Point<float> dragStart;
    PlaylistItem original;
    int lastStart = -1, lastTrack = -1, lastLength = -1;
    juce::Point<float> hoverPos { -1.0f, -1.0f };
    bool stretchKey = false;               // o A chegou pelo keyPressed e ainda não foi solto
    juce::MouseCursor stretchCursor;       // as setas da borda com um relógio: esticar no tempo
    bool dragOver = false;
    juce::Point<int> dropPos;

    double playhead = -1.0;
    int needle = -1;                       // a agulha parada (o play do SONG começa aqui)

    std::map<juce::String, playlistedit::Crossfade> crossfades;   // voz na playlist: o crossfade automático por bloco
    juce::String silenceItem;                      // voz na playlist: o bloco com a prévia do silêncio
    std::vector<juce::Range<int>> silenceRegions;
    void addVoiceMenu (juce::PopupMenu&, const PlaylistItem&);
    std::set<juce::String> openGroups;     // grupos de takes abertos (estado da tela)
    std::map<juce::String, int> groupTakes;            // quantos takes cada grupo tem
    std::map<juce::String, juce::String> groupPill;    // o pedaço do comp que leva a pílula "3 takes"
    std::vector<float> laneTops;           // o topo de cada raia, sem a rolagem, com as sub-raias das de cima
    std::vector<int> laneSubRows;          // quantas sub-raias cada raia mostra
    // pastas (04/12): por raia, se ela some (uma pasta acima está recolhida), quantas pastas tem acima e se é pasta
    std::vector<char> laneHidden, laneIsFolder;
    std::vector<int> laneDepth;
    bool hiddenLane (int index) const   { return juce::isPositiveAndBelow (index, (int) laneHidden.size()) && laneHidden[(size_t) index] != 0; }
    juce::Rectangle<float> laneFold (int index) const;   // a seta da pasta, depois do número da raia
    juce::StringArray liveItems;

    bool punchOn = false;
    int punchIn = 0, punchOut = 0;
    PunchEdge punchDrag = PunchEdge::none;
    int dragIn = 0, dragOut = 0;           // o punch enquanto as pontas são arrastadas
    std::vector<Marker> markers;           // os do projeto, ordenados
    juce::String dragMarker;               // o marcador que está sendo arrastado
    follow::Follower follower;             // seguir a reprodução (ligado por padrão)
    double notifiedScroll = -1.0;          // o enquadramento que a automação já recebeu
    float notifiedZoom = -1.0f;
    juce::ScrollBar hScroll { false }, vScroll { true };
    bool updatingScrollBars = false;

    static constexpr int headerWidth = 150, rulerHeight = 28, scrollSize = 12;
};

/** Voz na playlist (27/10): tirar o silêncio e a respiração de um clipe. O limiar e o tamanho mínimo mudam a
    prévia na hora (os trechos em vermelho no bloco); Tirar apaga os trechos (ou abaixa, com a opção), um passo de desfazer. */
class SilenceTool : public juce::Component
{
public:
    SilenceTool (AppController&, PlaylistGrid&, const juce::String& item);
    ~SilenceTool() override;

    void resized() override;
    void paint (juce::Graphics&) override;

    /** Roda o audio.removeSilence com o que está na tela. Devolve se deu certo; `message` diz o que fez ou o erro. */
    bool apply (juce::String& message);
    void setThreshold (double db)   { threshold.setValue (db, juce::sendNotificationSync); }
    int regionCount() const noexcept   { return regions; }
    double previewSeconds() const noexcept   { return seconds; }

    std::function<void (bool ok, const juce::String& message)> onDone;

private:
    void updatePreview();

    AppController& app;
    juce::Component::SafePointer<PlaylistGrid> grid;
    juce::String item;
    juce::Label title, summary;
    juce::Slider threshold { juce::Slider::LinearHorizontal, juce::Slider::TextBoxRight };
    juce::Slider minimum { juce::Slider::LinearHorizontal, juce::Slider::TextBoxRight };
    juce::Label thresholdLabel, minimumLabel;
    juce::ToggleButton lower { "Abaixar 15 dB em vez de apagar" };
    juce::TextButton cancel { "Cancelar" }, remove { "Tirar" };
    int regions = 0;
    double seconds = 0.0;
};

/** Playlist com a barra de cima: grade de encaixe, o que o clique coloca e o modo de tocar. */
class Playlist : public juce::Component
{
public:
    explicit Playlist (AppController&);

    void refresh (const Project&);
    void checkRecordInput()   { grid.checkRecordInput(); }
    void setPlayhead (double ticks)   { grid.setPlayhead (ticks); lanes.setPlayhead (ticks); }
    void setNeedle (int ticks)        { grid.setNeedle (ticks); }
    void animate (double dt)          { grid.animate (dt); }

    std::function<void (const juce::String&, bool isError)> onStatus;
    std::function<void (const juce::String& pattern)> onOpenPattern;

    void paint (juce::Graphics&) override;
    void resized() override;

    /** O seletor de arranjos (08/12), para o autoteste. */
    juce::ComboBox& getArrangementBox() noexcept   { return arrangementBox; }

private:
    void updateSnapLabel();
    void fillArrangements (const Project&);
    void askArrangementName();

    AppController& app;
    juce::ComboBox snapBox;
    juce::ComboBox arrangementBox;   // arranjos alternativos (08/12): trocar, novo, duplicar, renomear, apagar
    juce::String arrangementsShown;  // os nomes e o ativo à vista: a lista só se refaz quando muda
    std::unique_ptr<juce::AlertWindow> renameDialog;
    SegmentedControl toolSwitch;   // P B C D E T S Y
    IconButton songButton { "Tocar a playlist", Icon::play, "Tocar a playlist (SONG)", IconButton::Style::filled };
    IconButton voiceButton { "Gravar voz", Icon::record, "Gravar voz" };   // arma a trilha Voz, conta e grava (fatia 8)
    IconButton followButton { "Seguir", Icon::chevronRight, "Seguir" };    // a tela anda com a agulha
    PlaylistGrid grid;
    AutomationLanes lanes;
    bool songMode = false;

    static constexpr int toolbarHeight = theme::metric::toolbar;
};

} // namespace whynot
