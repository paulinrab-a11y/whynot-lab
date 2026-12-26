#include "Playlist.h"
#include "Fluid.h"
#include "Icons.h"
#include "NoteTuneEditor.h"
#include "SampleBrowser.h"
#include "StemsUi.h"
#include "Theme.h"
#include "../app/AppController.h"
#include "../automation/AutomationTarget.h"
#include "../common/StopThread.h"

#include <array>
#include <limits>
#include <tuple>
#include <utility>

namespace whynot
{

namespace
{
    // As cores das raias (bloco 4, 23/10): etiquetas para achar a voz, a bateria, o 808. Uma faixa fina na beira do
    // cabeçalho, nada no bloco (o laranja continua só no que toca).
    struct LaneColour { const char* name; const char* hex; };

    constexpr LaneColour laneColours[] { { "Vermelho", "#E0604F" }, { "Laranja", "#E8915A" }, { "Amarelo", "#D9B44A" },
                                         { "Verde", "#6FBF73" }, { "Ciano", "#4FB3BF" }, { "Azul", "#5B8DEF" },
                                         { "Roxo", "#9B7BE0" }, { "Rosa", "#D46FA8" } };

    // Bloco estreito com takes (pedido do Design, 22/10): sem lugar para um nome legível ao lado da pílula "N takes",
    // o nome e a setinha do menu somem e fica só a pílula. O menu volta com o zoom, como em todo bloco estreito.
    bool onlyPill (juce::Rectangle<float> block, juce::Rectangle<float> pill)
    {
        return ! pill.isEmpty() && pill.getX() - 4.0f - (block.getX() + 25.0f) < 40.0f;
    }

    /** Um item de menu com ação. O JUCE só dispara item com id (o 0 quer dizer "nada escolhido"). */
    void addAction (juce::PopupMenu& menu, int id, const juce::String& text, std::function<void()> action)
    {
        juce::PopupMenu::Item item (text);
        item.itemID = id;
        item.action = std::move (action);
        menu.addItem (std::move (item));
    }

    juce::var args (std::initializer_list<std::pair<const char*, juce::var>> kv)
    {
        auto o = new juce::DynamicObject();
        for (auto& [k, v] : kv) o->setProperty (k, v);
        return juce::var (o);
    }

    bool isAudioFile (const juce::String& path)
    {
        return juce::File (path).hasFileExtension ("wav;aif;aiff;flac;ogg;mp3");
    }

    struct SnapOption { const char* name; int ticks; };

    // A primeira é a automática (o nome dela mostra a divisão do zoom de agora), e a lista abre nela.
    // O id de cada item é a posição aqui + 1; o título das tercinas e as separações não contam.
    const SnapOption snapOptions[] = {
        { "Auto", timegrid::snapAuto },
        { "Grade: compasso", timegrid::snapBar },
        { "Grade: tempo", timegrid::snapBeat },
        { "Grade: passo", ticksPerStep },
        { "Grade: 1/2 passo", ticksPerStep / 2 },
        { "Grade: 1/4 passo", ticksPerStep / 4 },
        { "Grade: 1/3 tempo", ticksPerBeat / 3 },
        { "Grade: 1/6 tempo", ticksPerBeat / 6 },
        { "Grade: 1/3 passo", ticksPerStep / 3 },
        { "Sem grade", 1 },
    };

    constexpr int barOption = 1, firstTripletOption = 6, noGridOption = 9;

    /** O cursor de esticar (segurar A na borda do áudio): as setas da borda com um relógio em cima,
        para não confundir com o de aparar. Contorno escuro para aparecer em qualquer fundo. */
    juce::MouseCursor makeStretchCursor()
    {
        juce::Image image (juce::Image::ARGB, 32, 32, true);
        juce::Graphics g (image);

        juce::Path line, heads;
        line.startNewSubPath (6.0f, 23.0f);
        line.lineTo (26.0f, 23.0f);
        heads.addTriangle (1.0f, 23.0f, 8.0f, 18.0f, 8.0f, 28.0f);
        heads.addTriangle (31.0f, 23.0f, 24.0f, 18.0f, 24.0f, 28.0f);

        g.setColour (theme::colour::background);
        g.strokePath (line, juce::PathStrokeType (4.0f));
        g.strokePath (heads, juce::PathStrokeType (2.5f, juce::PathStrokeType::mitered));
        g.fillEllipse (8.0f, 0.0f, 16.0f, 16.0f);

        g.setColour (theme::colour::text);
        g.strokePath (line, juce::PathStrokeType (1.6f));
        g.fillPath (heads);
        icons::draw (g, Icon::timer, { 9.5f, 1.5f, 13.0f, 13.0f }, theme::colour::text);

        return juce::MouseCursor (image, 16, 23);
    }
}

juce::String PlaylistGrid::stretchLabel (double stretch)
{
    return "×"_t + juce::String (stretch, 2).replaceCharacter ('.', ',');
}

//==============================================================================
PlaylistGrid::PlaylistGrid (AppController& a) : app (a), stretchCursor (makeStretchCursor())
{
    follower.setOn (timegrid::loadViewFlag ("playlistFollow", true));

    // (fluidez, 24/12) o consolidar em segundo plano: o bloco novo fica selecionado quando chega
    app.addBackgroundListener ([safe = juce::Component::SafePointer<PlaylistGrid> (this)] (const juce::String& command, const juce::var& value)
    {
        if (safe != nullptr && command == "audio.consolidate" && value["item"].toString().isNotEmpty())
        {
            safe->selection = { value["item"].toString() };
            safe->repaint();
        }
    });

    // pinta o fundo inteiro: opaco, a agulha repinta só a grade (sem a tela de trás), fluidez 21/10
    setOpaque (true);
    setWantsKeyboardFocus (true);
    setRepaintsOnMouseActivity (false);

    for (auto* bar : { &hScroll, &vScroll })
    {
        bar->setAutoHide (false);
        bar->setWantsKeyboardFocus (false);
        bar->addListener (this);
        addAndMakeVisible (bar);
    }
}

PlaylistGrid::~PlaylistGrid()
{
    // o último ajuste ainda esperava o mouse parar; quem escuta a grade pode já ter saído
    onStatus = nullptr;
    onBrushChanged = onGridChanged = onViewChanged = onFollowChanged = onToolChanged = nullptr;
    settleDrag();
    endEdit();
    hScroll.removeListener (this);
    vScroll.removeListener (this);

    for (auto& [id, t] : thumbs)
        if (t.thumbnail != nullptr)
            t.thumbnail->removeChangeListener (this);

    // O ~AudioThumbnailCache para a thread dele com stopThread (2000), que mata a thread quando o prazo acaba. Com a
    // máquina cheia, a thread de prioridade baixa passa do prazo, e uma thread morta no loader trava o app (leva 52).
    whynot::stopThreadWithoutKilling (thumbCache.getTimeSliceThread(), 5000);
}

void PlaylistGrid::refresh (const Project& p)
{
    // o que a grade desenha vem do projeto e destes campos; trocar só o padrão atual (o pincel, que vai na barra)
    // não muda nada disso. Na dúvida repinta: um arraste em curso, ou qualquer outra diferença
    bool sameDrawing = false;

    if (drawnFrom.has_value() && drag == Drag::none)
    {
        const auto keep = drawnFrom->currentPattern;
        drawnFrom->currentPattern = p.currentPattern;
        sameDrawing = *drawnFrom == p;
        drawnFrom->currentPattern = keep;
    }

    // a entrada de gravação (cabeçalho da raia armada) muda fora do projeto: compara com a da última pintura
    sameDrawing = sameDrawing && recordInput() == drawnInput;

    // o nome do pincel só aparece na grade vazia (o convite "Clique na grade para colocar..."); com blocos ele vai só na barra
    const auto drawnState = [this] { return std::make_tuple (timeSelection, blocks.empty() ? brushName : juce::String(), selectedItem, selection,
                                                             openGroups, scrollY, scrollTicks); };
    const auto before = drawnState();
    bpm = p.bpm;
    punchOn = p.punchOn;
    punchIn = p.punchIn;
    punchOut = p.punchOut;
    markers = p.markers;
    stepsPerBeat = juce::jmax (1, 16 / juce::jmax (1, p.timeSigDen));
    stepsPerBar = stepsPerBeat * juce::jmax (1, p.timeSigNum);
    notifyGridChange();   // a fórmula de compasso muda o nome da grade automática
    tracks = p.playlistTracks;

    // pastas (04/12): o que cada raia é na árvore, uma vez por mudança do projeto
    laneHidden.assign (tracks.size(), 0);
    laneIsFolder.assign (tracks.size(), 0);
    laneDepth.assign (tracks.size(), 0);
    juce::StringArray hiddenIds;

    for (size_t i = 0; i < tracks.size(); ++i)
    {
        laneHidden[i] = p.laneHidden (tracks[i].id) ? 1 : 0;
        laneIsFolder[i] = p.laneIsFolder (tracks[i].id) ? 1 : 0;
        laneDepth[i] = (int) p.laneFolders (tracks[i].id).size();

        if (laneHidden[i] != 0)
            hiddenIds.add (tracks[i].id);
    }

    // voz na playlist (27/10): o crossfade automático de cada áudio sobreposto, para desenhar como o motor toca
    // (todos de uma vez: um a um era O(n²) com a voz picotada, a cada passo de um arraste)
    crossfades.clear();
    const auto allCrossfades = playlistedit::autoCrossfades (p);

    for (size_t k = 0; k < p.playlistItems.size(); ++k)
        if (const auto& x = allCrossfades[k]; x.in > 0.0 || x.out > 0.0)
            crossfades[p.playlistItems[k].id] = x;

    // projeto novo ou aberto: o app zerou a seleção de tempo (ela é o loop e o começo do play no SONG); um comando
    // (o trecho entre marcadores, fatia 6) pode ter posto outra
    if (drag != Drag::timeSelect)
        timeSelection = app.getTimeSelection();

    if (properties != nullptr)
        properties->refresh (p);   // o painel de propriedades acompanha (o desfazer com ele aberto)

    // O pincel acompanha o padrão escolhido no transporte, como no FL.
    if (currentPattern != p.currentPattern)
    {
        currentPattern = p.currentPattern;
        brushKind = "pattern";
        brushRef = currentPattern;
        brushFile = {};
        brushChannel = {};
    }

    const bool brushOk = brushKind == "audio" ? (p.findChannel (brushRef) != nullptr && p.findChannel (brushRef)->isAudio())
                                              : p.findPattern (brushRef) != nullptr;
    if (! brushOk)
    {
        brushKind = "pattern";
        brushRef = p.currentPattern;
        brushFile = {};
        brushChannel = {};
    }

    // bloco por canal (16/11): o pincel de um bloco de um canal só carimba o mesmo canal, enquanto o canal existir
    const auto* brushOnly = brushKind == "pattern" && brushChannel.isNotEmpty() ? p.findChannel (brushChannel) : nullptr;

    if (brushOnly == nullptr || brushOnly->isAudio())
    {
        brushChannel = {};
        brushOnly = nullptr;
    }

    if (brushKind == "audio")
        brushName = p.findChannel (brushRef)->name;
    else if (auto* pat = p.findPattern (brushRef))
        brushName = brushOnly != nullptr ? brushOnly->name + " · "_t + pat->name : pat->name;

    // o padrão que não mudou leva as imagens prontas: mudo, nome e cada passo de um arraste refaziam todas
    const auto oldPreviews = std::exchange (previews, {});
    pictureBytes = 0;
    auto addPreview = [&] (const juce::String& key, Preview made)
    {
        if (const auto it = oldPreviews.find (key); it != oldPreviews.end() && it->second.lengthTicks == made.lengthTicks && it->second.marks == made.marks)
            made.pictures = it->second.pictures;

        for (auto& [cut, phases] : made.pictures)
            for (auto& [phase, picture] : phases)
                pictureBytes += picture.bytes();

        previews[key] = std::move (made);
    };

    for (auto& pat : p.patterns)
        addPreview (pat.id, buildPreview (p, pat));

    // miniaturas de onda dos canais de áudio (carregam em segundo plano); um bloco com arquivo próprio (o consolidado,
    // fatia 6) tem a dele, pela chave "f:" + o caminho
    std::set<juce::String> ownFiles;

    for (auto& i : p.playlistItems)
        if (i.kind == "audio" && i.file.isNotEmpty())
            ownFiles.insert (i.file);

    for (auto it = thumbs.begin(); it != thumbs.end();)
    {
        const bool own = it->first.startsWith ("f:");
        auto* ch = own ? nullptr : p.findChannel (it->first);

        if (own ? (ownFiles.count (it->first.substring (2)) == 0 || app.getModel().resolveSample (it->first.substring (2)) != it->second.file)
                : (ch == nullptr || ! ch->isAudio() || app.getModel().resolveSample (ch->samplePath) != it->second.file))
        {
            if (it->second.thumbnail != nullptr)
                it->second.thumbnail->removeChangeListener (this);

            it = thumbs.erase (it);
        }
        else
        {
            ++it;
        }
    }

    auto addThumb = [this] (const juce::String& key, const juce::File& file)
    {
        if (thumbs.count (key) != 0)
            return;

        Thumb t;
        t.file = file;
        t.seconds = app.fileDurationSeconds (t.file);
        t.thumbnail = std::make_unique<juce::AudioThumbnail> (512, app.getEngine().getAudioFileFormatManager().readFormatManager, thumbCache);

        t.missing = ! t.file.existsAsFile();

        if (! t.missing)
            t.thumbnail->setSource (new juce::FileInputSource (t.file));

        t.thumbnail->addChangeListener (this);
        thumbs[key] = std::move (t);
    };

    for (auto& ch : p.channels)
        if (ch.isAudio())
            addThumb (ch.id, app.getModel().resolveSample (ch.samplePath));

    for (auto& f : ownFiles)
        addThumb ("f:" + f, app.getModel().resolveSample (f));

    std::map<juce::String, std::array<float, 3>> slides;

    if (sliding)
        for (auto& b : blocks)
            if (b.slideX != 0.0f || b.slideY != 0.0f || b.slideW != 0.0f)
                slides[b.item.id] = { b.slideX, b.slideY, b.slideW };

    blocks.clear();
    groupTakes.clear();
    groupPill.clear();
    std::vector<Block> takePieces;

    for (auto& item : p.playlistItems)
    {
        if (hiddenIds.contains (item.track))   // dentro de uma pasta recolhida: toca, mas não aparece
            continue;

        Block b;
        b.item = item;
        b.audio = item.kind == "audio";
        b.trackIndex = juce::jmax (0, trackIndexOf (item.track));

        if (b.audio)
        {
            if (auto* ch = p.findChannel (item.ref))
                b.name = ch->name;
        }
        else if (auto* pat = p.findPattern (item.ref))
        {
            b.name = pat->name;

            // bloco por canal (16/11): "Canal · Padrão", a cor do canal e a miniatura só dele. O canal vem
            // primeiro porque o nome corta no fim: num bloco curto, o que sobra é o canal, que é o que distingue
            if (const auto* only = item.channel.isNotEmpty() ? p.findChannel (item.channel) : nullptr)
            {
                b.name = only->name + " · "_t + pat->name;
                b.single = true;
                b.stripe = theme::fromHex (only->colour);

                if (const auto key = previewKeyOf (item); previews.count (key) == 0)
                    addPreview (key, buildPreview (p, *pat, item.channel));
            }
        }

        // takes (gravar voz): no comp fica só o que toca; com o grupo aberto, cada take vai para a sub-raia dele
        if (item.takeGroup.isNotEmpty())
        {
            b.name = "Take "_t + juce::String (item.take);
            groupTakes[item.takeGroup] = juce::jmax (groupTakes[item.takeGroup], item.take);

            if (openGroups.count (item.takeGroup) != 0)
            {
                auto piece = b;
                piece.takeRow = true;
                takePieces.push_back (std::move (piece));
            }

            if (item.muted)
                continue;

            // a pílula "3 takes" vai no primeiro pedaço do comp
            const auto* first = groupPill.count (item.takeGroup) != 0 ? p.findItem (groupPill[item.takeGroup]) : nullptr;

            if (first == nullptr || item.start < first->start)
                groupPill[item.takeGroup] = item.id;
        }

        blocks.push_back (std::move (b));
    }

    for (auto& piece : takePieces)
        blocks.push_back (std::move (piece));

    for (auto it = openGroups.begin(); it != openGroups.end();)
        it = groupTakes.count (*it) == 0 ? openGroups.erase (it) : std::next (it);

    layoutRows();

    if (dragCommand)
        showDragCommand();   // outra mudança no meio do gesto: o que está na mão continua na tela

    if (! slides.empty() || ! dragShown.empty())
    {
        for (auto& b : blocks)
        {
            if (const auto it = slides.find (b.item.id); it != slides.end())
                std::tie (b.slideX, b.slideY, b.slideW) = std::tuple (it->second[0], it->second[1], it->second[2]);

            if (const auto it = dragShown.find (b.item.id); it != dragShown.end())
            {
                showOn (b, it->second);
            }
        }
    }

    if (findBlock (selectedItem) == nullptr)
        selectedItem.clear();

    for (auto it = selection.begin(); it != selection.end();)
        it = findBlock (*it) == nullptr ? selection.erase (it) : std::next (it);

    if (onBrushChanged)
        onBrushChanged();

    clampScroll();
    updateScrollBars();
    // num arraste a grade repinta sempre: a cópia do projeto a cada passo não serviria para nada
    if (drag == Drag::none)
        drawnFrom = p;
    else
        drawnFrom.reset();

    drawnInput = recordInput();

    if (! sameDrawing || before != drawnState())
        repaint();
}

PlaylistGrid::Preview PlaylistGrid::buildPreview (const Project& p, const Pattern& pat, const juce::String& onlyChannel) const
{
    Preview pv;
    pv.lengthTicks = pat.lengthTicks();

    // uma faixa por canal com conteúdo no padrão; no bloco de um canal só (16/11), só a dele, na altura inteira
    std::vector<const Channel*> lanes;

    for (auto& c : p.channels)
        if (pat.hasContent (c.id) && (onlyChannel.isEmpty() || c.id == onlyChannel))
            lanes.push_back (&c);

    if (lanes.empty())
        return pv;

    const float laneH = 1.0f / (float) lanes.size();

    for (size_t li = 0; li < lanes.size(); ++li)
    {
        const auto& c = *lanes[li];
        const float top = (float) li * laneH;

        if (auto it = pat.steps.find (c.id); it != pat.steps.end())
            for (size_t i = 0; i < it->second.size(); ++i)
                if (it->second[i].on)
                    pv.marks.push_back ({ (int) i * pat.stepTicksFor (c.id), pat.stepTicksFor (c.id) * 3 / 4, top + laneH * 0.2f, laneH * 0.6f });

        if (auto* notes = pat.notesFor (c.id))
        {
            int lo = 127, hi = 0;

            for (auto& n : *notes)
            {
                lo = juce::jmin (lo, n.key);
                hi = juce::jmax (hi, n.key);
            }

            const int rows = hi - lo + 1;
            const float rowH = rows <= 1 ? laneH * 0.6f : laneH / (float) rows;

            for (auto& n : *notes)
            {
                const float y = rows <= 1 ? top + laneH * 0.2f : top + (float) (hi - n.key) * rowH;
                pv.marks.push_back ({ n.start, n.length, y, rowH });
            }
        }
    }

    return pv;
}

juce::String PlaylistGrid::getBrushName() const
{
    return brushName;
}

void PlaylistGrid::changeListenerCallback (juce::ChangeBroadcaster* source)
{
    for (auto& b : blocks)   // uma onda carregou mais um pedaço: só os blocos dela
        if (b.audio)
            if (const auto it = thumbs.find (thumbKeyOf (b.item)); it != thumbs.end() && it->second.thumbnail.get() == source)
                repaint (blockBounds (b).getSmallestIntegerContainer().expanded (2));
}

void PlaylistGrid::setPlayhead (double ticks)
{
    if (std::abs (ticks - playhead) < 0.5)
        return;

    // Blocos tocando ganham a marca laranja. Isto roda a cada quadro (animateFrame): em vez de montar uma lista
    // nova por quadro, compara bloco a bloco com a guardada; só os que entraram ou saíram são repintados (fluidez,
    // 21/10) e a lista só é refeita nessa hora, no lugar, sem pedir memória.
    auto isLive = [ticks] (const Block& b) { return ticks >= 0.0 && ticks >= b.item.start && ticks < b.item.end(); };
    int liveCount = 0;
    bool changed = false;

    for (auto& b : blocks)
    {
        const bool now = isLive (b);
        liveCount += now ? 1 : 0;

        if (now != liveItems.contains (b.item.id))
        {
            repaint (blockBounds (b).getSmallestIntegerContainer().expanded (1));
            changed = true;
        }
    }

    if (changed || liveCount != liveItems.size())   // a contagem pega o bloco que tocava e foi apagado
    {
        liveItems.clearQuick();

        for (auto& b : blocks)
            if (isLive (b))
                liveItems.add (b.item.id);
    }

    const int bottom = gridArea().getBottom();
    auto column = [this, bottom] (double t) { return juce::Rectangle<int> ((int) tickToX (t) - 2, 0, 5, bottom); };

    const bool started = playhead < 0.0 && ticks >= 0.0;

    if (playhead >= 0.0) repaint (column (playhead));
    playhead = ticks;
    if (playhead >= 0.0) repaint (column (playhead));

    followPlayhead (started);
}

void PlaylistGrid::followPlayhead (bool started)
{
    takeScrollBars();
    const bool pressed = pressedForTest || isMouseButtonDown (true);

    if (gliding && followGlide)
    {
        if (pressed)   // a página está deslizando; um gesto de edição para a tela onde ela está
        {
            gliding = false;
            repaint();   // as notas e os nomes esticados do caminho ficam nítidos
        }

        return;
    }

    // roda a cada quadro (animateFrame): só contas, nada de alocação. O mouse apertado na grade é um gesto de edição;
    // apertado numa barra de rolagem (true: conta os filhos), a tela também não foge da mão.
    const auto r = follower.step (playhead, started, pressed, scrollTicks, (double) pxPerTick,
                                  gridArea().getWidth() / (double) pxPerTick);

    if (r.stateChanged && onFollowChanged)
        onFollowChanged();

    if (r.scroll == scrollTicks)
        return;

    if (const auto to = clamped ({ r.scroll, scrollY, pxPerTick }); to.scroll != scrollTicks)
    {
        glideTo (to);
        followGlide = gliding;
    }

    follower.settled (scrollTicks, (double) pxPerTick);
}

void PlaylistGrid::setFollowing (bool on)
{
    follower.setOn (on);
    timegrid::saveViewFlag ("playlistFollow", on);

    if (onFollowChanged)
        onFollowChanged();
}

void PlaylistGrid::setNeedle (int ticks)
{
    // a seleção de tempo que um comando mudou sem mexer no projeto (o trecho entre marcadores): o timer da tela passa aqui
    if (drag != Drag::timeSelect && app.getTimeSelection() != timeSelection)
    {
        repaintRange (timeSelection, app.getTimeSelection());
        timeSelection = app.getTimeSelection();
    }

    if (ticks == needle)
        return;

    const int bottom = gridArea().getBottom();
    auto column = [this, bottom] (int t) { return juce::Rectangle<int> ((int) tickToX (t) - 6, 0, 13, bottom); };

    if (needle >= 0) repaint (column (needle));
    needle = ticks;
    if (needle >= 0) repaint (column (needle));
}

//==============================================================================
juce::Rectangle<int> PlaylistGrid::gridArea() const
{
    return { headerWidth, rulerHeight, juce::jmax (0, getWidth() - headerWidth - scrollSize),
             juce::jmax (0, getHeight() - rulerHeight - scrollSize) };
}

juce::Rectangle<int> PlaylistGrid::headerArea() const   { return { 0, rulerHeight, headerWidth, gridArea().getHeight() }; }
juce::Rectangle<int> PlaylistGrid::rulerArea() const    { return { headerWidth, 0, gridArea().getWidth(), rulerHeight }; }

float PlaylistGrid::tickToX (double tick) const   { return (float) (headerWidth + (tick - scrollTicks) * pxPerTick); }
double PlaylistGrid::xToTick (float x) const      { return scrollTicks + (x - (float) headerWidth) / pxPerTick; }
float PlaylistGrid::trackToY (int index) const
{
    // as sub-raias dos grupos de takes abertos empurram as raias de baixo
    float top = (float) (index * trackHeight);

    if (juce::isPositiveAndBelow (index, (int) laneTops.size()))
        top = laneTops[(size_t) index];
    else if (! laneTops.empty())
        top = (float) contentHeight() + (float) ((index - (int) laneTops.size()) * trackHeight);

    return (float) (rulerHeight + top - scrollY);
}

int PlaylistGrid::yToTrack (float y) const
{
    const double content = y - (float) rulerHeight + scrollY;
    int index = (int) std::floor (content / trackHeight);

    if (laneTops.size() == tracks.size() && ! laneTops.empty())
    {
        index = 0;

        for (size_t i = 0; i < laneTops.size(); ++i)
            if (content >= laneTops[i] && ! hiddenLane ((int) i))
                index = (int) i;
    }

    return juce::jlimit (0, juce::jmax (0, (int) tracks.size() - 1), index);
}

void PlaylistGrid::layoutRows()
{
    laneSubRows.assign (tracks.size(), 0);

    for (auto& b : blocks)
        if (b.takeRow && juce::isPositiveAndBelow (b.trackIndex, (int) laneSubRows.size()))
            laneSubRows[(size_t) b.trackIndex] = juce::jmax (laneSubRows[(size_t) b.trackIndex], groupTakes[b.item.takeGroup]);

    laneTops.assign (tracks.size(), 0.0f);
    float y = 0.0f;

    for (size_t i = 0; i < tracks.size(); ++i)
    {
        laneTops[i] = y;
        y += laneSpan ((int) i);
    }
}

float PlaylistGrid::laneSpan (int index) const
{
    if (hiddenLane (index))
        return 0.0f;

    const int subs = juce::isPositiveAndBelow (index, (int) laneSubRows.size()) ? laneSubRows[(size_t) index] : 0;
    return (float) (trackHeight + subs * subRowHeight());
}

double PlaylistGrid::contentHeight() const
{
    return laneTops.empty() ? (double) tracks.size() * trackHeight
                            : (double) laneTops.back() + laneSpan ((int) laneTops.size() - 1);
}

juce::Rectangle<float> PlaylistGrid::blockBounds (const Block& b) const
{
    if (b.takeRow)
    {
        // a sub-raia do take, embaixo da raia (o grupo está aberto)
        const float y = trackToY (b.trackIndex) + (float) trackHeight + (float) ((juce::jmax (1, b.item.take) - 1) * subRowHeight());
        return { tickToX (b.item.start), y + 2.0f, juce::jmax (6.0f, (float) b.item.length * pxPerTick), (float) subRowHeight() - 4.0f };
    }

    return { tickToX (b.item.start) + b.slideX, trackToY (b.trackIndex) + 2.0f + b.slideY,
             juce::jmax (6.0f, (float) b.item.length * pxPerTick + b.slideW), (float) trackHeight - 4.0f };
}

juce::Rectangle<float> PlaylistGrid::pillBounds (const Block& b) const
{
    // a pílula "3 takes" no cabeçalho do primeiro pedaço do comp, à direita do nome e antes do ×1,50
    if (b.takeRow || b.item.takeGroup.isEmpty())
        return {};

    const auto it = groupPill.find (b.item.takeGroup);

    if (it == groupPill.end() || it->second != b.item.id)
        return {};

    const auto r = blockBounds (b);
    const float headH = juce::jmin (17.0f, r.getHeight() * 0.4f);
    const float stretchWidth = b.item.stretch != 1.0 ? 52.0f : 0.0f;
    constexpr float width = 60.0f;

    if (r.getWidth() < width + stretchWidth + 12.0f)
        return {};

    return { r.getRight() - 6.0f - stretchWidth - width, r.getY() + 1.0f, width, headH - 2.0f };
}

bool PlaylistGrid::gainCurveAt (const Block& b, juce::Point<float> p, int& index, int& ms, float& db) const
{
    index = -1;

    if (! b.audio || b.takeRow || b.item.gainCurve.empty())
        return false;

    // a mesma escala do desenho: o corpo do bloco, de -60 dB embaixo a +6 em cima, ms a partir do começo do bloco
    const auto r = blockBounds (b);
    const auto body = r.withTrimmedTop (juce::jmin (17.0f, r.getHeight() * 0.4f));
    const double msToPx = secondsToTicks (0.001, bpm) * pxPerTick;

    if (! body.contains (p) || msToPx <= 0.0 || body.getHeight() <= 0.0f)
        return false;

    auto yOf = [&body] (float v) { return body.getBottom() - (v - minGainCurveDb) / (maxGainCurveDb - minGainCurveDb) * body.getHeight(); };
    auto xOf = [&body, msToPx] (int t) { return body.getX() + (float) (t * msToPx); };
    const auto& pts = b.item.gainCurve;
    ms = juce::roundToInt ((p.x - body.getX()) / msToPx);
    db = juce::jlimit (minGainCurveDb, maxGainCurveDb,
                       minGainCurveDb + (body.getBottom() - p.y) / body.getHeight() * (maxGainCurveDb - minGainCurveDb));

    for (size_t i = 0; i < pts.size(); ++i)
        if (juce::Point<float> (xOf (pts[i].t), yOf (pts[i].v)).getDistanceFrom (p) <= 6.0f)
        {
            index = (int) i;
            return true;
        }

    // a altura da linha neste x: reta entre os pontos, plana antes do primeiro e depois do último
    float lineDb = pts.front().v;

    for (size_t i = 1; i < pts.size(); ++i)
        if (ms >= pts[i - 1].t)
            lineDb = ms >= pts[i].t ? pts[i].v
                                    : pts[i - 1].v + (pts[i].v - pts[i - 1].v) * (float) (ms - pts[i - 1].t) / (float) juce::jmax (1, pts[i].t - pts[i - 1].t);

    if (std::abs (yOf (lineDb) - p.y) > 5.0f)
        return false;

    db = lineDb;   // o ponto novo nasce na linha, sem pular
    return true;
}

static juce::var gainCurveArgs (const juce::String& item, const std::vector<CurvePoint>& pts)
{
    juce::Array<juce::var> list;

    for (auto& pt : pts)
        list.add (args ({ { "ms", pt.t }, { "db", pt.v } }));

    return args ({ { "item", item }, { "points", list } });
}

void PlaylistGrid::setGainCurve (const juce::String& item, const std::vector<CurvePoint>& pts)
{
    if (const auto result = app.run ("audio.setGainCurve", gainCurveArgs (item, pts)); ! result.ok && onStatus)
        onStatus (result.error, true);
}

PlaylistGrid::Handles PlaylistGrid::handlesOf (const Block& b) const
{
    // Só no áudio fora de grupo de takes (lá o crossfade é automático), e em bloco largo o bastante. Os fades
    // ficam na faixa do nome, onde a borda não apara; o ganho, no meio da borda de baixo.
    Handles h;
    const auto r = blockBounds (b);

    if (! b.audio || b.takeRow || b.item.takeGroup.isNotEmpty() || r.getWidth() < 48.0f)
        return h;

    const float headH = juce::jmin (17.0f, r.getHeight() * 0.4f);
    const float in = juce::jlimit (0.0f, r.getWidth(), (float) (secondsToTicks (b.item.fadeIn, bpm) * pxPerTick));
    const float out = juce::jlimit (0.0f, r.getWidth(), (float) (secondsToTicks (b.item.fadeOut, bpm) * pxPerTick));
    h.fadeIn = { juce::jmax (r.getX() + 4.0f, r.getX() + in) - 5.0f, r.getY(), 10.0f, headH };
    h.fadeOut = { juce::jmin (r.getRight() - 4.0f, r.getRight() - out) - 5.0f, r.getY(), 10.0f, headH };
    h.gain = { r.getCentreX() - 9.0f, r.getBottom() - 9.0f, 18.0f, 9.0f };
    return h;
}

void PlaylistGrid::setGroupOpen (const juce::String& group, bool open)
{
    if (open)
        openGroups.insert (group);
    else
        openGroups.erase (group);

    refresh (app.getModel().get());
    repaint();   // o refresh compara com os grupos já trocados: não veria a mudança
}

std::pair<int, bool> PlaylistGrid::recordInput() const
{
    const auto* rec = app.recorder();
    return rec == nullptr ? std::pair<int, bool> { -1, false } : std::pair<int, bool> { rec->settings().firstInput, rec->settings().stereo };
}

void PlaylistGrid::checkRecordInput()
{
    if (const auto now = recordInput(); now != drawnInput)
    {
        drawnInput = now;
        repaint();
    }
}

void PlaylistGrid::setSnap (int setting)
{
    const bool special = setting == timegrid::snapAuto || setting == timegrid::snapBeat || setting == timegrid::snapBar;
    snapSetting = special ? setting : juce::jmax (1, setting);
    repaint();
}

int PlaylistGrid::getSnapTicks() const
{
    return timegrid::resolveSnap (snapSetting, pxPerTick, meter(), spacing);
}

juce::String PlaylistGrid::getAutoGridName() const
{
    return timegrid::name (timegrid::lineTicks (pxPerTick, meter(), spacing), meter());
}

void PlaylistGrid::notifyGridChange()
{
    if (const auto name = getAutoGridName(); name != lastAutoName)
    {
        lastAutoName = name;

        if (onGridChanged)
            onGridChanged();
    }
}

void PlaylistGrid::zoomBy (float notches, float anchorX)
{
    auto to = view();   // vários cliques da rodinha somam no alvo, mesmo com a vista ainda andando
    to.px = juce::jlimit (minPxPerTick, maxPxPerTick, to.px * std::pow (1.15f, notches));
    to.scroll = xToTick (anchorX) - (anchorX - (float) headerWidth) / to.px;
    glideTo (to);
}

//==============================================================================
// Leva 53 (23/12): a playlist lisa. A vista e o bloco arrastado andam por quadro, com o tempo do quadro.
bool PlaylistGrid::animated() const
{
    return lastFrameMs >= 0.0 && juce::Time::getMillisecondCounterHiRes() - lastFrameMs < 1000.0;
}

PlaylistGrid::Goal PlaylistGrid::clamped (Goal v) const
{
    const auto g = gridArea();
    v.y = juce::jlimit (0.0, juce::jmax (0.0, contentHeight() - g.getHeight()), v.y);
    v.scroll = juce::jlimit (0.0, juce::jmax (0.0, (double) contentTicks() - g.getWidth() / (double) v.px), v.scroll);
    return v;
}

void PlaylistGrid::glideTo (Goal to)
{
    settleDrag();
    to = clamped (to);
    // rolar na vertical com a página virando não desliga o seguir: a linha do tempo continua indo para o mesmo lugar
    followGlide = gliding && followGlide && juce::exactlyEqual (to.scroll, goal.scroll) && juce::exactlyEqual (to.px, goal.px);
    goal = to;
    gliding = animated();

    if (gliding)
        return;

    scrollTicks = goal.scroll;
    scrollY = goal.y;
    pxPerTick = goal.px;
    viewMoved();
}

void PlaylistGrid::viewMoved()
{
    clampScroll();
    updateScrollBars();
    notifyGridChange();
    repaintView();
}

void PlaylistGrid::repaintView()
{
    // na horizontal e no zoom, os nomes das raias não mudam de lugar
    repaint (juce::approximatelyEqual (scrollY, headerScrollY) ? getLocalBounds().withTrimmedLeft (headerWidth) : getLocalBounds());
}

void PlaylistGrid::repaintSpan (int from, int to)
{
    // 8 px de folga: a agulha, as pontas do punch e o traço passam da marca
    const auto x = [this] (int t) { return juce::jlimit (0.0f, (float) getWidth(), tickToX (t)); };
    const auto a = juce::roundToInt (x (juce::jmin (from, to))) - 8, b = juce::roundToInt (x (juce::jmax (from, to))) + 8;
    repaint (a, 0, b - a, gridArea().getBottom());
}

void PlaylistGrid::repaintRange (juce::Range<int> before, juce::Range<int> after)
{
    if (before == after)
        return;

    if (before.isEmpty() || after.isEmpty())
    {
        const auto r = before.isEmpty() ? after : before;
        repaintSpan (r.getStart(), r.getEnd());
        return;
    }

    repaintSpan (before.getStart(), after.getStart());   // só o que cada ponta andou
    repaintSpan (before.getEnd(), after.getEnd());
}

void PlaylistGrid::animate (double dt)
{
    lastFrameMs = juce::Time::getMillisecondCounterHiRes();

    // as imagens que faltaram
    if (std::exchange (picturesPending, false))
        repaint (gridArea());

    if (dragWaiting)
    {
        dragWaiting = false;   // o mouse manda até 1000 eventos por segundo: vale o último de cada quadro
        dragRest = 0.0;
        applyDrag (*dragEvent);
    }
    else if ((! dragShown.empty() || dragCommand) && (dragRest += dt) > 0.12)
    {
        commitDrag();   // parou de mexer sem soltar: o som acompanha
    }

    if (sliding)
    {
        const auto left = (float) (1.0 - fluid::easeStep (dt, 0.08));
        sliding = false;

        for (auto& b : blocks)
        {
            if (b.slideX == 0.0f && b.slideY == 0.0f && b.slideW == 0.0f)
                continue;

            const auto before = blockBounds (b);

            for (auto* v : { &b.slideX, &b.slideY, &b.slideW })
                *v = std::abs (*v * left) < 0.5f ? 0.0f : *v * left;

            sliding = sliding || b.slideX != 0.0f || b.slideY != 0.0f || b.slideW != 0.0f;
            repaint (before.getUnion (blockBounds (b)).getSmallestIntegerContainer().expanded (2));
        }
    }

    if (! gliding || dt <= 0.0)
        return;

    settleDrag();

    // A rolagem é reta em 1/zoom em volta do ponto parado (o mouse): andando os dois na mesma fração, o que está
    // debaixo do mouse não sai do lugar durante o zoom.
    goal = clamped (goal);
    const double k = fluid::easeStep (dt, 0.13), width = gridArea().getWidth();
    const double perPx = 1.0 / pxPerTick, goalPerPx = 1.0 / goal.px;

    if (std::abs (goal.scroll - scrollTicks) * pxPerTick < 0.5 && std::abs (goal.y - scrollY) < 0.5
        && std::abs (goalPerPx / perPx - 1.0) * width < 0.5)
    {
        scrollTicks = goal.scroll;
        scrollY = goal.y;
        pxPerTick = goal.px;
        gliding = false;
    }
    else
    {
        scrollTicks += (goal.scroll - scrollTicks) * k;
        scrollY += (goal.y - scrollY) * k;
        pxPerTick = (float) (1.0 / (perPx + (goalPerPx - perPx) * k));
    }

    viewMoved();

    if (followGlide)
        follower.settled (scrollTicks, (double) pxPerTick);
}

bool PlaylistGrid::showDragged (const PlaylistItem& item, int start, int track, int length)
{
    // takes andam em grupo e o travado não anda: quem sabe a regra é o comando
    if (! animated() || committing || item.takeGroup.isNotEmpty() || item.locked)
    {
        dragShown.clear();
        return false;
    }

    auto shown = item;
    shown.start = start;
    shown.length = length;
    fitToLength (shown);
    dragShown[item.id] = { std::move (shown), track };
    return true;
}

void PlaylistGrid::fitToLength (PlaylistItem& i) const
{
    if (i.kind != "audio")
        return;

    // as contas do normalise (WnlFormat.cpp): os fades e a curva de ganho cabem no bloco, no arredondamento de lá
    const double seconds = automation::itemSeconds (app.getModel().get(), i);
    i.offsetSeconds = roundToMicroseconds (i.offsetSeconds);
    i.fadeIn = roundToMicroseconds (juce::jlimit (0.0, seconds, i.fadeIn));
    i.fadeOut = roundToMicroseconds (juce::jlimit (0.0, juce::jmax (0.0, seconds - i.fadeIn), i.fadeOut));
    i.gainCurve = tidyGainCurve (i.gainCurve, juce::roundToInt (seconds * 1000.0));
}

void PlaylistGrid::showOn (Block& b, const Shown& shown)
{
    b.item.start = shown.item.start;
    b.item.length = shown.item.length;
    b.item.fadeIn = shown.item.fadeIn;
    b.item.fadeOut = shown.item.fadeOut;
    b.item.gainCurve = shown.item.gainCurve;
    b.trackIndex = shown.track;
}

void PlaylistGrid::slideDragged()
{
    for (auto& b : blocks)
    {
        const auto it = dragShown.find (b.item.id);

        if (it == dragShown.end())
            continue;

        const auto before = blockBounds (b);
        showOn (b, it->second);
        b.slideX = b.slideY = b.slideW = 0.0f;
        const auto after = blockBounds (b);
        b.slideX = before.getX() - after.getX();
        b.slideY = before.getY() - after.getY();
        b.slideW = before.getWidth() - after.getWidth();
        sliding = true;
        repaint (before.getUnion (after).getSmallestIntegerContainer().expanded (2));
    }
}

void PlaylistGrid::runOnRest (DragCommand c)
{
    dragCommand.reset();

    // takes andam em grupo e o travado não muda: quem sabe a regra é o comando
    if (! animated() || c.item.takeGroup.isNotEmpty() || c.item.locked)
    {
        app.run (c.id, c.params);
        return;
    }

    fitToLength (c.item);
    dragCommand = std::move (c);
    showDragCommand();
}

void PlaylistGrid::showDragCommand()
{
    const auto& c = *dragCommand;

    if (c.marker.isNotEmpty())
    {
        const auto m = std::find_if (markers.begin(), markers.end(), [&c] (const Marker& k) { return k.id == c.marker; });

        if (m == markers.end())
            return;

        repaintSpan (m->t, m->t);
        repaintSpan (c.at, c.at);
        repaint (rulerArea());   // os números dos compassos desviam da bandeirinha
        m->t = c.at;
        std::stable_sort (markers.begin(), markers.end(), [] (const Marker& a, const Marker& b) { return a.t < b.t; });
        return;
    }

    for (auto& b : blocks)
    {
        if (b.item.id != c.item.id)
            continue;

        const auto before = blockBounds (b);
        b.item = c.item;
        repaint (before.getUnion (blockBounds (b)).getSmallestIntegerContainer().expanded (2));
    }
}

std::vector<PlaylistItem> PlaylistGrid::itemsInHand() const
{
    if (drag == Drag::none || drag == Drag::marker)
        return {};

    std::set<juce::String> ids;

    if (drag == Drag::moveMany)
        for (auto& o : originals)
            ids.insert (o.id);
    else
        ids.insert (original.id);

    std::vector<PlaylistItem> found;

    for (auto& i : app.getModel().get().playlistItems)
        if (ids.count (i.id) != 0)
            found.push_back (i);

    return found;
}

bool PlaylistGrid::projectSwapped() const
{
    return editing && ! app.getCommands().isInGesture();
}

bool PlaylistGrid::lostGrip()
{
    // reabrir o mesmo arquivo traz os mesmos blocos e marcadores: comparar não bastaria
    if (! projectSwapped() && itemsInHand() == heldItems)
        return false;

    drag = Drag::none;
    dragWaiting = false;
    dragShown.clear();
    dragCommand.reset();
    heldItems.clear();
    return true;
}

void PlaylistGrid::commitDrag()
{
    dragShown.clear();

    if (lostGrip())
    {
        refresh (app.getModel().get());
        return;
    }

    if (const auto c = std::exchange (dragCommand, std::nullopt))
    {
        if (const auto result = app.run (c->id, c->params); ! result.ok && onStatus)
            onStatus (result.error, true);

        heldItems = itemsInHand();
    }
    else
    {
        const juce::ScopedValueSetter<bool> guard (committing, true);
        applyDrag (*dragEvent);
    }

    refresh (app.getModel().get());   // se o comando recusou, o bloco volta para onde o modelo diz
}

void PlaylistGrid::settleDrag()
{
    if (std::exchange (dragWaiting, false))
        applyDrag (*dragEvent);

    if (! dragShown.empty() || dragCommand)
        commitDrag();
}

const PlaylistGrid::Label& PlaylistGrid::labelFor (std::map<juce::String, Label>& cache, const juce::String& text, const juce::Font& font)
{
    if (const auto it = cache.find (text); it != cache.end())
        return it->second;

    if (cache.size() > 1024)
        cache.clear();   // renomear muitas vezes não faz a lista crescer para sempre

    auto& l = cache[text];
    l.glyphs.addLineOfText (font, text, 0.0f, 0.0f);
    l.width = juce::GlyphArrangement::getStringWidth (font, text);
    return l;
}

int PlaylistGrid::snapDown (double tick) const
{
    const int snap = getSnapTicks();
    return juce::jmax (0, snap > 1 ? (int) std::floor (tick / snap) * snap : (int) std::floor (tick));
}

int PlaylistGrid::snapNearest (double tick) const
{
    const int snap = getSnapTicks();
    return juce::jmax (0, snap > 1 ? juce::roundToInt (tick / snap) * snap : juce::roundToInt (tick));
}

int PlaylistGrid::contentTicks() const
{
    int end = 32 * ticksPerBar4;   // 32 compassos à vista no mínimo

    for (auto& b : blocks)
        end = juce::jmax (end, b.item.end() + 8 * ticksPerBar4);

    return end;
}

double PlaylistGrid::ticksToSeconds (double ticks) const
{
    return whynot::ticksToSeconds (ticks, bpm);
}

int PlaylistGrid::offsetTicks (const PlaylistItem& item) const
{
    return juce::roundToInt (secondsToTicks (item.offsetSeconds, bpm));
}

int PlaylistGrid::trackIndexOf (const juce::String& id) const
{
    for (size_t i = 0; i < tracks.size(); ++i)
        if (tracks[i].id == id)
            return (int) i;

    return -1;
}

const PlaylistGrid::Block* PlaylistGrid::findBlock (const juce::String& id) const
{
    for (auto& b : blocks)
        if (b.item.id == id)
            return &b;

    return nullptr;
}

const PlaylistGrid::Block* PlaylistGrid::blockAt (juce::Point<float> p, Drag& part) const
{
    part = Drag::move;

    for (auto it = blocks.rbegin(); it != blocks.rend(); ++it)
    {
        const auto r = blockBounds (*it);

        if (! r.contains (p))
            continue;

        if (it->item.takeGroup.isNotEmpty())
            return &*it;   // takes: as bordas não aparam nem esticam (os takes do grupo ficam alinhados)

        // as alças do clipe: fades nos cantos de cima, ganho embaixo
        if (const auto h = handlesOf (*it); ! h.gain.isEmpty())
        {
            if (h.fadeIn.contains (p))  { part = Drag::fadeIn;  return &*it; }
            if (h.fadeOut.contains (p)) { part = Drag::fadeOut; return &*it; }
            if (h.gain.contains (p))    { part = Drag::gain;    return &*it; }
        }

        int index = -1, ms = 0;
        float db = 0.0f;

        if (gainCurveAt (*it, p, index, ms, db))
        {
            part = Drag::curvePoint;
            return &*it;
        }

        const float grab = juce::jmin (8.0f, r.getWidth() * 0.25f);

        if (p.x >= r.getRight() - grab)                  part = Drag::resize;
        else if (it->audio && p.x <= r.getX() + grab)    part = Drag::trimStart;

        return &*it;
    }

    return nullptr;
}

bool PlaylistGrid::stretchHeld() const
{
    // Segurar A, como no FL 2026. Com a playlist no foco, o A chega pelo keyPressed; sem o foco (o mouse só
    // passando por cima), pergunta direto ao teclado, e só com o app na frente.
    return stretchKey || (juce::Process::isForegroundProcess() && juce::KeyPress::isKeyCurrentlyDown ('a'));
}

juce::Rectangle<float> PlaylistGrid::menuButtonBounds (const Block& b) const
{
    // a setinha fica logo depois da área de aparar da borda esquerda, e só em bloco largo o bastante
    const auto r = blockBounds (b);
    const float headH = juce::jmin (17.0f, r.getHeight() * 0.4f);

    // (16/11) o bloco de padrão também tem menu: tocar só um canal e separar por canal
    if (b.takeRow || r.getWidth() < 44.0f || onlyPill (r, pillBounds (b)))
        return {};

    return { r.getX() + 9.0f, r.getY(), 14.0f, headH };
}

void PlaylistGrid::showBlockMenu (const juce::String& id)
{
    const auto* item = modelItem (id);

    if (item != nullptr && item->kind == "pattern")
        return showPatternMenu (id);

    if (item == nullptr || item->kind != "audio")
        return;

    // o botão direito na grade apaga (como no FL), então o menu do bloco abre pela setinha do cabeçalho
    juce::PopupMenu menu;
    const bool grouped = item->takeGroup.isNotEmpty();

    // playlist fatia 6 (27/10 noite): as propriedades e a trava, no topo (ids 28 e 29, livres na faixa da gravação de voz)
    menu.addItem (28, "Propriedades... (duplo clique)"_t);
    menu.addItem (29, "Travar o bloco"_t, true, item->locked);
    menu.addSeparator();

    if (! grouped)
    {
        menu.addSectionHeader ("Esticar no tempo (segure A e arraste a borda)"_t);
        menu.addItem (1, "Esticar muda o tom (fita)"_t, true, item->tape);
        menu.addItem (2, "Voltar ao tempo do arquivo (×1)"_t, item->stretch != 1.0);
        menu.addItem (3, "Esticar para o BPM do projeto (warp, o tom fica)"_t);
        menu.addItem (4, "Pegar o swing deste loop para os canais do padrão"_t);
        menu.addSectionHeader ("Virar MIDI (um padrão novo; o áudio fica)"_t);
        menu.addItem (5, "Bateria: o beatbox vira o kit (kick, caixa, chimbal)"_t);
        menu.addItem (6, "Melodia: a voz ou o instrumento vira notas"_t);
        menu.addItem (7, "Separar stems (voz, bateria, baixo e o resto)"_t, ! item->reversed);   // 06/12, IA local
    }

    // edição do clipe (gravar voz): ids 20 a 39; o fatiar usa de 40 em diante, no fim do menu
    menu.addSectionHeader ("Áudio (as alças: fades nos cantos de cima, ganho embaixo)"_t);

    if (grouped)
    {
        menu.addItem (22, "Consolidar o comp num WAV (o que toca de cada take)"_t);
    }
    else
    {
        menu.addItem (20, "Normalizar (o pico em -1 dB)"_t);
        menu.addItem (21, "Inverter (de trás para frente)"_t, true, item->reversed);
        menu.addItem (22, selection.size() > 1 ? "Consolidar os selecionados num WAV"_t : "Consolidar num WAV"_t);
        menu.addItem (23, "Ganho em 0 dB"_t, item->gainDb != 0.0f);
        menu.addItem (24, "Tirar os fades"_t, item->fadeIn > 0.0 || item->fadeOut > 0.0);
        menu.addItem (32, "Curva de ganho (reta em 0 dB, para editar com o mouse)"_t, item->gainCurve.empty() && ! item->locked);   // 10/12
        menu.addItem (30, "Tirar a curva de ganho"_t, ! item->gainCurve.empty());   // a curva (10/12) vem do audio.setGainCurve
        menu.addItem (31, "Quantizar nas batidas (grade de 1/16)"_t, ! item->locked);   // quantizar áudio (10/12)
        menu.addItem (33, "Tirar o estouro (picos chapados da voz)"_t, ! item->locked);   // declip (12/12)
        menu.addItem (34, "Tirar o eco do quarto (voz gravada em casa)"_t, ! item->locked);   // deverb (12/12)
        menu.addSeparator();
        menu.addItem (25, "Acertar o BPM do projeto por este áudio"_t);
        menu.addItem (26, "BPM do projeto em dobro (o beat estava no meio tempo)"_t);
        menu.addItem (27, "BPM do projeto pela metade"_t);
    }

    // o fatiar (Fatiar e 808): ids de 40 em diante, no fim do menu; num grupo de takes, não
    if (! grouped)
    {
        menu.addSectionHeader ("Picotar: um bloco por pedaço"_t);
        menu.addItem (40, "Pelas batidas"_t);   // ids de 40 em diante (combinado com a Gravação de voz, que usa 20 a 39)
        menu.addItem (41, "A cada tempo"_t);
        menu.addItem (42, "A cada compasso"_t);
    }

    addVoiceMenu (menu, *item);   // voz na playlist (27/10): ids de 60 em diante, com ação própria

    const auto* b = findBlock (id);
    const auto area = b != nullptr ? localAreaToGlobal (menuButtonBounds (*b).toNearestInt()) : juce::Rectangle<int>();

    menu.showMenuAsync (juce::PopupMenu::Options().withTargetScreenArea (area).withMinimumWidth (260),
                        [safe = juce::Component::SafePointer<PlaylistGrid> (this), id] (int choice)
    {
        if (safe == nullptr || choice == 0 || choice >= 60)
            return;   // de 60 em diante, os itens da voz na playlist rodam a ação deles (addVoiceMenu)

        const auto* now = safe->modelItem (id);

        if (now == nullptr)
            return;

        if (choice >= 40 && choice <= 42)
        {
            const auto chop = safe->app.run ("playlist.chopItem", args ({ { "item", id }, { "mode", choice == 40 ? "attack" : choice == 41 ? "beat" : "bar" } }));
            const int pieces = chop.ok ? chop.value["items"].size() : 0;

            if (safe->onStatus)
                safe->onStatus (! chop.ok ? chop.error
                                : pieces > 1 ? "O clipe virou "_t + juce::String (pieces) + " blocos (Ctrl+Z desfaz)."_t
                                             : "Nenhum corte: o clipe não tem batidas separadas (ou é curto demais)."_t,
                                ! chop.ok);
            return;
        }

        CommandResult result;

        if (choice == 28)
        {
            safe->showProperties (id);
            return;
        }

        if (choice == 7)
        {
            stemsui::start (safe->app, args ({ { "item", id } }), safe->onStatus);
            return;
        }

        // travado: o que corta, apaga ou muda o tamanho do bloco fica de fora (o ganho, o reverso e o MIDI valem)
        if (now->locked && (choice == 2 || choice == 3 || choice == 22 || (choice >= 25 && choice <= 27) || (choice >= 40 && choice <= 42)))
            return safe->lockedNotice();

        if (choice == 29)
            result = safe->app.run ("audio.setProperties", args ({ { "item", id }, { "locked", ! now->locked } }));
        else if (choice == 5 || choice == 6)
        {
            // áudio para MIDI (bloco 4e): um padrão novo, escolhido; o áudio fica como estava
            result = safe->app.run ("audio.toMidi", args ({ { "item", id }, { "mode", choice == 5 ? "drums" : "melody" } }));

            if (result.ok && safe->onStatus)
            {
                const auto name = result.value["name"].toString();
                const auto note = result.value["note"].toString();
                safe->onStatus (choice == 5 ? "\""_t + name + "\": " + juce::String ((int) result.value["kick"]) + " kicks, "
                                                  + juce::String ((int) result.value["snare"]) + " caixas e " + juce::String ((int) result.value["hat"])
                                                  + " chimbais no padrão novo (Ctrl+Z desfaz)."_t + (note.isNotEmpty() ? " " + note : juce::String())
                                            : "\""_t + name + "\": " + juce::String ((int) result.value["notes"])
                                                  + " notas no piano roll, no padrão novo (Ctrl+Z desfaz)."_t,
                                false);
            }
        }
        else if (choice == 3)
        {
            // warp (bloco 3): o loop no BPM do projeto, sem mudar o tom
            result = safe->app.run ("audio.warpToProject", args ({ { "item", id } }));

            if (result.ok && safe->onStatus)
                safe->onStatus ("O loop estava em "_t + juce::String ((double) result.value["bpm"], 2).trimCharactersAtEnd ("0").trimCharactersAtEnd (".")
                                    + " BPM e agora toca no BPM do projeto, com o mesmo tom. Ctrl+Z volta."_t, false);
        }
        else if (choice == 4)
        {
            // groove (bloco 3): o swing medido no loop vai para os canais com passos no padrão atual
            const auto& p = safe->app.getModel().get();
            juce::Array<juce::var> channels;

            if (const auto* pat = p.currentPatternPtr())
                for (auto& [chId, steps] : pat->steps)
                    if (std::any_of (steps.begin(), steps.end(), [] (const Step& s) { return s.on; }))
                        channels.add (chId);

            result = safe->app.run ("audio.extractGroove", args ({ { "item", id }, { "channels", channels } }));

            if (result.ok && safe->onStatus)
                safe->onStatus ("Swing do loop: "_t + juce::String ((int) result.value["swing"]) + "%, aplicado em "_t
                                    + juce::String (result.value["channels"].size()) + " canais do padrão (Ctrl+Z volta)."_t, false);
        }
        else if (choice == 22)
        {
            return safe->consolidate (id);
        }
        else if (choice >= 25 && choice <= 27)
        {
            // o andamento pelo áudio: o nome do arquivo ou a análise; o dobro e a metade do BPM de agora
            const double bpmNow = safe->app.getModel().get().bpm;
            result = choice == 25 ? safe->app.run ("audio.matchBpm", args ({ { "item", id } }))
                                  : safe->app.run ("audio.matchBpm", args ({ { "item", id }, { "bpm", choice == 26 ? bpmNow * 2.0 : bpmNow * 0.5 } }));

            if (result.ok && safe->onStatus)
                safe->onStatus ("Projeto em "_t + juce::String ((double) result.value["bpm"], 2).trimCharactersAtEnd ("0").trimCharactersAtEnd (".")
                                    + " BPM; o bloco cobre o áudio inteiro."_t, false);
        }
        else if (choice == 32)
        {
            // dois pontos em 0 dB nas pontas: a linha aparece no alto do bloco e o clique nela cria pontos
            const int blockMs = juce::roundToInt (safe->ticksToSeconds (now->length) * 1000.0);
            result = safe->app.run ("audio.setGainCurve", args ({ { "item", id }, { "points", juce::Array<juce::var> {
                                        args ({ { "ms", 0 }, { "db", 0.0 } }), args ({ { "ms", blockMs }, { "db", 0.0 } }) } } }));

            if (result.ok && safe->onStatus)
                safe->onStatus ("Curva de ganho: clique na linha laranja para pôr pontos e arraste. Duplo clique apaga."_t, false);
        }
        else if (choice == 30)
        {
            result = safe->app.run ("audio.setGainCurve", args ({ { "item", id } }));
        }
        else if (choice == 33)
        {
            result = safe->app.run ("audio.declip", args ({ { "item", id } }));

            if (result.ok && safe->onStatus)
                safe->onStatus (juce::String ((int) result.value["runs"]) + " picos estourados redesenhados, num WAV ao lado do original (Ctrl+Z volta)."_t,
                                false);
        }
        else if (choice == 34)
        {
            result = safe->app.run ("audio.deverb", args ({ { "item", id } }));

            if (result.ok && safe->onStatus)
                safe->onStatus ("Eco do quarto tirado ("_t + juce::String ((double) result.value["reductionDb"], 1)
                                    + " dB de cauda), num WAV ao lado do original (Ctrl+Z volta)."_t, false);
        }
        else if (choice == 31)
        {
            result = safe->app.run ("audio.quantize", args ({ { "item", id } }));

            if (result.ok && safe->onStatus)
                safe->onStatus (juce::String ((int) result.value["moved"]) + " batidas foram para a grade."_t, false);
        }
        else if (choice >= 20)
        {
            result = choice == 20 ? safe->app.run ("audio.normalize", args ({ { "item", id } }))
                   : choice == 21 ? safe->app.run ("audio.reverse", args ({ { "item", id } }))
                   : choice == 23 ? safe->app.run ("audio.setGain", args ({ { "item", id }, { "db", 0.0 } }))
                                  : safe->app.run ("audio.setFades", args ({ { "item", id }, { "in", 0.0 }, { "out", 0.0 } }));
        }
        else
        {
            result = choice == 1 ? safe->app.run ("playlist.updateItem", args ({ { "item", id }, { "tape", ! now->tape } }))
                                 : safe->app.run ("playlist.stretchItem", args ({ { "item", id }, { "stretch", 1.0 } }));
        }

        if (! result.ok && safe->onStatus)
            safe->onStatus (result.error, true);
    });
}

//==============================================================================
// Bloco por canal (16/11, pedido do usuário: "colocar cada channel rack separadamente na playlist"). O bloco de
// padrão ganha a setinha de menu do bloco de áudio; nela, tocar só um canal do padrão e separar o bloco por canal.
std::vector<PlaylistItem> PlaylistGrid::patternTargets (const juce::String& id) const
{
    std::vector<PlaylistItem> out;
    const bool many = selection.count (id) != 0;

    for (auto& i : app.getModel().get().playlistItems)
        if (i.kind == "pattern" && (i.id == id || (many && selection.count (i.id) != 0)))
            out.push_back (i);

    return out;
}

juce::String PlaylistGrid::blockName (const juce::String& item) const
{
    const auto* b = findBlock (item);
    return b != nullptr ? b->name : juce::String();
}

void PlaylistGrid::setBlockChannel (const juce::String& id, const juce::String& channel)
{
    auto targets = patternTargets (id);
    const auto before = targets.size();
    std::erase_if (targets, [] (const PlaylistItem& i) { return i.locked; });   // o travado fica (fatia 6)

    if (targets.size() < before)
        lockedNotice();

    std::erase_if (targets, [&channel] (const PlaylistItem& i) { return i.channel == channel; });

    if (targets.empty())
        return;

    app.getCommands().beginGesture (channel.isEmpty() ? "Tocar todos os canais" : "Tocar só um canal"_t);

    for (auto& i : targets)
        if (const auto result = app.run ("playlist.updateItem", args ({ { "item", i.id }, { "channel", channel } })); ! result.ok && onStatus)
            onStatus (result.error, true);

    app.getCommands().endGesture();
    repaint();
}

void PlaylistGrid::splitByChannel (const juce::String& id)
{
    auto targets = id.isNotEmpty() ? patternTargets (id) : selectedItems();
    std::erase_if (targets, [] (const PlaylistItem& i) { return i.kind != "pattern"; });
    const auto before = targets.size();
    std::erase_if (targets, [] (const PlaylistItem& i) { return i.locked; });   // o travado fica (fatia 6)

    if (targets.size() < before)
        lockedNotice();

    const bool anyLocked = targets.size() < before;
    std::erase_if (targets, [] (const PlaylistItem& i) { return i.channel.isNotEmpty(); });   // já é de um canal só

    if (targets.empty())
    {
        if (onStatus && ! anyLocked)
            onStatus (before == 0 ? "Separar por canal: selecione um bloco de padrão."_t
                                  : "Separar por canal: os blocos selecionados já tocam um canal só."_t, false);

        return;
    }

    // de cima para baixo: o bloco de cima escolhe as raias primeiro, e o de baixo desvia dos blocos dele
    std::stable_sort (targets.begin(), targets.end(), [this] (const PlaylistItem& a, const PlaylistItem& b)
                      { return trackIndexOf (a.track) < trackIndexOf (b.track); });

    std::set<juce::String> made;
    juce::String problem;
    app.getCommands().beginGesture ("Separar por canal");

    for (auto& i : targets)
    {
        const auto result = app.run ("playlist.splitByChannel", args ({ { "item", i.id } }));

        if (! result.ok)
            problem = result.error;
        else if (auto* ids = result.value["items"].getArray())
            for (auto& v : *ids)
                made.insert (v.toString());
    }

    app.getCommands().endGesture();

    if (! made.empty())
    {
        selection = made;
        selectedItem = *made.begin();
    }

    if (onStatus)
        onStatus (problem.isNotEmpty() ? problem
                                       : juce::String ((int) made.size()) + (made.size() == 1 ? " bloco, de um canal só"_t : " blocos, um por canal"_t)
                                             + ": apague, mova ou apare o de cada canal para montar o arranjo (Ctrl+Z desfaz)."_t,
                  problem.isNotEmpty());

    repaint();
}

void PlaylistGrid::showPatternMenu (const juce::String& id)
{
    const auto& p = app.getModel().get();
    const auto* item = modelItem (id);
    const auto* pat = item != nullptr && item->kind == "pattern" ? p.findPattern (item->ref) : nullptr;

    if (pat == nullptr)
        return;

    // o botão direito na grade apaga (como no FL), então o menu abre pela setinha do cabeçalho, como no áudio
    const auto targets = patternTargets (id);
    const juce::Component::SafePointer<PlaylistGrid> safe (this);
    juce::PopupMenu menu, only;
    int nextId = 1;

    auto addChannel = [&] (const juce::String& text, const juce::String& channel)
    {
        juce::PopupMenu::Item entry (text);
        entry.itemID = nextId++;
        entry.isTicked = item->channel == channel;
        entry.action = [safe, id, channel]
        {
            if (safe != nullptr)
                safe->setBlockChannel (id, channel);
        };
        only.addItem (std::move (entry));
    };

    addChannel ("Todos os canais", {});
    only.addSeparator();

    // os canais com notas ou passos no padrão (e o canal de agora, mesmo que o padrão já não tenha nada dele)
    for (auto& ch : p.channels)
        if (! ch.isAudio() && (pat->hasContent (ch.id) || ch.id == item->channel))
            addChannel (ch.name, ch.id);

    menu.addSectionHeader (targets.size() > 1 ? juce::String ((int) targets.size()) + " blocos de padrão selecionados"_t
                                              : "Bloco de padrão: "_t + pat->name);
    menu.addSubMenu ("Tocar só o canal"_t, only);

    juce::PopupMenu::Item split (targets.size() > 1 ? "Separar por canal (os selecionados)" : "Separar por canal (um bloco para cada canal)");
    split.itemID = nextId++;
    split.isEnabled = std::any_of (targets.begin(), targets.end(), [] (const PlaylistItem& i) { return i.channel.isEmpty() && ! i.locked; });
    split.action = [safe, id]
    {
        if (safe != nullptr)
            safe->splitByChannel (id);
    };
    menu.addItem (std::move (split));

    const auto* b = findBlock (id);
    const auto area = b != nullptr ? localAreaToGlobal (menuButtonBounds (*b).toNearestInt()) : juce::Rectangle<int>();
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetScreenArea (area).withMinimumWidth (240));
}

//==============================================================================
void PlaylistGrid::resized()
{
    const auto g = gridArea();
    vScroll.setBounds (getWidth() - scrollSize, g.getY(), scrollSize, g.getHeight());
    hScroll.setBounds (g.getX(), getHeight() - scrollSize, g.getWidth(), scrollSize);
    clampScroll();
    updateScrollBars();
}

void PlaylistGrid::clampScroll()
{
    const auto g = gridArea();
    const auto v = clamped ({ scrollTicks, scrollY, pxPerTick });
    scrollY = v.y;
    scrollTicks = v.scroll;
}

void PlaylistGrid::takeScrollBars()
{
    // A barra avisa por mensagem, depois. Sem buscar antes, o quadro que mexe na vista escrevia a posição velha por
    // cima e aquele passo do arrasto sumia (24/12: tocando, o primeiro arrasto da barra não pegou).
    hScroll.handleUpdateNowIfNeeded();
    vScroll.handleUpdateNowIfNeeded();
}

void PlaylistGrid::updateScrollBars()
{
    takeScrollBars();
    const juce::ScopedValueSetter<bool> guard (updatingScrollBars, true);
    const auto g = gridArea();
    vScroll.setRangeLimits (0.0, juce::jmax ((double) g.getHeight(), contentHeight()), juce::dontSendNotification);
    vScroll.setCurrentRange (scrollY, (double) g.getHeight(), juce::dontSendNotification);
    hScroll.setRangeLimits (0.0, (double) contentTicks(), juce::dontSendNotification);
    hScroll.setCurrentRange (scrollTicks, g.getWidth() / pxPerTick, juce::dontSendNotification);
    notifyViewChanged();
}

void PlaylistGrid::notifyViewChanged()
{
    // Rolou ou mudou o zoom: a automação embaixo acompanha. Sai daqui, de onde a vista muda (toda mudança de
    // scrollTicks e pxPerTick termina no updateScrollBars ou vem da barra de rolagem), e não mais do paint.
    if (onViewChanged && (scrollTicks != notifiedScroll || pxPerTick != notifiedZoom))
    {
        notifiedScroll = scrollTicks;
        notifiedZoom = pxPerTick;
        onViewChanged();
    }
}

void PlaylistGrid::scrollBarMoved (juce::ScrollBar* bar, double start)
{
    if (updatingScrollBars)
        return;

    settleDrag();
    gliding = followGlide = false;   // a barra na mão manda

    if (bar == &vScroll) scrollY = start;
    else                 scrollTicks = start;

    notifyViewChanged();
    repaintView();
}

//==============================================================================
void PlaylistGrid::paint (juce::Graphics& g)
{
    using namespace theme;
    g.fillAll (colour::background);

    const bool showPunch = punchOn || punchDrag != PunchEdge::none;
    const int shownIn = punchDrag != PunchEdge::none ? dragIn : punchIn;
    const int shownOut = punchDrag != PunchEdge::none ? dragOut : punchOut;

    const auto area = gridArea();
    const auto clip = area.toFloat();
    const int firstRow = yToTrack ((float) area.getY());
    const int lastRow = yToTrack ((float) area.getBottom() - 1.0f);

    // A agulha repinta uma coluna de 5 px a cada quadro: blocos, linhas e textos fora da parte suja ficam
    // de fora (o recorte já os escondia, mas o texto e as prévias custavam do mesmo jeito)
    const auto dirty = g.getClipBounds();
    const auto dirtyArea = dirty.getIntersection (area);
    laneSilences.assign (tracks.size(), {});

    picturesLeft = picturesPerPaint;
    hiddenDropped = false;
    pictureScale = g.getInternalContext().getPhysicalPixelScaleFactor();
    pictureWindow = getTopLevelComponent()->getLocalPoint (this, juce::Point<float>());

    for (int i = firstRow; i <= lastRow && i < (int) tracks.size(); ++i)
        laneSilences[(size_t) i] = laneSilence (tracks[(size_t) i].id);

    {
        juce::Graphics::ScopedSaveState state (g);
        g.reduceClipRegion (area);

        for (int i = firstRow; i <= lastRow && i < (int) tracks.size(); ++i)
        {
            if (hiddenLane (i))
                continue;

            const float y = trackToY (i);
            g.setColour (i % 2 == 0 ? colour::grid::laneEven : colour::grid::laneOdd);
            g.fillRect (juce::Rectangle<float> ((float) area.getX(), y, (float) area.getWidth(), (float) trackHeight));
            g.setColour (colour::grid::laneEdge);
            g.fillRect (juce::Rectangle<float> ((float) area.getX(), y + (float) trackHeight - 1.0f, (float) area.getWidth(), 1.0f));

            // as sub-raias dos takes (grupo aberto): um degrau abaixo das raias, para ler como "dentro"
            const int subs = juce::isPositiveAndBelow (i, (int) laneSubRows.size()) ? laneSubRows[(size_t) i] : 0;

            for (int k = 0; k < subs; ++k)
            {
                const float sy = y + (float) trackHeight + (float) (k * subRowHeight());
                g.setColour (colour::grid::rowOut);
                g.fillRect (juce::Rectangle<float> ((float) area.getX(), sy, (float) area.getWidth(), (float) subRowHeight()));
                g.setColour (colour::grid::laneEdge);
                g.fillRect (juce::Rectangle<float> ((float) area.getX(), sy + (float) subRowHeight() - 1.0f, (float) area.getWidth(), 1.0f));
            }
        }

        // compassos (de 4 em 4 mais fortes, a frase do trap) e, quando há espaço, tempos, passos e
        // as divisões do passo: a grade segue o zoom
        const auto m = meter();
        const int every = timegrid::visibleTicks (snapSetting, pxPerTick, m, spacing);
        const auto firstLine = juce::jmax ((juce::int64) 0, (juce::int64) std::floor (xToTick ((float) dirtyArea.getX() - 1.0f) / every));
        const auto lastLine = (juce::int64) std::ceil (xToTick ((float) dirtyArea.getRight() + 1.0f) / every);

        for (auto i = firstLine; i <= lastLine && ! dirtyArea.isEmpty(); ++i)
        {
            const auto tick = i * every;

            switch (timegrid::levelOf (tick, m))
            {
                case timegrid::Level::bar:   g.setColour ((tick / m.bar()) % 4 == 0 ? colour::textDim.withAlpha (0.3f) : colour::line); break;
                case timegrid::Level::beat:  g.setColour (colour::grid::beat); break;
                case timegrid::Level::step:  g.setColour (colour::grid::step); break;
                case timegrid::Level::fine:  g.setColour (colour::grid::fine); break;
            }

            g.fillRect (tickToX ((double) tick), (float) area.getY(), 1.0f, (float) area.getHeight());
        }

        const auto dirtyBlocks = dirtyArea.toFloat().expanded (1.0f);

        for (auto& b : blocks)
            if (blockBounds (b).intersects (clip) && blockBounds (b).intersects (dirtyBlocks))   // só o que a parte suja toca (Fluidez)
                b.takeRow ? paintTakePiece (g, b, clip) : paintBlock (g, b, clip);

        // os cortes de um grupo aberto: um fio que atravessa o comp e todas as sub-raias
        for (auto& group : openGroups)
        {
            std::set<int> cuts;
            int first = std::numeric_limits<int>::max(), lane = -1;

            for (auto& b : blocks)
            {
                if (b.takeRow && b.item.takeGroup == group)
                {
                    cuts.insert (b.item.start);
                    cuts.insert (b.item.end());
                    first = juce::jmin (first, b.item.start);
                    lane = b.trackIndex;
                }
            }

            if (lane < 0)
                continue;

            const int last = cuts.empty() ? first : *cuts.rbegin();
            const float top = trackToY (lane) + 2.0f, bottom = trackToY (lane) + laneSpan (lane) - 2.0f;
            g.setColour (colour::text.withAlpha (0.35f));

            for (int c : cuts)
                if (c != first && c != last)
                    g.fillRect (tickToX (c) - 0.5f, top, 1.0f, bottom - top);
        }

        // punch: o trecho onde a gravação vale, em vermelho funcional bem leve, com as duas pontas
        if (showPunch)
        {
            const float x1 = tickToX (shownIn), x2 = tickToX (shownOut);
            g.setColour (colour::meterHigh.withAlpha (0.05f));
            g.fillRect (juce::Rectangle<float> (x1, (float) area.getY(), x2 - x1, (float) area.getHeight()));
            g.setColour (colour::meterHigh.withAlpha (0.45f));
            g.fillRect (x1 - 0.5f, (float) area.getY(), 1.0f, (float) area.getHeight());
            g.fillRect (x2 - 0.5f, (float) area.getY(), 1.0f, (float) area.getHeight());
        }

        // seleção de tempo: a faixa clara por todas as raias, com as duas pontas
        if (! timeSelection.isEmpty())
        {
            const float x1 = tickToX (timeSelection.getStart()), x2 = tickToX (timeSelection.getEnd());
            g.setColour (colour::text.withAlpha (0.05f));
            g.fillRect (juce::Rectangle<float> (x1, (float) area.getY(), x2 - x1, (float) area.getHeight()));
            g.setColour (colour::textDim.withAlpha (0.6f));
            g.fillRect (x1 - 0.5f, (float) area.getY(), 1.0f, (float) area.getHeight());
            g.fillRect (x2 - 0.5f, (float) area.getY(), 1.0f, (float) area.getHeight());
        }

        // marcadores: um fio fino por todas as raias, onde a parte da música começa
        for (auto& mk : markers)
        {
            const float x = tickToX (mk.t);

            if (x >= (float) area.getX() - 1.0f && x <= (float) area.getRight() + 1.0f)
            {
                g.setColour (colour::textDim.withAlpha (0.28f));
                g.fillRect (x - 0.5f, (float) area.getY(), 1.0f, (float) area.getHeight());
            }
        }

        if ((drag == Drag::select || drag == Drag::zoomBox) && ! rubberBand.isEmpty())
        {
            g.setColour (colour::text.withAlpha (0.06f));
            g.fillRect (rubberBand);
            g.setColour (colour::textDim);
            g.drawRect (rubberBand, 1.0f);
        }

        // a tesoura mostra onde vai cortar
        if (tool == Tool::slice && clip.contains (hoverPos))
        {
            const float x = tickToX (drag == Drag::slice ? sliceTick : snapNearest (xToTick (hoverPos.x)));
            g.setColour (colour::signal.withAlpha (0.8f));
            g.fillRect (x - 0.5f, (float) area.getY(), 1.0f, (float) area.getHeight());
        }

        if (dragOver)
        {
            const int track = yToTrack ((float) dropPos.y);
            const float x = tickToX (snapDown (xToTick ((float) dropPos.x)));
            g.setColour (colour::signal);
            g.fillRect (x - 1.0f, trackToY (track), 2.0f, (float) trackHeight);
        }

        if (playhead >= 0.0)
        {
            g.setColour (colour::text);
            g.fillRect (tickToX (playhead) - 0.5f, (float) area.getY(), 1.5f, (float) area.getHeight());
        }
        else if (needle >= 0)
        {
            // a agulha parada: o play começa daqui (sem laranja, não está tocando)
            g.setColour (colour::textDim.withAlpha (0.4f));
            g.fillRect (tickToX (needle) - 0.5f, (float) area.getY(), 1.0f, (float) area.getHeight());
        }

        if (blocks.empty())
        {
            g.setColour (colour::textDim);
            g.setFont (font (15.0f));
            g.drawText ("Clique na grade para colocar \""_t + brushName + "\". Arraste arquivos de áudio do Explorer para criar clipes."_t,
                        area.withHeight (juce::jmin (area.getHeight(), 3 * trackHeight)).reduced (16, 0),
                        juce::Justification::centred);
        }
    }

    // régua
    const auto ruler = rulerArea();
    g.setColour (colour::panel);
    g.fillRect (ruler);
    g.setColour (colour::line);
    g.fillRect (ruler.getX(), ruler.getBottom() - 1, ruler.getWidth(), 1);

    {
        juce::Graphics::ScopedSaveState state (g);
        g.reduceClipRegion (ruler);

        const int barTicks = stepsPerBar * ticksPerStep;
        const float pxPerBar = (float) barTicks * pxPerTick;
        const int labelEvery = pxPerBar >= 36.0f ? 1 : (pxPerBar >= 18.0f ? 2 : (pxPerBar >= 9.0f ? 4 : 8));
        const auto dirtyRuler = dirty.getIntersection (ruler);
        // 190 px para trás: o número de um compasso pode ter andado para depois da bandeirinha de um marcador (até 140 px)
        const int firstBar = juce::jmax (0, (int) std::floor (xToTick ((float) dirtyRuler.getX() - 190.0f) / barTicks));
        const auto barFont = font (13.0f, Weight::medium);
        const int lastBar = (int) std::ceil (xToTick ((float) dirtyRuler.getRight() + 1.0f) / barTicks);

        for (int bar = firstBar; bar <= lastBar && ! dirtyRuler.isEmpty(); ++bar)
        {
            const float x = tickToX ((double) bar * barTicks);
            g.setColour (colour::textDim.withAlpha (0.6f));
            g.fillRect (x, (float) ruler.getBottom() - 10.0f, 1.0f, 9.0f);

            if (bar % labelEvery == 0)
            {
                // A bandeirinha de um marcador no começo do compasso cobria o número (revisão de 28/10): o número
                // passa para depois dela. Se não couber antes do número seguinte, fica só a bandeirinha.
                const auto text = juce::String (bar + 1);
                const float textWidth = labelFor (barLabels, text, barFont).width;
                float labelX = x + 4.0f;

                for (auto& mk : markers)
                    if (const auto flag = markerBounds (mk); flag.getX() < labelX + textWidth && flag.getRight() > labelX)
                        labelX = flag.getRight() + 4.0f;

                if (labelX + textWidth <= tickToX ((double) (bar + labelEvery) * barTicks) - 2.0f)
                {
                    g.setColour (colour::text);
                    g.setFont (barFont);
                    g.drawText (text, juce::Rectangle<float> (labelX, (float) ruler.getY(), textWidth + 4.0f, (float) ruler.getHeight() - 4.0f),
                                juce::Justification::centredLeft, false);
                }
            }
        }

        // de perto: o tempo ("3.2"), o passo ("3.2.4") e marquinhas nas divisões à vista
        timegrid::paintFineRuler (g, ruler, xToTick ((float) ruler.getX()), xToTick ((float) ruler.getRight()),
                                  timegrid::visibleTicks (snapSetting, pxPerTick, meter(), spacing), pxPerTick, meter(),
                                  [this] (double t) { return tickToX (t); }, font (11.0f), colour::textFaint, colour::textFaint.withAlpha (0.8f));

        if (showPunch)
        {
            // a faixa do punch no alto da régua, com as pontas de arrastar
            const float x1 = tickToX (shownIn), x2 = tickToX (shownOut);
            g.setColour (colour::meterHigh.withAlpha (0.9f));
            g.fillRoundedRectangle (juce::Rectangle<float> (x1, (float) ruler.getY() + 2.0f, x2 - x1, 4.0f), 2.0f);
            g.fillRect (juce::Rectangle<float> (x1 - 1.0f, (float) ruler.getY() + 2.0f, 2.0f, 12.0f));
            g.fillRect (juce::Rectangle<float> (x2 - 1.0f, (float) ruler.getY() + 2.0f, 2.0f, 12.0f));
        }

        if (! timeSelection.isEmpty())
        {
            const float x1 = tickToX (timeSelection.getStart()), x2 = tickToX (timeSelection.getEnd());
            g.setColour (colour::textDim.withAlpha (0.35f));
            g.fillRect (juce::Rectangle<float> (x1, (float) ruler.getBottom() - 7.0f, x2 - x1, 6.0f));
        }

        // marcadores: a bandeirinha com o nome, por cima do número do compasso
        for (auto& mk : markers)
        {
            const auto r = markerBounds (mk);

            if (! r.intersects (ruler.toFloat()))
                continue;

            g.setColour (colour::raisedHigh);
            g.fillRoundedRectangle (r, 3.0f);
            g.setColour (colour::text);
            g.fillRect (r.withWidth (2.0f));
            g.setFont (font (11.0f, Weight::semibold));
            g.drawText (mk.name, r.withTrimmedLeft (6.0f).withTrimmedRight (4.0f), juce::Justification::centredLeft, true);
        }

        if (playhead >= 0.0 || needle >= 0)
        {
            // tocando, o triângulo é branco; parado, é a agulha, em textDim
            const float x = tickToX (playhead >= 0.0 ? playhead : (double) needle);
            juce::Path marker;
            marker.addTriangle (x - 5.0f, (float) ruler.getY() + 3.0f, x + 5.0f, (float) ruler.getY() + 3.0f, x, (float) ruler.getY() + 11.0f);
            g.setColour (playhead >= 0.0 ? colour::text : colour::textDim);
            g.fillPath (marker);
        }
    }

    // raias
    const auto header = headerArea();
    g.setColour (colour::panel);
    g.fillRect (header);

    if (dirty.intersects (header))
    {
        headerScrollY = scrollY;
        juce::Graphics::ScopedSaveState state (g);
        g.reduceClipRegion (header);

        for (int i = firstRow; i <= lastRow && i < (int) tracks.size(); ++i)
        {
            if (hiddenLane (i))
                continue;

            const auto row = juce::Rectangle<float> (0.0f, trackToY (i), (float) headerWidth, (float) trackHeight);
            const auto& lane = tracks[(size_t) i];
            const int depth = juce::isPositiveAndBelow (i, (int) laneDepth.size()) ? juce::jmin (4, laneDepth[(size_t) i]) : 0;
            const bool folder = juce::isPositiveAndBelow (i, (int) laneIsFolder.size()) && laneIsFolder[(size_t) i] != 0;

            // a cor da raia (bloco 4): uma faixa na beira, como a etiqueta de cor do FL
            if (lane.colour.isNotEmpty())
            {
                g.setColour (theme::fromHex (lane.colour));
                g.fillRect (row.withWidth (4.0f).reduced (0.0f, 1.0f));
            }

            // o mudo da raia: o ponto cheio toca, o vazado está mudo, o apagado não toca por causa do solo de outra
            // raia; com solo, um S ao lado (clique = mudo, Ctrl+clique = solo)
            {
                const auto dot = laneLed (i).reduced (2.0f);
                const bool sounds = laneSilences[(size_t) i].isEmpty();

                if (lane.muted)
                {
                    g.setColour (colour::textFaint);
                    g.drawEllipse (dot.reduced (0.6f), 1.2f);
                }
                else
                {
                    g.setColour (sounds ? colour::text : colour::textFaint.withAlpha (0.5f));
                    g.fillEllipse (dot);
                }

                if (lane.solo)
                {
                    g.setColour (colour::text);
                    g.setFont (font (type::small, Weight::semibold));
                    g.drawText ("S", laneLed (i).translated (-14.0f, 0.0f), juce::Justification::centred, false);
                }
            }

            g.setColour (colour::textDim);
            g.setFont (font (12.0f));
            g.drawText (juce::String (i + 1), row.withWidth (30.0f), juce::Justification::centred, false);
            g.setColour (colour::text);
            g.setFont (font (14.0f, Weight::medium));

            // a raia que grava (a entrada escolhida no cabeçalho): o nome sobe e a entrada aparece embaixo,
            // com o ponto do armar em vermelho quando a trilha dela está armada
            const auto* recordTrack = app.getModel().get().findMixer (tracks[(size_t) i].recordTrack);
            auto nameRow = row.withTrimmedLeft (30.0f).withTrimmedRight (lane.solo ? 44.0f : 30.0f);   // o ponto (e o S) à direita

            // pastas (04/12): as raias de dentro recuam 10 px por nível, com um fio por nível; a pasta mostra a
            // seta (clique recolhe e expande) e o ícone de pasta
            if (depth > 0)
            {
                g.setColour (colour::line);

                for (int k = 0; k < depth; ++k)
                    g.fillRect (row.getX() + 31.0f + 10.0f * (float) k, row.getY() + 3.0f, 1.0f, row.getHeight() - 6.0f);

                nameRow.removeFromLeft (10.0f * (float) depth);
                g.setColour (colour::text);
            }

            if (folder)
            {
                const auto fold = laneFold (i);
                icons::draw (g, lane.collapsed ? Icon::chevronRight : Icon::chevronDown, fold.reduced (2.0f), colour::text);
                icons::draw (g, Icon::folder, fold.withX (fold.getRight() + 1.0f), colour::textDim);
                nameRow.removeFromLeft (31.0f);
                g.setColour (colour::text);
                g.setFont (font (14.0f, Weight::medium));
            }

            if (recordTrack != nullptr)
            {
                const auto* rec = app.recorder();
                const auto input = rec == nullptr ? juce::String()
                                 : rec->settings().stereo ? "Entradas "_t + juce::String (rec->settings().firstInput + 1) + " e "
                                                                + juce::String (rec->settings().firstInput + 2)
                                                          : "Entrada "_t + juce::String (rec->settings().firstInput + 1);
                const auto sub = nameRow.removeFromBottom (nameRow.getHeight() * 0.42f);
                const auto dot = sub.withWidth (sub.getHeight()).reduced (sub.getHeight() * 0.3f);
                g.setColour (recordTrack->armed ? colour::meterHigh : colour::textFaint);
                g.fillEllipse (dot);
                g.setColour (colour::textDim);
                g.setFont (font (type::small));
                g.drawText (recordTrack->armed ? input : "não armada"_t, sub.withTrimmedLeft (sub.getHeight()), juce::Justification::centredLeft, true);
                g.setColour (colour::text);
                g.setFont (font (14.0f, Weight::medium));
            }

            g.drawFittedText (tracks[(size_t) i].name, nameRow.toNearestInt(),
                              recordTrack != nullptr ? juce::Justification::bottomLeft : juce::Justification::centredLeft, 1, 0.85f);
            g.setColour (colour::line);
            g.fillRect (row.withTop (row.getBottom() - 1.0f));

            // as sub-raias dos takes: recuo de 12 px, um fio ligando à raia de cima e o "Take 1", "Take 2"...
            const int subs = juce::isPositiveAndBelow (i, (int) laneSubRows.size()) ? laneSubRows[(size_t) i] : 0;

            for (int k = 0; k < subs; ++k)
            {
                const auto sub = juce::Rectangle<float> (0.0f, row.getBottom() + (float) (k * subRowHeight()), (float) headerWidth, (float) subRowHeight());
                g.setColour (colour::grid::rowOut);
                g.fillRect (sub);
                g.setColour (colour::line);
                g.fillRect (sub.getX() + 18.0f, sub.getY(), 1.0f, k + 1 == subs ? sub.getHeight() * 0.5f : sub.getHeight());
                g.fillRect (sub.getX() + 18.0f, sub.getCentreY(), 8.0f, 1.0f);
                g.setColour (colour::textDim);
                g.setFont (font (type::small));
                g.drawText ("Take "_t + juce::String (k + 1), sub.withTrimmedLeft (30.0f), juce::Justification::centredLeft, false);
                g.setColour (colour::line);
                g.fillRect (sub.withTop (sub.getBottom() - 1.0f));
            }
        }
    }

    g.setColour (colour::line);
    g.fillRect (header.getRight() - 1, header.getY(), 1, header.getHeight());

    // cantos
    g.setColour (colour::panel);
    g.fillRect (0, 0, headerWidth, rulerHeight);
    g.fillRect (0, getHeight() - scrollSize, headerWidth, scrollSize);
    g.fillRect (getWidth() - scrollSize, 0, scrollSize, rulerHeight);
    g.setColour (colour::textDim);
    g.setFont (font (13.0f));
    g.drawText ("Raias", juce::Rectangle<int> (12, 0, headerWidth - 12, rulerHeight), juce::Justification::centredLeft);

    if (dragOver)
    {
        g.setColour (colour::signal);
        g.drawRect (getLocalBounds(), 2);
    }
}

PlaylistGrid::PictureSpot PlaylistGrid::pictureSpot (juce::Rectangle<float> notes) const
{
    // A imagem começa num pixel inteiro da tela: começando no meio de um, as notas borravam para os lados. Conta a
    // partir da janela: a 125 %, a grade em y = 41 já começa no meio de um pixel.
    PictureSpot spot;
    auto split = [this] (float at, float window, float& origin, int& phase)
    {
        const double px = std::round ((at + window) * (double) pictureScale * 64.0) / 64.0, whole = std::floor (px);
        origin = (float) (whole / pictureScale - window);
        phase = juce::roundToInt ((px - whole) * 64.0);
    };
    split (notes.getX(), pictureWindow.x, spot.origin.x, spot.phase.first);
    split (notes.getY(), pictureWindow.y, spot.origin.y, spot.phase.second);
    spot.size = { std::round (notes.getWidth() * 64.0f) / 64.0f, std::round (notes.getHeight() * 64.0f) / 64.0f };
    return spot;
}

void PlaylistGrid::dropHiddenPictures()
{
    if (std::exchange (hiddenDropped, true))
        return;

    std::set<const Picture*> shown;

    for (auto& b : blocks)
    {
        const auto r = blockBounds (b);

        if (b.audio || b.takeRow || ! r.intersects (gridArea().toFloat()))
            continue;

        if (const auto pv = previews.find (previewKeyOf (b.item)); pv != previews.end())
            if (const auto cut = pv->second.pictures.find ({ b.item.patternOffset, b.item.length }); cut != pv->second.pictures.end())
                if (const auto it = cut->second.find (pictureSpot (noteArea (r.reduced (0.5f, 0.0f), juce::jmin (17.0f, r.getHeight() * 0.4f))).phase); it != cut->second.end())
                    shown.insert (&it->second);
    }

    for (auto& [key, preview] : previews)
        for (auto& [cut, phases] : preview.pictures)
            for (auto it = phases.begin(); it != phases.end();)
            {
                if (shown.count (&it->second) != 0)
                {
                    ++it;
                    continue;
                }

                pictureBytes -= it->second.bytes();
                it = phases.erase (it);
            }
}

void PlaylistGrid::paintBlock (juce::Graphics& g, const Block& b, juce::Rectangle<float> clip)
{
    using namespace theme;
    const auto r = blockBounds (b).reduced (0.5f, 0.0f);
    const bool isSelected = selection.count (b.item.id) != 0;
    const bool live = liveItems.contains (b.item.id);
    const bool moving = gliding || b.slideX != 0.0f || b.slideY != 0.0f || b.slideW != 0.0f;   // só no caminho vale a folga; parado sai exato

    g.setColour (b.audio ? colour::panel : colour::raised);
    g.fillRoundedRectangle (r, 3.0f);

    const float headH = juce::jmin (17.0f, r.getHeight() * 0.4f);
    const auto head = r.withHeight (headH);
    g.setColour (b.audio ? colour::grid::clipHead : colour::raisedHigh);
    g.fillRoundedRectangle (head, 3.0f);
    g.fillRect (head.withTrimmedTop (headH * 0.5f));

    // áudio: a setinha do menu do bloco (fita, voltar ao ×1) antes do nome
    auto nameArea = head.reduced (6.0f, 0.0f);

    if (const auto menuButton = menuButtonBounds (b); ! menuButton.isEmpty())
    {
        icons::draw (g, Icon::chevronDown, menuButton.withSizeKeepingCentre (10.0f, 10.0f), colour::textDim);
        nameArea.setLeft (menuButton.getRight() + 2.0f);
    }

    // bloco por canal (16/11): a pílula fina com a cor do canal antes do nome, como na placa do nome do rack
    if (b.single && nameArea.getWidth() > 24.0f)
    {
        const juce::Rectangle<float> pillOfChannel (nameArea.getX(), head.getY() + 3.0f, 3.0f, juce::jmax (2.0f, headH - 6.0f));
        g.setColour (b.stripe);
        g.fillRoundedRectangle (pillOfChannel, 1.5f);
        nameArea.setLeft (pillOfChannel.getRight() + 4.0f);
    }

    // o esticar no fim do cabeçalho ("×1,50", e "fita" se o tom vai junto), e o ganho do bloco ("+3,0 dB")
    // voz na playlist (27/10): o tom do bloco ("+2 st") e o "inv" do invertido também
    const bool gained = b.audio && b.item.gainDb != 0.0f;
    const bool voiced = b.audio && (b.item.pitch != 0.0f || b.item.reversed || b.item.pan != 0.0f);
    const bool stretched = (b.audio && (b.item.stretch != 1.0 || gained || voiced)) || b.item.locked;
    auto pitchText = [] (float st) { return juce::String (st > 0.0f ? "+" : "") + juce::String (st, 2).trimCharactersAtEnd ("0").trimCharactersAtEnd (".").replaceCharacter ('.', ',') + " st"; };
    const auto stretchText = ((b.audio && b.item.stretch != 1.0 ? stretchLabel (b.item.stretch) + (b.item.tape ? " fita" : "") : juce::String())
                             + (gained ? (b.item.stretch != 1.0 ? "  " : "") + juce::String (b.item.gainDb > 0.0f ? "+" : "")
                                             + juce::String (b.item.gainDb, 1).replaceCharacter ('.', ',') + " dB"
                                       : juce::String())
                             + (b.audio && b.item.pitch != 0.0f ? "  " + pitchText (b.item.pitch) : juce::String())
                             + (b.audio && b.item.reversed ? "  inv" : "")
                             // playlist fatia 6: o pan do bloco ("E 30", "D 30") e a trava
                             + (b.audio && b.item.pan != 0.0f ? juce::String (b.item.pan < 0.0f ? "  E " : "  D ")
                                                                    + juce::String (juce::roundToInt (std::abs (b.item.pan) * 100.0f))
                                                              : juce::String())
                             + (b.item.locked ? "  trava"_t : juce::String())).trim();

    // takes: a pílula "3 takes" (fundo raised, seta de abrir; aberta, a pílula de escolhido)
    const auto pill = pillBounds (b);

    if (! pill.isEmpty())
    {
        const bool open = openGroups.count (b.item.takeGroup) != 0;
        const bool over = pill.contains (hoverPos);
        g.setColour (open ? colour::raisedHigh.brighter (0.08f) : over ? colour::raisedHigh : colour::raised);
        g.fillRoundedRectangle (pill, pill.getHeight() * 0.5f);
        icons::draw (g, open ? Icon::chevronDown : Icon::chevronRight, pill.withWidth (pill.getHeight()).reduced (3.0f),
                     over || open ? colour::text : colour::textDim);
        g.setColour (over || open ? colour::text : colour::textDim);
        g.setFont (font (11.0f, Weight::medium));
        g.drawText (juce::String (groupTakes[b.item.takeGroup]) + " takes", pill.withTrimmedLeft (pill.getHeight() - 1.0f),
                    juce::Justification::centredLeft, false);
        nameArea.setRight (pill.getX() - 4.0f);
    }

    const bool pillAlone = onlyPill (r, pill);

    // As marcas ("+2 st  trava") reservam a largura delas, não 52 px fixos, e só aparecem se o nome ainda couber (ao
    // menos 40 px dele): num bloco curto o nome ganha. Antes, "voz-curvas +2 st" virava "…" (revisão de 28/10).
    const auto nameFont = font (12.5f, Weight::semibold), badgeFont = font (11.0f, Weight::medium);
    const float badgeWidth = stretched ? juce::GlyphArrangement::getStringWidth (badgeFont, stretchText) : 0.0f;
    const auto& label = labelFor (blockLabels, b.name, nameFont);
    const float nameWidth = label.width;
    const bool showBadge = stretched && ! b.item.muted && ! pillAlone
                           && nameArea.getWidth() - badgeWidth - 6.0f >= juce::jmin (nameWidth, 40.0f);

    if (! pillAlone)
    {
        g.setColour (colour::text);
        const auto space = nameArea.withTrimmedRight (showBadge ? badgeWidth + 6.0f : 0.0f).getIntersection (clip);

        if (nameWidth <= space.getWidth())
        {
            if (g.clipRegionIntersects (space.getSmallestIntegerContainer()))
                label.glyphs.draw (g, juce::AffineTransform::translation (space.getX(), space.getCentreY() + nameFont.getAscent() - nameFont.getHeight() * 0.5f));
        }
        else
        {
            // cortado com reticências: no zoom a largura anda de 6 em 6 px, para não montar o texto de novo a cada quadro
            g.setFont (nameFont);
            g.drawText (b.name, moving ? space.withWidth (std::floor (space.getWidth() / 6.0f) * 6.0f) : space, juce::Justification::centredLeft, true);
        }
    }

    if (showBadge)
    {
        g.setColour (colour::textDim);
        g.setFont (badgeFont);
        g.drawText (stretchText, nameArea.getIntersection (clip), juce::Justification::centredRight, false);
    }

    const auto body = noteArea (r, headH);

    {
        std::optional<juce::Graphics::ScopedSaveState> state;

        if (b.audio)
        {
            state.emplace (g);
            g.reduceClipRegion (body.getIntersection (clip).toNearestInt());
        }

        if (! b.audio)
        {
            if (auto it = previews.find (previewKeyOf (b.item)); it != previews.end() && it->second.lengthTicks > 0)
            {
                auto& pv = it->second;

                // o bloco cortado ou deslizado começa no meio do padrão (patternOffset)
                const int offset = b.item.patternOffset;

                const auto spot = pictureSpot (body);
                const auto origin = spot.origin, size = spot.size;
                const double scale = pictureScale, phaseX = spot.phase.first / 64.0, phaseY = spot.phase.second / 64.0;

                // A borda no pixel inteiro, contada do canto do miolo: a conta pela posição na tela arredondava blocos iguais
                // para lados diferentes. O miolo também corta aqui, e não no recorte da placa, que arredonda à parte.
                auto edgeX = [&] (double local) { return (float) (origin.x + std::ceil (phaseX + local * scale - 0.5) / scale); };
                auto edgeY = [&] (double local) { return (float) (origin.y + std::ceil (phaseY + local * scale - 0.5) / scale); };
                // Com um retângulo de menos de 1 pixel na lista, o JUCE desiste no meio e pinta todos de novo por cima: a nota de
                // 1 pixel que a conta deixava em 0,9999 mudava a cor onde as notas se sobrepõem. A folga não chega a aparecer.
                const float slack = 1.0f / (512.0f * pictureScale);
                auto box = [&] (double left, double top, double right, double bottom)
                {
                    return juce::Rectangle<float>::leftTopRightBottom (edgeX (left), edgeY (top), edgeX (right) + slack, edgeY (bottom) + slack);
                };
                const auto inside = box (0.0, 0.0, size.x, size.y);
                auto localX = [&] (int tick) { return (tick - b.item.start) * (double) pxPerTick - 3.5; };   // o miolo começa 3,5 px depois do bloco

                auto drawNotes = [&] (juce::Graphics& to, juce::Rectangle<float> dirty)
                {
                    to.setColour (colour::textDim.withAlpha (0.85f));
                    juce::RectangleList<float> marks;

                    for (int rep = offset / pv.lengthTicks; rep * pv.lengthTicks < offset + b.item.length; ++rep)
                    {
                        const int base = b.item.start - offset + rep * pv.lengthTicks;

                        if (edgeX (localX (base)) > dirty.getRight())
                            break;

                        if (edgeX (localX (base + pv.lengthTicks)) < dirty.getX())
                            continue;

                        if (base > b.item.start)
                        {
                            to.setColour (colour::shade.withAlpha (0.6f));
                            to.fillRect (juce::Rectangle<float> ((float) (origin.x + phaseX / scale + localX (base)), inside.getY(), 1.0f, inside.getHeight()).getIntersection (inside));
                            to.setColour (colour::textDim.withAlpha (0.85f));
                        }

                        for (auto& m : pv.marks)
                        {
                            const int t = base + m.start;

                            if (t < b.item.start || t >= b.item.end())
                                continue;

                            const double x = localX (t), y = m.y * (double) size.y;
                            const double w = juce::jmax (1.5, m.length * (double) pxPerTick), h = juce::jmax (1.5, m.h * (double) size.y - 0.5);
                            const auto note = box (x, y, x + w, y + h).getIntersection (inside);

                            if (juce::jmin (note.getWidth(), note.getHeight()) > 2.0f * slack && note.getX() <= dirty.getRight() && note.getRight() >= dirty.getX())
                                marks.addWithoutMerging (note);
                        }
                    }

                    to.fillRectList (marks);   // de uma vez: um retângulo por nota era uma chamada ao driver por nota
                };

                // Leva 53: as notas eram quase todo o quadro (32 mil retângulos com 340 blocos à vista). O miolo vira uma
                // imagem, a mesma para os blocos iguais na mesma fase; no movimento serve a de outra fase ou de outro zoom,
                // esticada, e ao parar cada bloco volta a ter a exata.
                const int w = (int) std::ceil (size.x * scale) + 1, h = (int) std::ceil (size.y * scale) + 1;

                // numa tela por software (uma foto da janela), cada imagem voltaria da placa: o zoom saía pior que nota por nota
                const bool software = dynamic_cast<juce::LowLevelGraphicsSoftwareRenderer*> (&g.getInternalContext()) != nullptr;

                // onde esticar sai caro, o bloco que muda de largura sai nota por nota, sem imagem nova até parar
                const bool direct = ! stretchPictures && (b.slideW != 0.0f || (gliding && ! juce::exactlyEqual (pxPerTick, goal.px)));

                if (software || direct || w > widestPicture)   // shortcut: bloco mais largo que duas telas desenha nota por nota; dividir em pedaços se pesar
                {
                    drawNotes (g, g.getClipBounds().toFloat());
                }
                else if (! body.isEmpty())
                {
                    auto& phases = pv.pictures[{ offset, b.item.length }];
                    auto fits = [&] (const Picture& p)
                    {
                        // sem a cópia na memória (abaixo), a placa que caiu leva a imagem junto: refaz
                        const auto* backup = p.image.getPixelData()->getBackupExtensions();
                        const bool lost = backup != nullptr && backup->needsBackup() && ! backup->canBackup();
                        return ! lost && juce::approximatelyEqual (p.scale, pictureScale) && juce::exactlyEqual (p.size.y, size.y)
                               && p.ink == colour::textDim && p.seam == colour::shade;
                    };
                    const auto own = phases.find (spot.phase);
                    const bool sharp = own != phases.end() && fits (own->second) && juce::exactlyEqual (own->second.size.x, size.x);
                    const Picture* pic = own != phases.end() ? &own->second : phases.empty() ? nullptr : &phases.begin()->second;
                    const float stretch = pic != nullptr ? size.x / pic->size.x : 0.0f;
                    // sem esticar, a de outra fase só serve rolando: parado, o bloco que espera a vez sai nota por nota, igual à imagem que vem
                    const bool close = stretchPictures ? stretch > 0.5f && stretch < 2.0f : moving && juce::exactlyEqual (stretch, 1.0f);
                    bool usable = sharp || (pic != nullptr && close && fits (*pic));

                    if (! sharp && ! (moving && usable))
                    {
                        const size_t needed = (size_t) w * (size_t) h * 4;
                        const size_t replaced = own != phases.end() ? own->second.bytes() : 0;
                        auto room = [&] { return pictureBytes - replaced + needed <= pictureLimit; };

                        if (! room())
                        {
                            dropHiddenPictures();   // a deste bloco, à vista, fica
                            pic = own != phases.end() ? &own->second : nullptr;
                            usable = false;
                        }

                        if (! room())
                        {
                            if (own != phases.end())   // não cabe: sai nota por nota, e a velha dá lugar às outras
                            {
                                pictureBytes -= replaced;
                                phases.erase (own);
                            }
                        }
                        else if (picturesLeft > 0)
                        {
                            --picturesLeft;
                            ++picturesMade;
                            // Sem a cópia de volta para a memória, que espera a placa a cada imagem. Na placa, e não na memória:
                            // o desenho por software sai diferente das notas uma a uma, e trocar um pelo outro piscaria
                            Picture made { juce::Image (juce::Image::ARGB, w, h, true, juce::NativeImageType()), size, pictureScale, colour::textDim, colour::shade };
                            made.image.setBackupEnabled (false);
                            {
                                juce::Graphics to (made.image);
                                to.addTransform (juce::AffineTransform::translation (-origin.x, -origin.y).scaled (pictureScale));
                                drawNotes (to, to.getClipBounds().toFloat());
                            }

                            // as de outro zoom, outro tema ou outra escala não servem mais a ninguém
                            for (auto old = phases.begin(); old != phases.end();)
                            {
                                if (old->first != spot.phase && fits (old->second) && juce::exactlyEqual (old->second.size.x, size.x))
                                {
                                    ++old;
                                    continue;
                                }

                                pictureBytes -= old->second.bytes();
                                old = phases.erase (old);
                            }

                            pictureBytes += needed;
                            pic = &(phases[spot.phase] = std::move (made));
                            usable = true;
                        }
                        else
                        {
                            picturesPending = true;   // a que houver, esticada, até chegar a vez dela
                        }
                    }

                    if (usable)
                    {
                        g.setOpacity (1.0f);
                        g.drawImageTransformed (pic->image, juce::AffineTransform::scale (size.x / pic->size.x / pictureScale, 1.0f / pictureScale)
                                                               .translated (origin.x, origin.y));
                    }
                    else
                    {
                        drawNotes (g, g.getClipBounds().toFloat());
                    }
                }
            }
        }
        else if (auto it = thumbs.find (thumbKeyOf (b.item)); it != thumbs.end() && it->second.thumbnail != nullptr
                                                              && it->second.thumbnail->getTotalLength() > 0.0)
        {
            // só o pedaço à vista: de perto, um clipe longo passa de 100 mil pixels de largura. Esticado, a onda
            // acompanha: cada segundo da playlist mostra 1 / stretch do arquivo.
            const auto shown = body.getIntersection (clip).toNearestInt();
            auto secondsAt = [&] (int x) { return b.item.offsetSeconds + b.item.fileSeconds (ticksToSeconds (xToTick ((float) x - b.slideX) - b.item.start)); };

            g.setColour (colour::textDim);

            if (! shown.isEmpty() && b.item.reversed)
            {
                // invertido (voz na playlist, 27/10): o offset conta no arquivo invertido; a onda do original, espelhada
                const double total = it->second.seconds;
                juce::Graphics::ScopedSaveState mirrored (g);
                g.addTransform (juce::AffineTransform::scale (-1.0f, 1.0f).translated ((float) (shown.getX() + shown.getRight()), 0.0f));
                it->second.thumbnail->drawChannels (g, shown, juce::jmax (0.0, total - secondsAt (shown.getRight())),
                                                    juce::jmax (0.0, total - secondsAt (shown.getX())), 0.95f);
            }
            else if (! shown.isEmpty())
                it->second.thumbnail->drawChannels (g, shown, secondsAt (shown.getX()), secondsAt (shown.getRight()), 0.95f);

            // depois do fim do arquivo o bloco segue em silêncio, como uma janela: uma linha marca onde o áudio acaba
            const double fileEnd = b.item.start + secondsToTicks ((it->second.seconds - b.item.offsetSeconds) * b.item.stretch, bpm);

            if (it->second.seconds > 0.0 && fileEnd < b.item.end())
            {
                const float x = tickToX (fileEnd) + b.slideX;
                g.setColour (colour::background.withAlpha (0.35f));
                g.fillRect (juce::Rectangle<float> (x, body.getY(), body.getRight() - x, body.getHeight()).getIntersection (clip));
                g.setColour (colour::textFaint);
                g.fillRect (x, body.getY(), 1.0f, body.getHeight());
            }
        }
        else
        {
            g.setColour (colour::textDim);
            g.setFont (font (12.0f));
            g.drawText (thumbs.count (thumbKeyOf (b.item)) != 0 && thumbs.at (thumbKeyOf (b.item)).missing ? "arquivo não encontrado"_t : "carregando"_t,
                        body, juce::Justification::centredLeft, true);
        }
    }

    // fades: a sombra por cima da onda e a reta do volume; com o mouse no bloco, as alças
    if (b.audio && b.item.takeGroup.isEmpty() && ! b.takeRow)
    {
        // Voz na playlist (27/10): a linha segue a curva de cada fade, e o crossfade automático (dois áudios
        // sobrepostos na raia) aparece em destaque, com a curva de mesma potência que o motor usa
        const auto fadeBody = r.withTrimmedTop (headH);
        const auto cross = crossfades.count (b.item.id) != 0 ? crossfades.at (b.item.id) : playlistedit::Crossfade();
        const bool autoIn = cross.in > b.item.fadeIn, autoOut = cross.out > b.item.fadeOut;
        const float in = juce::jlimit (0.0f, fadeBody.getWidth(), (float) (secondsToTicks (juce::jmax (b.item.fadeIn, cross.in), bpm) * pxPerTick));
        const float out = juce::jlimit (0.0f, fadeBody.getWidth(), (float) (secondsToTicks (juce::jmax (b.item.fadeOut, cross.out), bpm) * pxPerTick));

        for (int side = 0; side < 2; ++side)
        {
            const float w = side == 0 ? in : out;

            if (w <= 0.5f)
                continue;

            const bool automatic = side == 0 ? autoIn : autoOut;
            const int curve = automatic ? (int) fadeCurveConvex : side == 0 ? b.item.fadeInCurve : b.item.fadeOutCurve;
            const float x0 = side == 0 ? fadeBody.getX() : fadeBody.getRight(), dir = side == 0 ? 1.0f : -1.0f;
            juce::Path line, shade;
            const int steps = juce::jlimit (2, 48, (int) (w / 3.0f));

            for (int i = 0; i <= steps; ++i)
            {
                const float alpha = (float) i / (float) steps;
                const float y = fadeBody.getBottom() - playlistedit::fadeCurveGain (curve, alpha) * fadeBody.getHeight();
                const float x = x0 + dir * alpha * w;

                if (i == 0)
                    line.startNewSubPath (x, y);
                else
                    line.lineTo (x, y);
            }

            shade = line;
            shade.lineTo (x0 + dir * w, fadeBody.getY());
            shade.lineTo (x0, fadeBody.getY());
            shade.closeSubPath();
            g.setColour (colour::shade.withAlpha (0.45f));
            g.fillPath (shade);
            g.setColour (automatic ? colour::signal : colour::textDim);
            g.strokePath (line, juce::PathStrokeType (automatic ? 1.5f : 1.0f));
        }

        // curva de ganho no bloco (10/12): a linha de -60 a +6 dB por cima da onda, com os pontos
        if (! b.item.gainCurve.empty())
        {
            const double msToPx = secondsToTicks (0.001, bpm) * pxPerTick;
            auto yOf = [&fadeBody] (float db) { return fadeBody.getBottom() - (db - minGainCurveDb) / (maxGainCurveDb - minGainCurveDb) * fadeBody.getHeight(); };
            const auto& pts = b.item.gainCurve;
            juce::Path line;
            line.startNewSubPath (fadeBody.getX(), yOf (pts.front().v));

            for (auto& pt : pts)
                line.lineTo (fadeBody.getX() + (float) (pt.t * msToPx), yOf (pt.v));

            line.lineTo (fadeBody.getRight(), yOf (pts.back().v));
            g.setColour (colour::signal);
            g.strokePath (line, juce::PathStrokeType (1.5f));

            for (auto& pt : pts)
                g.fillEllipse (juce::Rectangle<float> (5.0f, 5.0f).withCentre ({ fadeBody.getX() + (float) (pt.t * msToPx), yOf (pt.v) }));
        }

        if (r.contains (hoverPos))
        {
            const auto h = handlesOf (b);
            g.setColour (colour::text);

            if (! h.fadeIn.isEmpty())
            {
                g.fillRect (h.fadeIn.withSizeKeepingCentre (6.0f, 6.0f).withY (r.getY() + 2.0f));
                g.fillRect (h.fadeOut.withSizeKeepingCentre (6.0f, 6.0f).withY (r.getY() + 2.0f));
                g.fillRoundedRectangle (h.gain.withSizeKeepingCentre (14.0f, 4.0f), 2.0f);
            }
        }
    }

    // a prévia do "tirar silêncio e respiração" (voz na playlist, 27/10): o que sairia, em vermelho
    if (b.audio && b.item.id == silenceItem)
    {
        const auto quietBody = r.withTrimmedTop (headH);

        for (auto& q : silenceRegions)
        {
            const auto part = juce::Rectangle<float>::leftTopRightBottom (tickToX (q.getStart()), quietBody.getY(), tickToX (q.getEnd()), quietBody.getBottom())
                                  .getIntersection (quietBody);
            g.setColour (colour::meterHigh.withAlpha (0.28f));
            g.fillRect (part);
            g.setColour (colour::meterHigh.withAlpha (0.8f));
            g.fillRect (part.withHeight (2.0f));
        }
    }

    if (auto silence = b.item.muted ? juce::String ("mudo") : juce::isPositiveAndBelow (b.trackIndex, (int) laneSilences.size()) ? laneSilences[(size_t) b.trackIndex] : juce::String(); silence.isNotEmpty())
    {
        if (silence.length() > 4 && nameArea.getWidth() < 170.0f)
            silence = "mudo";   // bloco estreito: o aviso curto, para não cobrir o nome

        // mudo (o bloco, ou a raia inteira, ou fora do solo): o bloco apaga e ganha o aviso na cabeça
        g.setColour (colour::background.withAlpha (0.55f));
        g.fillRoundedRectangle (r, 3.0f);
        g.setColour (colour::textFaint);
        g.setFont (font (11.0f, Weight::medium));
        g.drawText (stretched ? silence + "  " + stretchText : silence, nameArea.getIntersection (clip),
                    juce::Justification::centredRight, false);
    }

    g.setColour (isSelected ? colour::text : colour::line);
    g.drawRoundedRectangle (r.reduced (0.5f), 3.0f, isSelected ? 1.5f : 1.0f);

    if (live)
    {
        g.setColour (colour::signal);
        g.fillRect (r.withHeight (2.5f).reduced (2.0f, 0.0f));
    }
}

void PlaylistGrid::paintTakePiece (juce::Graphics& g, const Block& b, juce::Rectangle<float> clip)
{
    // O que toca fica claro (raisedHigh, onda branca, a faixa do nome); os outros, apagados (sem fundo, onda
    // em textFaint). Com o mouse num apagado, o fundo acende pela metade: um clique escolhe ele.
    using namespace theme;
    const auto r = blockBounds (b).reduced (0.5f, 0.0f);
    const bool playing = ! b.item.muted;
    const bool over = ! playing && r.contains (hoverPos);

    if (playing || over)
    {
        g.setColour (colour::raisedHigh.withAlpha (playing ? 1.0f : 0.5f));
        g.fillRoundedRectangle (r, 3.0f);
    }

    float headH = 0.0f;

    if (playing)
    {
        headH = juce::jmin (11.0f, r.getHeight() * 0.35f);
        g.setColour (colour::grid::clipHead);
        g.fillRoundedRectangle (r.withHeight (headH), 3.0f);
        g.fillRect (r.withHeight (headH).withTrimmedTop (headH * 0.5f));
    }

    if (auto it = thumbs.find (thumbKeyOf (b.item)); it != thumbs.end() && it->second.thumbnail != nullptr && it->second.thumbnail->getTotalLength() > 0.0)
    {
        const auto body = r.withTrimmedTop (headH).reduced (3.0f, 2.0f);
        const auto shown = body.getIntersection (clip).toNearestInt();
        auto secondsAt = [&] (int x) { return b.item.offsetSeconds + b.item.fileSeconds (ticksToSeconds (xToTick ((float) x) - b.item.start)); };

        if (! shown.isEmpty())
        {
            juce::Graphics::ScopedSaveState state (g);
            g.reduceClipRegion (shown);
            g.setColour (playing ? colour::text : colour::textFaint.withAlpha (0.6f));
            it->second.thumbnail->drawChannels (g, shown, secondsAt (shown.getX()), secondsAt (shown.getRight()), 0.95f);
        }
    }

    g.setColour (colour::line);
    g.drawRoundedRectangle (r.reduced (0.5f), 3.0f, 1.0f);
}

//==============================================================================
void PlaylistGrid::beginEdit (const juce::String& name)
{
    if (! editing)
    {
        editing = true;
        auto& registry = app.getCommands();
        registry.beginGesture (name);

        // Tocar, salvar, cortar pela tecla, pelo controlador ou pela IA: o que está na mão entra no projeto antes
        beforeAnythingElse = registry.beforeAnything;
        registry.beforeAnything = [this]
        {
            settleDrag();

            if (beforeAnythingElse)
                beforeAnythingElse();
        };
    }
}

void PlaylistGrid::endEdit()
{
    if (editing)
    {
        editing = false;
        app.getCommands().beforeAnything = std::exchange (beforeAnythingElse, nullptr);
        app.getCommands().endGesture();
    }
}

void PlaylistGrid::startDrag (const PlaylistItem& item, Drag part)
{
    original = item;
    drag = part;
    lastStart = item.start;
    lastTrack = trackIndexOf (item.track);
    lastLength = item.length;
    heldItems = itemsInHand();   // já no clique: o bloco pode mudar por fora antes do primeiro movimento
}

bool PlaylistGrid::placeBrush (juce::Point<float> pos)
{
    const int track = yToTrack (pos.y);
    const int start = snapDown (xToTick (pos.x));
    const auto params = brushKind == "audio"
        ? args ({ { "kind", "audio" }, { "ref", brushRef }, { "track", track + 1 }, { "start", start }, { "file", brushFile } })
        : args ({ { "kind", "pattern" }, { "ref", brushRef.isNotEmpty() ? brushRef : currentPattern }, { "track", track + 1 }, { "start", start },
                  { "channel", brushChannel } });   // o carimbo de um bloco de um canal só leva o canal (16/11)

    const auto result = app.run ("playlist.addItem", params);

    if (! result.ok)
    {
        if (onStatus) onStatus (result.error, true);
        return false;
    }

    selectedItem = result.value["item"].toString();

    if (auto* item = modelItem (selectedItem))
        startDrag (*item, Drag::move);

    return true;
}

void PlaylistGrid::eraseAt (juce::Point<float> pos)
{
    Drag part;

    if (auto* b = blockAt (pos, part))
    {
        if (b->item.takeGroup.isNotEmpty())
        {
            // um trecho de um grupo de takes: sai o trecho inteiro, de todos os takes (senão o de baixo voltaria mudo)
            const auto group = b->item.takeGroup;
            const int from = b->item.start, to = b->item.end();
            juce::StringArray ids;

            for (auto& i : app.getModel().get().playlistItems)
                if (i.takeGroup == group && i.start < to && from < i.end())
                    ids.add (i.id);

            for (auto& id : ids)
                app.run ("playlist.removeItem", args ({ { "item", id } }));

            return;
        }

        if (b->item.locked)
            return lockedNotice();   // a borracha passa por cima do travado

        const auto id = b->item.id;
        app.run ("playlist.removeItem", args ({ { "item", id } }));
    }
}

void PlaylistGrid::showLaneMenu (int index)
{
    if (! juce::isPositiveAndBelow (index, (int) tracks.size()))
        return;

    const auto lane = tracks[(size_t) index];
    const auto* rec = app.recorder();
    const auto names = rec != nullptr ? rec->inputNames() : juce::StringArray();
    const auto& p = app.getModel().get();
    const auto* mixerTrack = p.findMixer (lane.recordTrack);
    const bool recordingHere = mixerTrack != nullptr && mixerTrack->armed;
    const int current = rec != nullptr ? rec->settings().firstInput : -1;
    const bool stereo = rec != nullptr && rec->settings().stereo;

    juce::PopupMenu menu;

    // organizar (bloco 4): mudo, solo, cor e a ordem das raias
    menu.addSectionHeader ("Raia"_t);
    menu.addItem (10, "Mudo (clique no ponto)"_t, true, lane.muted);
    menu.addItem (11, "Solo: só esta e as outras em solo tocam (Ctrl+clique no ponto)"_t, true, lane.solo);
    juce::PopupMenu colours;

    for (int k = 0; k < (int) std::size (laneColours); ++k)
    {
        juce::PopupMenu::Item item (laneColours[k].name);
        item.itemID = 20 + k;
        item.colour = theme::fromHex (laneColours[k].hex);
        item.isTicked = lane.colour == laneColours[k].hex;
        colours.addItem (item);
    }

    colours.addSeparator();
    colours.addItem (19, "Sem cor"_t, lane.colour.isNotEmpty());
    menu.addSubMenu ("Cor"_t, colours);
    menu.addItem (12, "Mover para cima"_t, index > 0);
    menu.addItem (13, "Mover para baixo"_t, index + 1 < (int) tracks.size());
    menu.addItem (14, "Renomear... (duplo clique)"_t);
    menu.addItem (15, "Inserir raia acima"_t);
    menu.addItem (16, "Inserir raia abaixo"_t);
    menu.addItem (17, "Apagar raia (com os blocos dela)"_t, tracks.size() > 1);
    showFolderMenu (menu, lane);
    menu.addSeparator();
    menu.addSectionHeader ("Gravar nesta raia (escolher a entrada já arma)"_t);

    for (int i = 0; i < names.size(); ++i)
        menu.addItem (100 + i, "Entrada "_t + juce::String (i + 1) + " (mono): " + names[i], true, recordingHere && ! stereo && current == i);

    for (int i = 0; i + 1 < names.size(); i += 2)
        menu.addItem (200 + i, "Entradas "_t + juce::String (i + 1) + " e " + juce::String (i + 2) + " (estéreo)"_t, true,
                      recordingHere && stereo && current == i);

    if (names.isEmpty())
        menu.addItem (1, "A placa não tem entradas abertas: escolha uma em Áudio e MIDI (F10)"_t, false);

    if (lane.recordTrack.isNotEmpty())
    {
        menu.addSeparator();
        menu.addItem (2, "Parar de gravar nesta raia"_t);
    }

    const auto area = localAreaToGlobal (juce::Rectangle<int> (0, (int) trackToY (index), headerWidth, trackHeight));
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetScreenArea (area).withMinimumWidth (240),
                        [safe = juce::Component::SafePointer<PlaylistGrid> (this), id = lane.id, index] (int choice)
    {
        if (safe == nullptr || choice == 0)
            return;

        if (choice >= 10 && choice < 40)
        {
            safe->laneMenuChoice (id, index, choice);
            return;
        }

        if (choice >= 400)   // pastas (04/12): pôr na pasta escolhida
        {
            const auto result = juce::isPositiveAndBelow (choice - 400, (int) safe->tracks.size())
                                    ? safe->app.run ("playlist.setLaneFolder", args ({ { "track", id }, { "folder", safe->tracks[(size_t) (choice - 400)].id } }))
                                    : CommandResult::fail ("Pasta não encontrada."_t);

            if (! result.ok && safe != nullptr && safe->onStatus)
                safe->onStatus (result.error, true);

            return;
        }

        const auto result = choice == 2 ? safe->app.run ("playlist.setLaneInput", args ({ { "track", id }, { "first", 0 } }))
                                        : safe->app.run ("playlist.setLaneInput", args ({ { "track", id }, { "first", choice % 100 + 1 },
                                                                                          { "stereo", choice >= 200 } }));

        if (safe->onStatus)
        {
            if (! result.ok)
                safe->onStatus (result.error, true);
            else if (result.value["warning"].toString().isNotEmpty())
                safe->onStatus (result.value["warning"].toString(), true);
            else if (choice != 2)
                safe->onStatus ("Raia armada: com o REC, o play grava a entrada nela."_t, false);
        }
    });
}

//==============================================================================
// Organizar a playlist (bloco 4, 23/10)
juce::Rectangle<float> PlaylistGrid::laneLed (int index) const
{
    return { (float) headerWidth - 24.0f, trackToY (index) + (float) (trackHeight - 14) * 0.5f, 14.0f, 14.0f };
}

juce::Rectangle<float> PlaylistGrid::laneFold (int index) const
{
    const int depth = juce::isPositiveAndBelow (index, (int) laneDepth.size()) ? juce::jmin (4, laneDepth[(size_t) index]) : 0;
    return { 30.0f + 10.0f * (float) depth, trackToY (index) + (float) (trackHeight - 14) * 0.5f, 14.0f, 14.0f };
}

juce::String PlaylistGrid::laneSilence (const juce::String& laneId) const
{
    const auto& p = app.getModel().get();
    const auto* lane = p.findPlaylistTrack (laneId);

    if (lane == nullptr || p.laneSounds (laneId))
        return {};

    if (lane->muted)
        return "raia muda"_t;

    for (auto* f : p.laneFolders (laneId))
        if (f->muted)
            return "pasta muda"_t;   // pastas (04/12): a pasta cala quem está dentro

    return "fora do solo"_t;
}

void PlaylistGrid::showFolderMenu (juce::PopupMenu& menu, const PlaylistTrack& lane)
{
    // pastas (04/12): nova pasta, pôr numa pasta que existe, tirar, recolher e desfazer
    const auto& p = app.getModel().get();
    menu.addSeparator();
    menu.addSectionHeader ("Pasta"_t);
    menu.addItem (30, "Nova pasta com esta raia"_t);
    juce::PopupMenu into;

    for (int k = 0; k < (int) tracks.size(); ++k)
    {
        const auto& t = tracks[(size_t) k];

        if (t.id == lane.id || ! p.laneIsFolder (t.id))
            continue;

        bool insideLane = false;

        for (auto* f : p.laneFolders (t.id))
            insideLane = insideLane || f->id == lane.id;

        into.addItem (400 + k, t.name, ! insideLane, lane.folder == t.id);
    }

    menu.addSubMenu ("Pôr na pasta"_t, into, into.getNumItems() > 0);
    menu.addItem (31, "Tirar da pasta"_t, lane.folder.isNotEmpty());

    if (p.laneIsFolder (lane.id))
    {
        menu.addItem (32, lane.collapsed ? "Expandir a pasta (clique na seta)"_t : "Recolher a pasta (clique na seta)"_t);
        menu.addItem (33, "Desfazer a pasta (as raias saem dela)"_t);
    }
}

void PlaylistGrid::toggleLane (int index, bool solo)
{
    if (! juce::isPositiveAndBelow (index, (int) tracks.size()))
        return;

    const auto& lane = tracks[(size_t) index];
    const auto result = solo ? app.run ("playlist.setTrack", args ({ { "track", lane.id }, { "solo", ! lane.solo } }))
                             : app.run ("playlist.setTrack", args ({ { "track", lane.id }, { "muted", ! lane.muted } }));

    if (! result.ok && onStatus)
        onStatus (result.error, true);
}

void PlaylistGrid::laneMenuChoice (const juce::String& laneId, int index, int choice)
{
    CommandResult result = CommandResult::success();

    if (choice == 10 || choice == 11)
        return toggleLane (index, choice == 11);

    if (choice == 12 || choice == 13)
        result = app.run ("playlist.moveTrack", args ({ { "track", laneId }, { "to", index + (choice == 12 ? 0 : 2) } }));
    else if (choice == 14)
        return renameTrack (index);
    else if (choice == 15 || choice == 16)
        result = app.run ("playlist.addTrack", args ({ { "at", index + (choice == 15 ? 1 : 2) } }));
    else if (choice == 17)
        result = app.run ("playlist.removeTrack", args ({ { "track", laneId } }));
    else if (choice == 19)
        result = app.run ("playlist.setTrack", args ({ { "track", laneId }, { "color", "" } }));
    else if (choice == 30)
        result = app.run ("playlist.groupLanes", args ({ { "tracks", juce::Array<juce::var> { laneId } } }));
    else if (choice == 31)
        result = app.run ("playlist.setLaneFolder", args ({ { "track", laneId }, { "folder", "" } }));
    else if (choice == 32)
        result = app.run ("playlist.setLaneCollapsed", args ({ { "track", laneId } }));
    else if (choice == 33)
        result = app.run ("playlist.ungroupLanes", args ({ { "track", laneId } }));
    else if (juce::isPositiveAndBelow (choice - 20, (int) std::size (laneColours)))
        result = app.run ("playlist.setTrack", args ({ { "track", laneId }, { "color", laneColours[choice - 20].hex } }));

    if (! result.ok && onStatus)
        onStatus (result.error, true);
}

void PlaylistGrid::renameTrack (int index)
{
    if (! juce::isPositiveAndBelow (index, (int) tracks.size()))
        return;

    auto* w = new juce::AlertWindow ("Renomear raia", {}, juce::MessageBoxIconType::NoIcon, this);
    w->addTextEditor ("name", tracks[(size_t) index].name);
    w->addButton ("Renomear", 1, juce::KeyPress (juce::KeyPress::returnKey));
    w->addButton ("Cancelar", 0, juce::KeyPress (juce::KeyPress::escapeKey));

    const auto id = tracks[(size_t) index].id;

    w->enterModalState (true, juce::ModalCallbackFunction::create ([this, w, id] (int choice)
    {
        if (choice == 1)
        {
            const auto result = app.run ("playlist.renameTrack", args ({ { "track", id }, { "name", w->getTextEditorContents ("name") } }));

            if (! result.ok && onStatus)
                onStatus (result.error, true);
        }
    }), true);
}

//==============================================================================
void PlaylistGrid::setTool (Tool t)
{
    tool = t;
    setMouseCursor (juce::MouseCursor::NormalCursor);
    repaint();
}

void PlaylistGrid::setTimeSelection (juce::Range<int> r)
{
    const auto before = timeSelection;
    timeSelection = r.getLength() > 0 ? r : juce::Range<int>();
    app.setTimeSelection (timeSelection);   // a janela Exportar oferece o trecho
    repaintRange (before, timeSelection);
}

void PlaylistGrid::consolidate (const juce::String& id)
{
    const auto* now = app.getModel().get().findItem (id);

    if (now == nullptr)
        return;

    // consolidar: o comp do grupo de takes (o que toca), ou os blocos de áudio selecionados
    juce::Array<juce::var> items;

    for (auto& i : app.getModel().get().playlistItems)
        if (i.kind == "audio" && (now->takeGroup.isNotEmpty() ? (i.takeGroup == now->takeGroup && ! i.muted)
                                                              : (i.id == id || selection.count (i.id) != 0)))
        {
            if (i.locked)
                return lockedNotice();   // consolidar apaga os blocos de origem (fatia 6)

            items.add (i.id);
        }

    // (fluidez, 24/12) o render numa thread: uns segundos por minuto de áudio paravam a tela; o fim avisa na barra
    const auto result = app.run ("audio.consolidate", args ({ { "items", items }, { "background", true } }));

    if (! result.ok && onStatus)
        onStatus (result.error, true);
    else if ((bool) result.value["pending"] && onStatus)
        onStatus ("Consolidando num WAV..."_t, false);
    else if (result.ok)   // sem thread (feito na hora): o bloco novo também fica selecionado
        selection = { result.value["item"].toString() };
}

void PlaylistGrid::selectAll()
{
    selection.clear();

    for (auto& i : app.getModel().get().playlistItems)
        selection.insert (i.id);

    repaint();
}

const PlaylistItem* PlaylistGrid::modelItem (const juce::String& id) const
{
    for (auto& i : app.getModel().get().playlistItems)
        if (i.id == id)
            return &i;

    return nullptr;
}

std::vector<PlaylistItem> PlaylistGrid::selectedItems() const
{
    std::vector<PlaylistItem> out;

    for (auto& i : app.getModel().get().playlistItems)
        if (selection.count (i.id) != 0)
            out.push_back (i);

    return out;
}

namespace
{
    /** O playlist.addItem de uma cópia de `i` (29/12): tudo do bloco, o ganho, os fades, o tom, o reverso e a curva
        incluídos (antes a cópia saía sem eles, e a de um bloco invertido tocava outro trecho do arquivo). */
    juce::var copyArgs (const PlaylistItem& i, int start, int trackIndex)
    {
        juce::Array<juce::var> curve;

        for (auto& pt : i.gainCurve)
            curve.add (args ({ { "ms", pt.t }, { "db", pt.v } }));

        auto a = args ({ { "kind", i.kind }, { "ref", i.ref }, { "track", trackIndex + 1 },
                         { "start", juce::jmax (0, start) }, { "length", i.length },
                         { "offsetSeconds", i.offsetSeconds }, { "patternOffset", i.patternOffset },
                         { "muted", i.muted }, { "stretch", i.stretch }, { "tape", i.tape },
                         { "file", i.file }, { "pan", i.pan },
                         { "channel", i.channel } });   // bloco por canal (16/11)

        if (i.kind == "audio")
            for (auto& [key, value] : { std::pair<const char*, juce::var> { "gainDb", i.gainDb }, { "fadeIn", i.fadeIn }, { "fadeOut", i.fadeOut },
                                        { "fadeInCurve", i.fadeInCurve }, { "fadeOutCurve", i.fadeOutCurve }, { "pitch", i.pitch },
                                        { "reversed", i.reversed }, { "gainCurve", curve } })
                a.getDynamicObject()->setProperty (key, value);

        return a;
    }
}

juce::String PlaylistGrid::addCopy (const PlaylistItem& i, int start, int trackIndex)
{
    const auto result = app.run ("playlist.addItem", copyArgs (i, start, trackIndex));

    if (! result.ok && onStatus)
        onStatus (result.error, true);

    return result.ok ? result.value["item"].toString() : juce::String();
}

void PlaylistGrid::deleteSelection()
{
    auto items = selectedItems();
    const auto before = items.size();
    std::erase_if (items, [] (const PlaylistItem& i) { return i.locked; });   // o travado fica (fatia 6)

    if (items.size() < before)
        lockedNotice();

    if (items.empty())
        return;

    app.getCommands().beginGesture (items.size() == 1 ? "Apagar bloco" : "Apagar blocos");

    for (auto& i : items)
        app.run ("playlist.removeItem", args ({ { "item", i.id } }));

    app.getCommands().endGesture();
    selection.clear();
    repaint();
}

void PlaylistGrid::copySelection()
{
    const auto items = selectedItems();

    if (items.empty())
        return;

    int minStart = std::numeric_limits<int>::max(), minTrack = std::numeric_limits<int>::max();

    for (auto& i : items)
    {
        minStart = juce::jmin (minStart, i.start);
        minTrack = juce::jmin (minTrack, trackIndexOf (i.track));
    }

    // no clipboard as posições ficam relativas: start a partir de 0, a raia no campo track como número
    clipboard.clear();

    for (auto i : items)
    {
        i.start -= minStart;
        i.track = juce::String (trackIndexOf (i.track) - minTrack);
        clipboard.push_back (i);
    }

    if (onStatus)
        onStatus (juce::String ((int) items.size()) + (items.size() == 1 ? " bloco copiado" : " blocos copiados"), false);
}

void PlaylistGrid::paste()
{
    if (clipboard.empty())
        return;

    // cola onde o mouse está; sem o mouse na grade, no começo da seleção de tempo ou da tela
    int at = snapDown (scrollTicks), track = juce::jmax (0, yToTrack ((float) gridArea().getY()));

    if (gridArea().toFloat().contains (hoverPos))
    {
        at = snapDown (xToTick (hoverPos.x));
        track = yToTrack (hoverPos.y);
    }
    else if (! timeSelection.isEmpty())
    {
        at = timeSelection.getStart();
    }

    app.getCommands().beginGesture ("Colar blocos");
    selection.clear();

    for (auto& c : clipboard)
    {
        const int t = juce::jlimit (0, juce::jmax (0, (int) tracks.size() - 1), track + c.track.getIntValue());
        const auto id = addCopy (c, at + c.start, t);

        if (id.isNotEmpty())
            selection.insert (id);
    }

    app.getCommands().endGesture();
    repaint();
}

void PlaylistGrid::duplicateSelection()
{
    // Ctrl+B, como no FL: a seleção (ou o que está dentro da seleção de tempo, ou tudo) repete
    // logo à direita; com seleção de tempo, o tamanho dela é o passo
    auto items = selectedItems();

    if (items.empty() && ! timeSelection.isEmpty())
        for (auto& i : app.getModel().get().playlistItems)
            if (i.start >= timeSelection.getStart() && i.end() <= timeSelection.getEnd())
                items.push_back (i);

    if (items.empty())
        items = app.getModel().get().playlistItems;

    if (items.empty())
        return;

    int minStart = std::numeric_limits<int>::max(), maxEnd = 0;

    for (auto& i : items)
    {
        minStart = juce::jmin (minStart, i.start);
        maxEnd = juce::jmax (maxEnd, i.end());
    }

    const int span = ! timeSelection.isEmpty() ? timeSelection.getLength() : maxEnd - minStart;
    app.getCommands().beginGesture ("Duplicar blocos");
    selection.clear();

    for (auto& i : items)
    {
        const auto id = addCopy (i, i.start + span, trackIndexOf (i.track));

        if (id.isNotEmpty())
            selection.insert (id);
    }

    app.getCommands().endGesture();

    if (! timeSelection.isEmpty())
        setTimeSelection (timeSelection + span);   // a seleção de tempo anda junto, para repetir de novo

    repaint();
}

void PlaylistGrid::moveSelectionBy (int deltaTicks, int deltaTracks)
{
    auto items = selectedItems();
    std::set<juce::String> lockedGroups;   // o travado não anda, nem os takes do grupo dele (fatia 6)

    for (auto& i : items)
        if (i.locked && i.takeGroup.isNotEmpty())
            lockedGroups.insert (i.takeGroup);

    std::erase_if (items, [&lockedGroups] (const PlaylistItem& i) { return i.locked || lockedGroups.count (i.takeGroup) != 0; });

    if (items.empty())
        return;

    for (auto& i : items)
    {
        deltaTicks = juce::jmax (deltaTicks, -i.start);
        const int ti = trackIndexOf (i.track);
        deltaTracks = juce::jlimit (-ti, (int) tracks.size() - 1 - ti, deltaTracks);
    }

    if (deltaTicks == 0 && deltaTracks == 0)
        return;

    app.getCommands().beginGesture ("Mover blocos");

    for (auto& i : items)
        app.run ("playlist.updateItem", args ({ { "item", i.id }, { "start", i.start + deltaTicks },
                                                { "track", trackIndexOf (i.track) + deltaTracks + 1 } }));

    app.getCommands().endGesture();
}

void PlaylistGrid::sliceAt (juce::Point<float> pos)
{
    const int track = yToTrack (pos.y);

    if (! juce::isPositiveAndBelow (track, (int) tracks.size()))
        return;

    const auto trackId = tracks[(size_t) track].id;

    if (slicedTracks.count (trackId) != 0)
        return;

    juce::String id, group;

    for (auto& i : app.getModel().get().playlistItems)
    {
        if (i.track == trackId && sliceTick > i.start && sliceTick < i.end() && (i.takeGroup.isEmpty() || ! i.muted) && ! i.locked)
        {
            id = i.id;
            group = i.takeGroup;
        }
    }

    if (id.isEmpty())
        return;

    slicedTracks.insert (trackId);

    // takes: a tesoura corta todos os takes do grupo no mesmo ponto
    const auto result = group.isNotEmpty() ? app.run ("takes.cut", args ({ { "group", group }, { "at", sliceTick } }))
                                           : app.run ("playlist.splitItem", args ({ { "item", id }, { "at", sliceTick } }));

    if (! result.ok && onStatus)
        onStatus (result.error, true);
}

void PlaylistGrid::mouseMove (const juce::MouseEvent& e)
{
    // a linha da tesoura: só a coluna de antes e a de agora
    auto repaintSlice = [this]
    {
        if (tool == Tool::slice)
            repaint ((int) tickToX (snapNearest (xToTick (hoverPos.x))) - 2, 0, 5, getHeight());
    };

    // o que acende com o mouse em cima: as alças do áudio, o pedaço de take apagado e a pílula
    auto litAt = [this] (juce::Point<float> p)
    {
        std::pair<juce::Rectangle<float>, juce::Rectangle<float>> lit;   // o bloco, a pílula

        for (auto& b : blocks)
        {
            if ((b.takeRow || (b.audio && b.item.takeGroup.isEmpty())) && blockBounds (b).contains (p))
                lit.first = lit.first.getUnion (blockBounds (b));

            if (const auto pill = pillBounds (b); ! pill.isEmpty() && pill.contains (p))
                lit.second = pill;
        }

        return lit;
    };

    const auto before = litAt (hoverPos);
    repaintSlice();
    hoverPos = e.position;
    repaintSlice();
    updateCursor();

    if (const auto now = litAt (hoverPos); now != before)
        for (auto& area : { before.first, before.second, now.first, now.second })
            if (! area.isEmpty())
                repaint (area.getSmallestIntegerContainer().expanded (2));
}

void PlaylistGrid::updateCursor()
{
    juce::MouseCursor newCursor = juce::MouseCursor::NormalCursor;

    if (punchEdgeAt (hoverPos) != PunchEdge::none)
        newCursor = juce::MouseCursor::LeftRightResizeCursor;

    if (gridArea().toFloat().contains (hoverPos))
    {
        Drag part;

        const auto* hit = blockAt (hoverPos, part);
        const bool onBlock = hit != nullptr;

        switch (tool)
        {
            case Tool::slice:   newCursor = juce::MouseCursor::IBeamCursor; break;
            case Tool::play:    newCursor = juce::MouseCursor::PointingHandCursor; break;
            case Tool::zoom:    newCursor = juce::MouseCursor::CrosshairCursor; break;
            case Tool::slip:    newCursor = onBlock ? juce::MouseCursor::LeftRightResizeCursor : juce::MouseCursor::NormalCursor; break;
            case Tool::erase:
            case Tool::mute:    newCursor = onBlock ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor; break;
            case Tool::select:  newCursor = onBlock ? juce::MouseCursor::DraggingHandCursor : juce::MouseCursor::CrosshairCursor; break;
            case Tool::draw:
            case Tool::paint:
                if (onBlock)
                    newCursor = part == Drag::move ? juce::MouseCursor::DraggingHandCursor : juce::MouseCursor::LeftRightResizeCursor;
                else
                    newCursor = juce::MouseCursor::CrosshairCursor;
                break;
        }

        // na borda de um áudio com o A segurado, o cursor de esticar (onde a borda aparar, ela estica)
        if (hit != nullptr && hit->audio && part != Drag::move && stretchHeld()
            && (tool == Tool::draw || tool == Tool::paint || tool == Tool::select))
            newCursor = stretchCursor;

        if (hit != nullptr && menuButtonBounds (*hit).contains (hoverPos)
            && (tool == Tool::draw || tool == Tool::paint || tool == Tool::select))
            newCursor = juce::MouseCursor::PointingHandCursor;

        // as alças do clipe: fades na horizontal, ganho na vertical
        if (hit != nullptr && (part == Drag::fadeIn || part == Drag::fadeOut) && (tool == Tool::draw || tool == Tool::paint || tool == Tool::select))
            newCursor = juce::MouseCursor::LeftRightResizeCursor;

        if (hit != nullptr && part == Drag::gain && (tool == Tool::draw || tool == Tool::paint || tool == Tool::select))
            newCursor = juce::MouseCursor::UpDownResizeCursor;

        if (hit != nullptr && part == Drag::curvePoint && (tool == Tool::draw || tool == Tool::paint || tool == Tool::select))
            newCursor = juce::MouseCursor::CrosshairCursor;

        // takes: a pílula abre o grupo, e um clique num pedaço apagado escolhe ele
        if (hit != nullptr && ((! pillBounds (*hit).isEmpty() && pillBounds (*hit).contains (hoverPos))
                               || (hit->takeRow && hit->item.muted && tool != Tool::slice && tool != Tool::erase)))
            newCursor = juce::MouseCursor::PointingHandCursor;
    }

    setMouseCursor (newCursor);
}

void PlaylistGrid::mouseDown (const juce::MouseEvent& e)
{
    grabKeyboardFocus();
    const auto pos = e.position;
    dragStart = pos;
    drag = Drag::none;

    if (std::exchange (gliding, false))   // clicou: a vista para onde está, e o clique cai no que a pessoa vê
        repaint();                        // as notas esticadas do zoom ficam nítidas

    dragWaiting = false;
    dragShown.clear();
    dragCommand.reset();
    heldItems.clear();

    // régua: botão direito abre o punch; com o punch ligado, as pontas da faixa arrastam
    if (rulerArea().toFloat().contains (pos))
    {
        if (auto* m = markerAt (pos))
        {
            // marcador: o clique pula a agulha para ele; arrastar move; botão direito renomeia ou apaga
            if (e.mods.isPopupMenu())
            {
                showMarkerMenu (*m);
                return;
            }

            // Shift+clique num segundo marcador: o trecho entre os dois (com Ctrl, o laço) (fatia 6)
            if (const auto id = m->id; e.mods.isShiftDown() && anchorMarker.isNotEmpty() && anchorMarker != id
                                       && app.getModel().get().findMarker (anchorMarker) != nullptr)
            {
                selectBetweenMarkers (anchorMarker, id, e.mods.isCommandDown());
                return;
            }

            anchorMarker = m->id;
            dragMarker = m->id;
            drag = Drag::marker;
            beginEdit ("Mover marcador"_t);   // já no clique: o projeto pode trocar antes do primeiro movimento
            setTimeSelection ({});
            app.run ("transport.setPosition", args ({ { "at", m->t } }));

            if (playhead < 0.0)
                setNeedle (m->t);

            return;
        }

        if (e.mods.isPopupMenu())
        {
            showRulerMenu (xToTick (pos.x));
        }
        else if (const auto edge = punchEdgeAt (pos); edge != PunchEdge::none)
        {
            punchDrag = edge;
            dragIn = punchIn;
            dragOut = punchOut;
        }
        else if (e.mods.isCommandDown())
        {
            // Ctrl+arrastar na régua: seleção de tempo, como no FL
            drag = Drag::timeSelect;
            timeAnchor = e.mods.isAltDown() ? juce::jmax (0, juce::roundToInt (xToTick (pos.x))) : snapNearest (xToTick (pos.x));
            setTimeSelection ({});
        }
        else
        {
            // clique simples: a agulha vai para lá (o play e a gravação começam dela), como no FL; a
            // seleção de tempo sai, senão o play continuaria nela. Alt: sem a grade.
            const int at = e.mods.isAltDown() ? juce::jmax (0, juce::roundToInt (xToTick (pos.x))) : snapNearest (xToTick (pos.x));
            setTimeSelection ({});
            app.run ("transport.setPosition", args ({ { "at", at } }));

            if (playhead < 0.0)
                setNeedle (at);
        }

        return;
    }

    // o ponto do mudo da raia (bloco 4): clique = mudo; Ctrl+clique = solo (no FL, o botão direito no botão)
    if (headerArea().toFloat().contains (pos) && ! e.mods.isPopupMenu() && ! tracks.empty())
    {
        const int lane = yToTrack (pos.y);

        if (juce::isPositiveAndBelow (lane, (int) tracks.size()) && laneLed (lane).expanded (4.0f).contains (pos))
        {
            toggleLane (lane, e.mods.isCommandDown());
            return;
        }

        // pastas (04/12): a seta recolhe e expande
        if (juce::isPositiveAndBelow (lane, (int) laneIsFolder.size()) && laneIsFolder[(size_t) lane] != 0
            && laneFold (lane).expanded (3.0f).contains (pos))
        {
            if (const auto result = app.run ("playlist.setLaneCollapsed", args ({ { "track", tracks[(size_t) lane].id } })); ! result.ok && onStatus)
                onStatus (result.error, true);

            return;
        }
    }

    // cabeçalho da raia: botão direito abre o menu dela (mudo, solo, cor, ordem e a entrada para gravar), como no FL
    if (headerArea().toFloat().contains (pos) && e.mods.isPopupMenu() && ! tracks.empty())
    {
        showLaneMenu (yToTrack (pos.y));
        return;
    }

    if (! gridArea().toFloat().contains (pos) || tracks.empty())
        return;

    // a ferramenta Zoom (fatia 6): arrastar uma caixa enquadra o trecho, o clique aproxima, o botão direito volta
    if (tool == Tool::zoom)
    {
        if (e.mods.isPopupMenu())
        {
            zoomBack();
        }
        else
        {
            drag = Drag::zoomBox;
            rubberBand = { pos, pos };
        }

        return;
    }

    // curva de ganho (10/12): botão direito num ponto apaga o ponto, não o bloco
    if (e.mods.isPopupMenu() && (tool == Tool::draw || tool == Tool::paint || tool == Tool::select))
    {
        Drag part;
        int index = -1, ms = 0;
        float db = 0.0f;

        if (const auto* b = blockAt (pos, part); b != nullptr && part == Drag::curvePoint && ! b->item.locked
                                                 && gainCurveAt (*b, pos, index, ms, db) && index >= 0)
        {
            auto pts = b->item.gainCurve;
            pts.erase (pts.begin() + index);
            setGainCurve (b->item.id, pts);
            repaint();
            return;
        }
    }

    if (e.mods.isPopupMenu())
    {
        beginEdit ("Apagar blocos");
        drag = Drag::erase;
        eraseAt (pos);
        return;
    }

    Drag part = Drag::move;
    const auto* hitPtr = blockAt (pos, part);
    const int tickHere = e.mods.isAltDown() ? juce::jmax (0, juce::roundToInt (xToTick (pos.x))) : snapNearest (xToTick (pos.x));

    // curva de ganho (10/12): o clique na linha cria um ponto ali; num ponto, pega ele; arrastar move
    if (hitPtr != nullptr && part == Drag::curvePoint && ! e.mods.isPopupMenu() && ! hitPtr->item.locked
        && (tool == Tool::draw || tool == Tool::paint || tool == Tool::select))
    {
        int index = -1, ms = 0;
        float db = 0.0f;

        if (gainCurveAt (*hitPtr, pos, index, ms, db))
        {
            original = hitPtr->item;
            selectedItem = original.id;
            selection = { selectedItem };
            beginEdit ("Curva de ganho"_t);

            if (index < 0)
            {
                auto& pts = original.gainCurve;
                const auto at = std::upper_bound (pts.begin(), pts.end(), ms, [] (int t, const CurvePoint& pt) { return t < pt.t; });
                index = (int) (at - pts.begin());
                pts.insert (at, CurvePoint { ms, db });
                setGainCurve (original.id, pts);
            }

            curvePoint = index;
            drag = Drag::curvePoint;
            heldItems = itemsInHand();
            repaint();
            return;
        }
    }

    // takes: a pílula "3 takes" abre e fecha o grupo; um pedaço apagado de um take passa a tocar com um clique
    if (hitPtr != nullptr && ! e.mods.isPopupMenu())
    {
        if (const auto pill = pillBounds (*hitPtr); ! pill.isEmpty() && pill.contains (pos))
        {
            setGroupOpen (hitPtr->item.takeGroup, ! isGroupOpen (hitPtr->item.takeGroup));
            return;
        }

        if (hitPtr->takeRow && tool != Tool::slice && tool != Tool::erase)
        {
            if (hitPtr->item.muted)
                if (const auto result = app.run ("takes.choose", args ({ { "item", hitPtr->item.id } })); ! result.ok && onStatus)
                    onStatus (result.error, true);

            return;
        }

        if (tool == Tool::mute && hitPtr->item.takeGroup.isNotEmpty())
        {
            if (onStatus)
                onStatus ("Nos takes, abra o grupo (\"" + juce::String (groupTakes[hitPtr->item.takeGroup]) + " takes\") e escolha o take de cada trecho."_t, false);

            return;
        }
    }

    // a setinha no cabeçalho do áudio abre o menu do bloco (fita, voltar ao ×1); a alça de um fade curto,
    // desenhada por cima dela, vence (o cursor já mostra o arrasto)
    if (hitPtr != nullptr && (tool == Tool::draw || tool == Tool::paint || tool == Tool::select)
        && part != Drag::fadeIn && part != Drag::fadeOut && menuButtonBounds (*hitPtr).contains (pos))
    {
        selectedItem = hitPtr->item.id;

        // (16/11) no bloco de padrão que já está na seleção, a seleção fica: o menu dele vale para todos os selecionados
        if (hitPtr->audio || selection.count (selectedItem) == 0)
            selection = { selectedItem };

        repaint();
        showBlockMenu (selectedItem);
        return;
    }

    switch (tool)
    {
        case Tool::erase:
            beginEdit ("Apagar blocos");
            drag = Drag::erase;
            eraseAt (pos);
            return;

        case Tool::slice:
            beginEdit ("Cortar blocos");
            drag = Drag::slice;
            sliceTick = tickHere;
            slicedTracks.clear();
            sliceAt (pos);
            repaint();
            return;

        case Tool::mute:
            if (hitPtr != nullptr)
            {
                beginEdit ("Mudo");
                drag = Drag::mute;
                muteTarget = ! hitPtr->item.muted;
                app.run ("playlist.updateItem", args ({ { "item", hitPtr->item.id }, { "muted", muteTarget } }));
            }
            return;

        case Tool::play:
            app.run ("transport.playFrom", args ({ { "at", tickHere } }));
            return;

        case Tool::slip:
            if (hitPtr != nullptr && hitPtr->item.locked)
                lockedNotice();
            else if (hitPtr != nullptr)
            {
                beginEdit ("Deslizar o conteúdo"_t);
                startDrag (hitPtr->item, Drag::slip);
            }
            return;

        case Tool::draw:
        case Tool::paint:
        case Tool::select:
        case Tool::zoom:   // tratado antes do botão direito, lá em cima
            break;
    }

    // caixa de seleção: a ferramenta Selecionar no vazio, ou Ctrl+arrastar com o lápis e o pincel (como no FL)
    if (hitPtr == nullptr && (tool == Tool::select || e.mods.isCommandDown()))
    {
        drag = Drag::select;
        selectionBefore = e.mods.isShiftDown() ? selection : std::set<juce::String>();
        selection = selectionBefore;
        rubberBand = { pos, pos };
        repaint();
        return;
    }

    if (hitPtr != nullptr)
    {
        const auto hit = *hitPtr;

        // clicar num bloco faz dele o pincel: o próximo clique na grade coloca o mesmo
        selectedItem = hit.item.id;
        brushKind = hit.item.kind;
        brushRef = hit.item.ref;
        brushFile = hit.item.file;   // o pincel de um consolidado pinta o WAV dele (fatia 6)
        brushChannel = hit.item.channel;   // e o de um bloco de um canal só carimba o mesmo canal (16/11)
        brushName = hit.name;
        if (onBrushChanged) onBrushChanged();

        // Shift+clique com a ferramenta Selecionar (ou Ctrl+clique) soma ou tira da seleção
        if ((tool == Tool::select && e.mods.isShiftDown()) || e.mods.isCommandDown())
        {
            if (selection.erase (hit.item.id) == 0)
                selection.insert (hit.item.id);

            repaint();
            return;
        }

        if (selection.count (hit.item.id) == 0)
            selection = { hit.item.id };

        // um pedaço do comp leva o grupo de takes inteiro junto: os takes andam alinhados
        if (hit.item.takeGroup.isNotEmpty())
            for (auto& i : app.getModel().get().playlistItems)
                if (i.takeGroup == hit.item.takeGroup)
                    selection.insert (i.id);

        // vários blocos selecionados: o arrasto leva todos juntos (com Shift, leva as cópias); o travado fica (fatia 6)
        if (selection.size() > 1 && part == Drag::move)
        {
            beginEdit (e.mods.isShiftDown() ? "Copiar blocos" : "Mover blocos");
            originals = selectedItems();

            if (! e.mods.isShiftDown())
            {
                // um take travado segura o grupo inteiro (senão os takes desalinhariam)
                std::set<juce::String> lockedGroups;

                for (auto& o : originals)
                    if (o.locked && o.takeGroup.isNotEmpty())
                        lockedGroups.insert (o.takeGroup);

                std::erase_if (originals, [&lockedGroups] (const PlaylistItem& i) { return i.locked || lockedGroups.count (i.takeGroup) != 0; });
            }

            if (e.mods.isShiftDown())
            {
                std::set<juce::String> copies;

                for (auto& o : originals)
                {
                    const auto id = addCopy (o, o.start, trackIndexOf (o.track));

                    if (id.isNotEmpty())
                        copies.insert (id);
                }

                selection = copies;
                originals = selectedItems();
            }

            original = hit.item;
            drag = Drag::moveMany;
            heldItems = itemsInHand();
            lastStart = 0;
            lastTrack = 0;
            repaint();
            return;
        }

        // travado (fatia 6): seleciona, mas não move, não apara, nem mexe nas alças; Shift+arrasto ainda copia
        if (hit.item.locked && ! (e.mods.isShiftDown() && part == Drag::move))
        {
            lockedNotice();
            repaint();
            return;
        }

        // segurar A na borda de um áudio: estica no tempo em vez de aparar (como no FL 2026)
        const bool stretching = hit.audio && (part == Drag::resize || part == Drag::trimStart) && stretchHeld();

        if (stretching)
            part = part == Drag::resize ? Drag::stretchEnd : Drag::stretchStart;

        beginEdit (part == Drag::move ? "Mover bloco" : stretching ? "Esticar áudio"_t
                   : part == Drag::gain ? "Ganho do bloco" : part == Drag::fadeIn || part == Drag::fadeOut ? "Fade do bloco" : "Aparar bloco");

        if (e.mods.isShiftDown() && part == Drag::move)
        {
            // Shift+arrasto: arrasta uma cópia (com o esticar do áudio)
            const auto result = app.run ("playlist.addItem", copyArgs (hit.item, hit.item.start, hit.trackIndex));   // (29/12) tudo do bloco

            if (result.ok)
            {
                selectedItem = result.value["item"].toString();
                selection = { selectedItem };
            }
        }

        if (auto* item = modelItem (selectedItem))
            startDrag (*item, part);

        repaint();
        return;
    }

    // no vazio: o lápis coloca um bloco; o pincel coloca e segue colocando enquanto arrasta
    selection.clear();
    beginEdit (tool == Tool::paint ? "Pintar blocos" : "Colocar na playlist");

    if (placeBrush (pos))
    {
        selection = { selectedItem };

        if (tool == Tool::paint)
            if (auto* item = modelItem (selectedItem))
            {
                drag = Drag::paint;
                paintTrack = yToTrack (pos.y);
                paintNext = item->end();
            }
    }

    repaint();
}

void PlaylistGrid::mouseDrag (const juce::MouseEvent& e)
{
    // Leva 53: o que segue o mouse anda uma vez por quadro. A borracha, a tesoura, o mudo e o pincel ficam de fora:
    // eles valem em cada ponto por onde o mouse passou.
    const bool follows = drag == Drag::move || drag == Drag::moveMany || drag == Drag::resize || drag == Drag::trimStart
                      || drag == Drag::stretchStart || drag == Drag::stretchEnd || drag == Drag::fadeIn || drag == Drag::fadeOut
                      || drag == Drag::gain || drag == Drag::curvePoint || drag == Drag::slip || drag == Drag::marker;

    dragEvent.emplace (e);
    dragWaiting = follows && animated();

    if (! dragWaiting)
        applyDrag (e);
}

void PlaylistGrid::applyDrag (const juce::MouseEvent& e)
{
    const auto pos = e.position;

    if (punchDrag != PunchEdge::none)
    {
        const int tick = e.mods.isAltDown() ? juce::jmax (0, juce::roundToInt (xToTick (pos.x))) : snapNearest (xToTick (pos.x));
        const juce::Range<int> before (dragIn, dragOut);

        if (punchDrag == PunchEdge::in)
            dragIn = juce::jlimit (0, juce::jmax (0, dragOut - ticksPerStep), tick);
        else
            dragOut = juce::jmax (dragIn + ticksPerStep, tick);

        repaintRange (before, { dragIn, dragOut });
        return;
    }

    const bool holding = ! heldItems.empty();   // os gestos que levam blocos (mouseDown)

    if ((holding || projectSwapped()) && lostGrip())
    {
        refresh (app.getModel().get());
        return;
    }

    const double raw = xToTick (pos.x) - xToTick (dragStart.x);
    auto snapped = [&] (double tick) { return e.mods.isAltDown() ? juce::jmax (0, juce::roundToInt (tick)) : snapNearest (tick); };

    switch (drag)
    {
        case Drag::erase:
            eraseAt (pos);
            break;

        case Drag::timeSelect:
            setTimeSelection (juce::Range<int>::between (timeAnchor, snapped (xToTick (pos.x))));
            break;

        case Drag::marker:
        {
            if (pos.getDistanceFrom (dragStart) < 4.0f)
                break;

            const int at = juce::jmax (0, snapped (xToTick (pos.x)));

            const auto m = std::find_if (markers.begin(), markers.end(), [this] (const Marker& k) { return k.id == dragMarker; });

            if (m != markers.end() && m->t != at)
                runOnRest ({ "playlist.updateMarker", args ({ { "marker", dragMarker }, { "at", at } }), {}, dragMarker, at });

            break;
        }

        case Drag::zoomBox:
            moveRubberBand (pos);
            break;

        case Drag::select:
        {
            moveRubberBand (pos);
            const auto before = std::exchange (selection, selectionBefore);

            for (auto& b : blocks)
            {
                if (blockBounds (b).intersects (rubberBand))
                    selection.insert (b.item.id);

                if (before.count (b.item.id) != selection.count (b.item.id))
                    repaint (blockBounds (b).getSmallestIntegerContainer().expanded (2));
            }

            break;
        }

        case Drag::slice:
            sliceAt (pos);
            break;

        case Drag::mute:
        {
            Drag part;

            if (auto* b = blockAt (pos, part); b != nullptr && b->item.muted != muteTarget)
                app.run ("playlist.updateItem", args ({ { "item", b->item.id }, { "muted", muteTarget } }));
            break;
        }

        case Drag::slip:
        {
            // o conteúdo anda com o mouse e as bordas ficam: arrastar para a direita mostra o que vinha antes
            const int moved = snapped (original.start + raw) - original.start;

            if (moved == lastStart - original.start)
                break;

            lastStart = original.start + moved;

            auto shown = original;

            if (original.kind == "audio")   // esticado, o arquivo anda 1 / stretch do que o mouse andou
            {
                shown.offsetSeconds = juce::jmax (0.0, original.offsetSeconds - original.fileSeconds (ticksToSeconds (moved)));
                runOnRest ({ "playlist.updateItem", args ({ { "item", original.id }, { "offsetSeconds", shown.offsetSeconds } }), shown });
            }
            else
            {
                shown.patternOffset = juce::jmax (0, original.patternOffset - moved);
                runOnRest ({ "playlist.updateItem", args ({ { "item", original.id }, { "patternOffset", shown.patternOffset } }), shown });
            }
            break;
        }

        case Drag::paint:
        {
            // o pincel enche a raia: um bloco atrás do outro enquanto o mouse anda para a direita
            const int at = snapDown (xToTick (pos.x));

            while (paintNext <= at)
            {
                const auto result = app.run ("playlist.addItem", args ({ { "kind", brushKind }, { "ref", brushRef.isNotEmpty() ? brushRef : currentPattern },
                                                                          { "track", paintTrack + 1 }, { "start", paintNext },
                                                                          { "channel", brushKind == "pattern" ? brushChannel : juce::String() } }));
                const auto* item = result.ok ? modelItem (result.value["item"].toString()) : nullptr;

                if (item == nullptr)
                    break;

                selection.insert (item->id);
                paintNext = item->end();
            }
            break;
        }

        case Drag::moveMany:
        {
            int dt = snapped (original.start + raw) - original.start;
            int dTrack = yToTrack (pos.y) - yToTrack (dragStart.y);

            for (auto& o : originals)   // nenhum bloco sai da grade
            {
                dt = juce::jmax (dt, -o.start);
                const int ti = trackIndexOf (o.track);
                dTrack = juce::jlimit (-ti, (int) tracks.size() - 1 - ti, dTrack);
            }

            if (dt == lastStart && dTrack == lastTrack && ! committing)
                break;

            lastStart = dt;
            lastTrack = dTrack;
            bool shown = true;

            for (auto& o : originals)
                shown = shown && showDragged (o, o.start + dt, trackIndexOf (o.track) + dTrack, o.length);

            if (shown)
            {
                slideDragged();
                break;
            }

            for (auto& o : originals)
                app.run ("playlist.updateItem", args ({ { "item", o.id }, { "start", o.start + dt },
                                                        { "track", trackIndexOf (o.track) + dTrack + 1 } }));
            break;
        }

        case Drag::move:
        {
            const int start = snapped (original.start + raw);
            const int startTrack = trackIndexOf (original.track);
            const int track = juce::jlimit (0, juce::jmax (0, (int) tracks.size() - 1),
                                            startTrack + yToTrack (pos.y) - yToTrack (dragStart.y));

            if (start == lastStart && track == lastTrack && ! committing)
                break;

            lastStart = start;
            lastTrack = track;

            if (showDragged (original, start, track, original.length))
            {
                slideDragged();
                break;
            }

            app.run ("playlist.updateItem", args ({ { "item", original.id }, { "start", start }, { "track", track + 1 } }));
            break;
        }

        case Drag::fadeIn:
        case Drag::fadeOut:
        {
            // o fade segue o mouse, em segundos da playlist (o arquivo não muda). Voz na playlist (27/10): a altura
            // escolhe a curva, a tensão do fade; para cima fica rápida, para baixo lenta, na altura do clique a de antes
            const double ticks = drag == Drag::fadeIn ? xToTick (pos.x) - original.start : original.end() - xToTick (pos.x);
            const int before = drag == Drag::fadeIn ? original.fadeInCurve : original.fadeOutCurve;
            const float dy = pos.y - dragStart.y;
            const int curve = dy < -16.0f ? (int) fadeCurveConvex : dy > 16.0f ? (int) fadeCurveConcave : before;
            const bool in = drag == Drag::fadeIn;
            // os dois fades cabem no bloco: o mesmo limite do comando
            const double played = automation::itemSeconds (app.getModel().get(), original);
            const double seconds = juce::jlimit (0.0, juce::jmax (0.0, played - (in ? 0.0 : original.fadeIn)), ticksToSeconds (ticks));
            auto shown = original;
            (in ? shown.fadeIn : shown.fadeOut) = seconds;
            (in ? shown.fadeInCurve : shown.fadeOutCurve) = curve;
            runOnRest ({ "audio.setFades", args ({ { "item", original.id }, { in ? "in" : "out", seconds },
                                                   { in ? "inCurve" : "outCurve", juce::String (fadeCurveName (curve)) } }), shown });
            break;
        }

        case Drag::curvePoint:
        {
            // o ponto segue o mouse, sem passar dos vizinhos (nem do começo e do fim do bloco)
            const auto* b = findBlock (original.id);
            auto pts = original.gainCurve;

            if (b == nullptr || ! juce::isPositiveAndBelow (curvePoint, (int) pts.size()))
                break;

            const auto r = blockBounds (*b);
            const auto body = r.withTrimmedTop (juce::jmin (17.0f, r.getHeight() * 0.4f));
            const double msToPx = secondsToTicks (0.001, bpm) * pxPerTick;
            const int blockMs = juce::roundToInt (ticksToSeconds (original.length) * 1000.0);
            const auto i = (size_t) curvePoint;
            const int lo = i > 0 ? pts[i - 1].t + 1 : 0, hi = i + 1 < pts.size() ? pts[i + 1].t - 1 : blockMs;

            if (msToPx <= 0.0 || body.getHeight() <= 0.0f || lo > hi)
                break;

            pts[i].t = juce::jlimit (lo, hi, juce::roundToInt ((pos.x - body.getX()) / msToPx));
            pts[i].v = juce::jlimit (minGainCurveDb, maxGainCurveDb,
                                     minGainCurveDb + (body.getBottom() - pos.y) / body.getHeight() * (maxGainCurveDb - minGainCurveDb));
            auto shown = original;
            shown.gainCurve = tidyGainCurve (pts, blockMs);   // arredondada como o comando faz
            runOnRest ({ "audio.setGainCurve", gainCurveArgs (original.id, pts), shown });
            break;
        }

        case Drag::gain:
        {
            // para cima sobe: 0,2 dB por pixel; com Shift, 0,05 (o ajuste fino)
            const float perPixel = e.mods.isShiftDown() ? 0.05f : 0.2f;
            auto shown = original;
            shown.gainDb = clampClipGain (original.gainDb + (dragStart.y - pos.y) * perPixel);
            runOnRest ({ "audio.setGain", args ({ { "item", original.id }, { "db", shown.gainDb } }), shown });
            break;
        }

        case Drag::resize:
        {
            const int snap = getSnapTicks();
            const int minLength = snap > 1 ? juce::jlimit (ticksPerStep, ticksPerBeat, snap) : ticksPerStep;
            // o áudio pode passar do fim do arquivo: o resto do bloco fica em silêncio, como uma janela
            const int length = juce::jmax (minLength, snapped (original.end() + raw) - original.start);

            if (length == lastLength && ! committing)
                break;

            lastLength = length;

            if (showDragged (original, original.start, trackIndexOf (original.track), length))
            {
                slideDragged();
                break;
            }

            app.run ("playlist.updateItem", args ({ { "item", original.id }, { "length", length } }));
            break;
        }

        case Drag::trimStart:
        {
            // aparar o começo do áudio: o bloco encolhe pela esquerda e o arquivo anda junto (esticado, o começo
            // do arquivo fica stretch vezes mais longe na grade)
            int start = snapped (original.start + raw);
            const int fileStart = original.start - juce::roundToInt (offsetTicks (original) * original.stretch);
            start = juce::jlimit (juce::jmax (0, fileStart), original.end() - ticksPerStep, start);

            if (start == lastStart)
                break;

            // o corte anda em segundos do arquivo: o que o bloco andou na grade, no BPM de agora
            lastStart = start;
            const double cut = juce::jmax (0.0, original.offsetSeconds + original.fileSeconds (ticksToSeconds (start - original.start)));
            auto shown = original;
            shown.start = start;
            shown.length = original.end() - start;
            shown.offsetSeconds = cut;
            runOnRest ({ "playlist.updateItem", args ({ { "item", original.id }, { "start", start },
                                                        { "length", shown.length }, { "offsetSeconds", cut } }), shown });
            break;
        }

        case Drag::stretchEnd:
        case Drag::stretchStart:
        {
            // Segurar A e arrastar a borda: a duração e o esticar mudam juntos, e o bloco mostra o mesmo pedaço do
            // arquivo. Pela direita o começo fica parado; pela esquerda, o fim. A grade vale como no aparar (Alt solta).
            const int snap = getSnapTicks();
            const int minLength = snap > 1 ? juce::jlimit (ticksPerStep, ticksPerBeat, snap) : ticksPerStep;
            const int shortest = juce::jmax (minLength, (int) std::ceil (original.length * minStretch / original.stretch));
            const int longest = juce::jmax (shortest, (int) std::floor (original.length * maxStretch / original.stretch));
            const bool fromEnd = drag == Drag::stretchEnd;

            int length = fromEnd ? snapped (original.end() + raw) - original.start
                                 : original.end() - snapped (original.start + raw);
            length = juce::jlimit (shortest, juce::jmax (shortest, fromEnd ? longest : juce::jmin (longest, original.end())), length);

            if (length == lastLength)
                break;

            lastLength = length;
            const double stretch = clampStretch (original.stretch * length / (double) original.length);
            auto shown = original;
            shown.start = fromEnd ? original.start : juce::jmax (0, original.end() - length);
            shown.length = length;
            shown.stretch = stretch;
            runOnRest ({ "playlist.updateItem", args ({ { "item", original.id }, { "start", shown.start },
                                                        { "length", length }, { "stretch", stretch } }), shown });

            if (onStatus)
                onStatus ("Esticar no tempo: "_t + stretchLabel (stretch) + (original.tape ? " (fita: o tom vai junto)" : " (o tom fica)"), false);
            break;
        }

        case Drag::none:
            break;
    }

    if (holding)
        heldItems = itemsInHand();
}

void PlaylistGrid::moveRubberBand (juce::Point<float> pos)
{
    const auto before = rubberBand;
    rubberBand = juce::Rectangle<float> (dragStart, pos);
    repaint (before.getUnion (rubberBand).getSmallestIntegerContainer().expanded (2));
}

void PlaylistGrid::mouseUp (const juce::MouseEvent&)
{
    if (punchDrag != PunchEdge::none)
    {
        punchDrag = PunchEdge::none;

        if (dragIn != punchIn || dragOut != punchOut)
        {
            const auto result = app.run ("record.setPunch", args ({ { "start", dragIn }, { "end", dragOut }, { "on", true } }));
            if (! result.ok && onStatus) onStatus (result.error, true);
        }

        repaint();
        return;
    }

    if (drag == Drag::zoomBox)
    {
        // a caixa enquadra o trecho dela; um clique (sem arrastar) aproxima em volta dele
        const auto box = rubberBand;
        drag = Drag::none;
        rubberBand = {};

        if (box.getWidth() >= 6.0f)
            zoomToRange (juce::jmax (0, (int) std::floor (xToTick (box.getX()))), (int) std::ceil (xToTick (box.getRight())));
        else
        {
            pushZoom();
            zoomBy (4.0f, dragStart.x);
        }

        repaint();
        return;
    }

    settleDrag();   // com o último movimento, que ainda esperava o quadro
    drag = Drag::none;
    rubberBand = {};
    originals.clear();
    endEdit();
    repaint();
}

//==============================================================================
// Zoom (playlist fatia 6, 27/10 noite)
juce::Range<double> PlaylistGrid::visibleTicks() const
{
    return { scrollTicks, scrollTicks + juce::jmax (1, gridArea().getWidth()) / (double) pxPerTick };
}

void PlaylistGrid::pushZoom()
{
    zoomHistory.push_back ({ view().scroll, view().px });

    if (zoomHistory.size() > 32)
        zoomHistory.erase (zoomHistory.begin());
}

void PlaylistGrid::applyView (double scroll, float px)
{
    glideTo ({ scroll, view().y, juce::jlimit (minPxPerTick, maxPxPerTick, px) });
}

void PlaylistGrid::zoomToRange (int from, int to)
{
    if (to <= from)
        return;

    pushZoom();
    const double span = (double) (to - from), margin = span * 0.02;   // uma folga pequena dos dois lados
    applyView (juce::jmax (0.0, from - margin), (float) (juce::jmax (1, gridArea().getWidth()) / (span + 2.0 * margin)));
}

bool PlaylistGrid::zoomToSelection()
{
    juce::Range<int> range = timeSelection;

    if (range.isEmpty())
        for (auto& i : selectedItems())
            range = range.isEmpty() ? juce::Range<int> (i.start, i.end()) : range.getUnionWith ({ i.start, i.end() });

    if (range.isEmpty())
    {
        if (onStatus)
            onStatus ("Zoom na seleção: selecione um trecho (Ctrl+arrastar na régua) ou blocos antes."_t, false);

        return false;
    }

    zoomToRange (range.getStart(), range.getEnd());
    return true;
}

void PlaylistGrid::zoomToSong()
{
    int end = 0;

    for (auto& b : blocks)
        end = juce::jmax (end, b.item.end());

    zoomToRange (0, end > 0 ? end : 8 * stepsPerBar * ticksPerStep);   // sem blocos, os 8 primeiros compassos
}

void PlaylistGrid::zoomBack()
{
    if (zoomHistory.empty())
    {
        zoomToSong();
        return;
    }

    const auto v = zoomHistory.back();
    zoomHistory.pop_back();
    applyView (v.scrollTicks, v.pxPerTick);
}

//==============================================================================
// Marcadores com ações (playlist fatia 6, 27/10 noite)
bool PlaylistGrid::gotoMarker (bool next)
{
    // tocando, conta da posição do som; parado, da agulha. O trecho selecionado sai, como no clique no marcador.
    auto a = args ({ { "direction", next ? "next" : "previous" } });

    if (playhead >= 0.0)
        a.getDynamicObject()->setProperty ("from", juce::roundToInt (playhead));

    const auto r = app.run ("playlist.gotoMarker", a);

    if (! r.ok)
    {
        if (onStatus)
            onStatus (r.error, false);

        return false;   // sem marcador para lá: o trecho selecionado fica
    }

    setTimeSelection ({});
    app.setPlayStart ((int) r.value["at"]);   // sem a seleção, a agulha é o marcador

    const int at = (int) r.value["at"];
    anchorMarker = r.value["marker"].toString();

    if (playhead < 0.0)
        setNeedle (at);

    if (const auto v = visibleTicks(); at < v.getStart() || at > v.getEnd() - v.getLength() * 0.05)
        glideTo ({ juce::jmax (0.0, at - v.getLength() * 0.1), view().y, view().px });   // o marcador fora da vista: a vista anda até ele

    if (onStatus)
        onStatus (r.value["name"].toString() + " (" + positionName (at) + ")", false);

    return true;
}

bool PlaylistGrid::selectBetweenMarkers (const juce::String& from, const juce::String& to, bool loop)
{
    auto a = args ({ { "from", from }, { "loop", loop } });

    if (to.isNotEmpty())
        a.getDynamicObject()->setProperty ("to", to);

    const auto r = app.run ("playlist.selectMarkers", a);

    if (! r.ok)
    {
        if (onStatus)
            onStatus (r.error, true);

        return false;
    }

    const int start = (int) r.value["from"], end = (int) r.value["to"];
    timeSelection = { start, end };   // o app já tem (o comando pôs); a tela acompanha agora
    anchorMarker = from;

    if (playhead < 0.0)
        setNeedle (start);

    repaint();

    if (onStatus)
        onStatus ((loop ? "Laço de "_t : "Trecho de "_t) + positionName (start) + " a "_t + positionName (end)
                      + (loop ? ": a playlist toca em volta dele (SONG)."_t : ". O play toca em loop, e Exportar oferece só ele."_t), false);

    return true;
}

int PlaylistGrid::selectBlocksIn (juce::Range<int> range)
{
    selection.clear();

    for (auto& b : blocks)
        if (! b.takeRow && b.item.start < range.getEnd() && range.getStart() < b.item.end())
            selection.insert (b.item.id);

    repaint();
    return (int) selection.size();
}

//==============================================================================
// Marcadores na régua (bloco 1, 22/10)
juce::Rectangle<float> PlaylistGrid::markerBounds (const Marker& m) const
{
    const float w = juce::jlimit (24.0f, 140.0f, juce::GlyphArrangement::getStringWidth (theme::font (11.0f, theme::Weight::semibold), m.name) + 12.0f);
    return { tickToX (m.t), (float) rulerArea().getY() + 1.0f, w, 14.0f };
}

const Marker* PlaylistGrid::markerAt (juce::Point<float> p) const
{
    if (! rulerArea().toFloat().contains (p))
        return nullptr;

    for (auto it = markers.rbegin(); it != markers.rend(); ++it)   // o de cima (o mais à direita) ganha
        if (markerBounds (*it).expanded (1.0f, 2.0f).contains (p))
            return &*it;

    return nullptr;
}

void PlaylistGrid::addMarkerMenu (juce::PopupMenu& menu, int at)
{
    // as partes de um beat; "Outro nome..." abre a caixa de texto
    juce::PopupMenu names;
    juce::Component::SafePointer<PlaylistGrid> safe (this);

    auto add = [safe, at] (const juce::String& name)
    {
        return [safe, at, name]
        {
            if (safe == nullptr)
                return;

            const auto result = safe->app.run ("playlist.addMarker", args ({ { "at", at }, { "name", name } }));

            if (! result.ok && safe->onStatus)
                safe->onStatus (result.error, true);
        };
    };

    // ids a partir de 100: o menu da régua usa de 1 a 4 para o punch
    int id = 100;

    for (auto* name : { "Intro", "Verso", "Pré-refrão", "Refrão", "Ponte", "Drop", "Final", "Outro" })
        addAction (names, id++, juce::String::fromUTF8 (name), add (juce::String::fromUTF8 (name)));

    names.addSeparator();
    addAction (names, id, "Outro nome..."_t, [safe, at]
    {
        if (safe == nullptr)
            return;

        const auto result = safe->app.run ("playlist.addMarker", args ({ { "at", at } }));

        if (result.ok)
            safe->renameMarker (result.value["id"].toString(), {});
    });

    menu.addSectionHeader ("Marcador: as partes da música"_t);
    menu.addSubMenu ("Marcador aqui ("_t + positionName (at) + ")", names);
}

void PlaylistGrid::showMarkerMenu (const Marker& m)
{
    juce::PopupMenu menu;
    const auto id = m.id, name = m.name;
    juce::Component::SafePointer<PlaylistGrid> safe (this);

    menu.addSectionHeader (name + " (" + positionName (m.t) + ")");
    addAction (menu, 1, "Selecionar o trecho até o próximo (loop e exportação)"_t, [safe, id] { if (safe != nullptr) safe->selectMarkerRange (id); });

    // fatia 6: o laço, o trecho até outro marcador e os blocos do trecho (ids de 10 em diante)
    addAction (menu, 10, "Laço até o próximo (toca em volta, no SONG)"_t,
               [safe, id] { if (safe != nullptr) safe->selectBetweenMarkers (id, {}, true); });

    if (markers.size() > 1)
    {
        juce::PopupMenu range, loop;
        int n = 100;

        for (auto& other : markers)
        {
            if (other.id == id)
                continue;

            const auto otherId = other.id;
            const auto label = other.name + " (" + positionName (other.t) + ")";
            addAction (range, n, label, [safe, id, otherId] { if (safe != nullptr) safe->selectBetweenMarkers (id, otherId, false); });
            addAction (loop, 1000 + n, label, [safe, id, otherId] { if (safe != nullptr) safe->selectBetweenMarkers (id, otherId, true); });
            ++n;
        }

        menu.addSubMenu ("Trecho até... (Shift+clique no outro)"_t, range);
        menu.addSubMenu ("Laço até... (Ctrl+Shift+clique no outro)"_t, loop);
    }

    addAction (menu, 11, "Selecionar os blocos do trecho"_t, [safe, id]
    {
        if (safe == nullptr)
            return;

        const auto& p = safe->app.getModel().get();

        if (auto* mk = p.findMarker (id))
        {
            const int n = safe->selectBlocksIn ({ mk->t, p.markerEnd (*mk) });

            if (safe->onStatus)
                safe->onStatus (juce::String (n) + (n == 1 ? " bloco selecionado"_t : " blocos selecionados"_t)
                                    + " no trecho (Ctrl+C copia, Delete apaga, Shift+setas movem)."_t, false);
        }
    });
    addAction (menu, 12, "Ir ao próximo marcador (Alt+→)"_t, [safe] { if (safe != nullptr) safe->gotoMarker (true); });
    addAction (menu, 13, "Ir ao marcador anterior (Alt+←)"_t, [safe] { if (safe != nullptr) safe->gotoMarker (false); });
    menu.addSeparator();
    addAction (menu, 2, "Renomear..."_t, [safe, id, name] { if (safe != nullptr) safe->renameMarker (id, name); });
    addAction (menu, 3, "Apagar o marcador"_t, [safe, id]
    {
        if (safe != nullptr)
            safe->app.run ("playlist.removeMarker", args ({ { "marker", id } }));
    });

    menu.showMenuAsync (juce::PopupMenu::Options().withTargetScreenArea (localAreaToGlobal (markerBounds (m).toNearestInt())));
}

void PlaylistGrid::renameMarker (const juce::String& id, const juce::String& current)
{
    auto* w = new juce::AlertWindow ("Nome do marcador"_t, "Intro, verso, refrão, ponte..."_t, juce::MessageBoxIconType::NoIcon, this);
    w->addTextEditor ("name", current);
    w->addButton ("OK", 1, juce::KeyPress (juce::KeyPress::returnKey));
    w->addButton ("Cancelar", 0, juce::KeyPress (juce::KeyPress::escapeKey));

    auto& controller = app;   // a playlist pode ser refeita com o diálogo aberto: guarda só o app e o id

    w->enterModalState (true, juce::ModalCallbackFunction::create ([&controller, id, w] (int choice)
    {
        const auto name = w->getTextEditorContents ("name").trim();

        if (choice == 1 && name.isNotEmpty())
            controller.run ("playlist.updateMarker", args ({ { "marker", id }, { "name", name } }));
    }), true);
}

void PlaylistGrid::selectMarkerRange (const juce::String& id)
{
    const auto& p = app.getModel().get();

    if (auto* m = p.findMarker (id))
    {
        const int end = p.markerEnd (*m);
        setTimeSelection ({ m->t, end });
        app.run ("transport.setPosition", args ({ { "at", m->t } }));

        if (onStatus)
            onStatus ("Trecho "_t + m->name + ": de " + positionName (m->t) + " a "_t + positionName (end)
                          + ". O play toca em loop, e Exportar oferece só ele."_t, false);
    }
}

PlaylistGrid::PunchEdge PlaylistGrid::punchEdgeAt (juce::Point<float> p) const
{
    if (! punchOn || ! rulerArea().toFloat().contains (p))
        return PunchEdge::none;

    if (std::abs (p.x - tickToX (punchIn)) <= 5.0f)    return PunchEdge::in;
    if (std::abs (p.x - tickToX (punchOut)) <= 5.0f)   return PunchEdge::out;
    return PunchEdge::none;
}

juce::String PlaylistGrid::positionName (int tick) const
{
    // "5" no começo do compasso, "5.3" num tempo, "5.3.2" num passo
    const int barTicks = stepsPerBar * ticksPerStep, beatTicks = stepsPerBeat * ticksPerStep;
    const int bar = tick / barTicks + 1, beat = (tick % barTicks) / beatTicks + 1, step = (tick % beatTicks) / ticksPerStep + 1;

    if (tick % barTicks == 0)    return juce::String (bar);
    if (tick % beatTicks == 0)   return juce::String (bar) + "." + juce::String (beat);
    return juce::String (bar) + "." + juce::String (beat) + "." + juce::String (step);
}

void PlaylistGrid::showRulerMenu (double tick)
{
    // punch in/out: com o REC, só fica o que for gravado dentro da faixa vermelha
    const int barTicks = stepsPerBar * ticksPerStep;
    const int at = juce::jmax (0, snapNearest (tick));
    const int barStart = juce::jmax (0, (int) std::floor (tick / barTicks)) * barTicks;

    juce::PopupMenu menu;
    addMarkerMenu (menu, at);
    menu.addSeparator();

    // reamostrar (bloco 3): a música, ou o trecho selecionado, vira um áudio no fim (ids 200 em diante)
    const auto range = timeSelection;
    juce::Component::SafePointer<PlaylistGrid> safeGrid (this);
    addAction (menu, 200, range.isEmpty() ? "Reamostrar a música: vira um áudio no fim, para picotar"_t
                                              : "Reamostrar o trecho selecionado: vira um áudio no fim"_t,
               [safeGrid, range]
               {
                   if (safeGrid == nullptr)
                       return;

                   juce::MouseCursor::showWaitCursor();
                   const auto result = range.isEmpty() ? safeGrid->app.run ("project.resample")
                                                           : safeGrid->app.run ("project.resample", args ({ { "from", range.getStart() },
                                                                                                            { "to", range.getEnd() } }));
                   juce::MouseCursor::hideWaitCursor();

                   if (safeGrid->onStatus)
                       safeGrid->onStatus (result.ok ? "Reamostrado: o áudio está no fim da música, numa raia vazia (Ctrl+Z desfaz)."_t : result.error,
                                           ! result.ok);
               });
    // voz na playlist (27/10): editar por trecho, como numa fita (ids 210 em diante)
    menu.addSeparator();
    addAction (menu, 210, range.isEmpty() ? "Cortar na agulha (Ctrl+E)"_t : "Cortar nas bordas do trecho (Ctrl+E)"_t,
               [safeGrid] { if (safeGrid != nullptr) safeGrid->cutAtNeedle(); });

    if (! range.isEmpty())
    {
        addAction (menu, 211, "Apagar o trecho e puxar o resto (Ctrl+Delete)"_t,
                   [safeGrid] { if (safeGrid != nullptr) safeGrid->removeTimeSelection(); });
        addAction (menu, 212, "Abrir um espaço do tamanho do trecho (Ctrl+Insert)"_t,
                   [safeGrid] { if (safeGrid != nullptr) safeGrid->insertTimeSelection(); });
    }

    menu.addSeparator();
    menu.addSectionHeader ("Punch: gravar só um trecho"_t);
    menu.addItem (1, "Só o compasso "_t + positionName (barStart));
    menu.addItem (2, "Punch in aqui ("_t + positionName (at) + ")");
    menu.addItem (3, "Punch out aqui ("_t + positionName (juce::jmax (ticksPerStep, at)) + ")");
    menu.addSeparator();
    menu.addItem (4, punchOn ? "Desligar o punch"_t
                             : "Ligar o punch ("_t + positionName (punchIn) + " a "_t + positionName (punchOut) + ")",
                  punchOn || punchOut > punchIn);

    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this)
                                                  .withTargetScreenArea (localAreaToGlobal (juce::Rectangle<int> ((int) tickToX (tick), 0, 1, rulerHeight))),
                        [this, at, barStart, barTicks] (int choice)
                        {
                            juce::var a;

                            if (choice == 1)
                                a = args ({ { "start", barStart }, { "end", barStart + barTicks }, { "on", true } });
                            else if (choice == 2)
                                a = args ({ { "start", at }, { "end", punchOut > at + ticksPerStep ? punchOut : at + barTicks }, { "on", true } });
                            else if (choice == 3)
                            {
                                const int end = juce::jmax (ticksPerStep, at);
                                a = args ({ { "start", punchIn <= end - ticksPerStep ? punchIn : juce::jmax (0, end - barTicks) }, { "end", end }, { "on", true } });
                            }
                            else if (choice == 4)
                                a = args ({ { "on", ! punchOn } });
                            else
                                return;

                            const auto result = app.run ("record.setPunch", a);
                            if (! result.ok && onStatus) onStatus (result.error, true);
                        });
}

void PlaylistGrid::mouseDoubleClick (const juce::MouseEvent& e)
{
    // duplo clique no marcador: o trecho dele (até o próximo) vira a seleção de tempo, como no FL
    if (auto* m = markerAt (e.position))
    {
        selectMarkerRange (m->id);
        return;
    }

    if (rulerArea().toFloat().contains (e.position) && ! timeSelection.isEmpty())
    {
        setTimeSelection ({});
        return;
    }

    if (headerArea().toFloat().contains (e.position))
    {
        // o duplo clique no ponto do mudo é só mudo duas vezes, não renomear (bloco 4)
        if (const int lane = yToTrack (e.position.y); ! (juce::isPositiveAndBelow (lane, (int) tracks.size())
                                                          && laneLed (lane).expanded (4.0f).contains (e.position)))
            renameTrack (lane);

        return;
    }

    Drag part;

    // curva de ganho (10/12): o duplo clique num ponto apaga ele (o primeiro clique já pegou o ponto)
    {
        int index = -1, ms = 0;
        float db = 0.0f;

        if (const auto* b = blockAt (e.position, part); b != nullptr && part == Drag::curvePoint && ! b->item.locked
                                                        && gainCurveAt (*b, e.position, index, ms, db) && index >= 0)
        {
            auto pts = b->item.gainCurve;
            pts.erase (pts.begin() + index);
            setGainCurve (b->item.id, pts);
            return;
        }
    }

    if (auto* b = blockAt (e.position, part); b != nullptr && ! b->audio && onOpenPattern)
        onOpenPattern (b->item.ref);
    else if (b != nullptr && b->audio && ! b->takeRow && (tool == Tool::draw || tool == Tool::paint || tool == Tool::select))
        showProperties (b->item.id);   // playlist fatia 6: o duplo clique no áudio abre as propriedades dele
}

void PlaylistGrid::showProperties (const juce::String& id)
{
    const auto* b = findBlock (id);

    if (b == nullptr || ! b->audio)
        return;

    if (properties != nullptr)
        if (auto* box = properties->findParentComponentOfClass<juce::CallOutBox>())
            box->dismiss();

    auto panel = std::make_unique<BlockProperties> (app, id);
    properties = panel.get();
    const auto area = localAreaToGlobal (blockBounds (*b).getIntersection (gridArea().toFloat()).toNearestInt());

    if (isShowing())
        juce::CallOutBox::launchAsynchronously (std::move (panel), area, nullptr);
    else
        properties = nullptr;   // sem tela (o autoteste monta o painel sozinho)
}

bool PlaylistGrid::lockedFrom (int tick) const
{
    const auto& items = app.getModel().get().playlistItems;
    return std::any_of (items.begin(), items.end(), [tick] (const PlaylistItem& i) { return i.locked && i.end() > tick; });
}

bool PlaylistGrid::isLocked (const juce::String& id) const
{
    const auto* i = modelItem (id);
    return i != nullptr && i->locked;
}

void PlaylistGrid::lockedNotice()
{
    if (onStatus)
        onStatus ("Bloco travado: destrave nas propriedades (duplo clique) ou no menu dele."_t, false);
}

void PlaylistGrid::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
{
    settleDrag();   // aqui também: o Alt muda a altura da raia antes do glideTo
    const float delta = w.deltaY != 0.0f ? w.deltaY : w.deltaX;
    const float notches = delta / 0.14f;

    if (e.mods.isCommandDown() || rulerArea().contains (e.getPosition()))
    {
        // Ctrl+rodinha, ou a rodinha em cima da régua: zoom, e de perto a grade fica mais fina
        zoomBy (notches, e.position.x);
        return;
    }

    auto to = view();

    if (e.mods.isAltDown())
    {
        trackHeight = juce::jlimit (30, 120, trackHeight + juce::roundToInt (notches * 4.0f));
        layoutRows();
        repaint();   // as raias mudaram de altura; rolar já repinta só o que anda (viewMoved)
    }
    else if (e.mods.isShiftDown() || w.deltaX != 0.0f)
    {
        to.scroll -= notches * 80.0f / to.px;
    }
    else
    {
        to.y -= notches * 40.0f;
    }

    glideTo (to);
}

bool PlaylistGrid::keyPressed (const juce::KeyPress& key)
{
    // a tecla vale para o que está na tela, também a que segue para a janela (Ctrl+S). O A segurado repete, e não conta
    if (! (stretchKey && key == juce::KeyPress ('a')))
        settleDrag();

    // As ferramentas e a edição: a tecla de cada ação está no KeyMap (contexto da playlist), com as de sempre nos
    // dois presets, e o usuário troca no editor de atalhos. Ação que não se aplica agora (Delete sem seleção)
    // deixa a tecla seguir para a janela.
    if (const auto id = app.getKeyMap().actionFor (key, KeyMap::playlistContext); id.isNotEmpty() && runShortcut (id, key))
        return true;

    // Segurar A: a borda do áudio estica no tempo (como no FL 2026). Vale com o teclado-piano ligado,
    // porque o A não é nota. Solta no keyStateChanged. (Tecla de segurar: fica fora do KeyMap.)
    if (key == juce::KeyPress ('a'))
    {
        if (! stretchKey)
        {
            stretchKey = true;
            updateCursor();
        }

        return true;
    }

    if (key.getKeyCode() == juce::KeyPress::escapeKey && (! selection.empty() || ! timeSelection.isEmpty()))
    {
        selection.clear();
        setTimeSelection ({});
        return true;
    }

    return false;
}

bool PlaylistGrid::runShortcut (const juce::String& id, const juce::KeyPress& key)
{
    // Voz na playlist (27/10): editar por trecho de tempo, como numa fita.
    if (id == "playlist.cutAtNeedle")      { cutAtNeedle(); return true; }
    if (id == "playlist.removeTime")       { removeTimeSelection(); return true; }
    if (id == "playlist.insertTime")       { insertTimeSelection(); return true; }
    if (id == "playlist.splitByChannel")   { splitByChannel ({}); return true; }   // bloco por canal (16/11)

    if (id == "playlist.delete")
    {
        if (selection.empty())
            return false;

        deleteSelection();
        return true;
    }

    // playlist fatia 6: zoom na seleção e na música inteira; pular de marcador
    if (id == "playlist.zoomSelection")    { zoomToSelection(); return true; }
    if (id == "playlist.zoomSong")         { zoomToSong(); return true; }
    if (id == "playlist.nextMarker")       { gotoMarker (true); return true; }
    if (id == "playlist.previousMarker")   { gotoMarker (false); return true; }

    if (id == "playlist.selectAll")        { selectAll(); return true; }
    if (id == "playlist.copy")             { copySelection(); return true; }
    if (id == "playlist.cut")              { copySelection(); deleteSelection(); return true; }
    if (id == "playlist.paste")            { paste(); return true; }
    if (id == "playlist.duplicate")        { duplicateSelection(); return true; }

    // a seleção anda pela grade (para os lados) ou de raia (para cima e para baixo)
    if (id.startsWith ("playlist.move"))
    {
        if (selection.empty())
            return false;

        const int step = juce::jmax (ticksPerStep, getSnapTicks());

        if (id == "playlist.moveLeft")     { moveSelectionBy (-step, 0); return true; }
        if (id == "playlist.moveRight")    { moveSelectionBy (step, 0); return true; }
        if (id == "playlist.moveUp")       { moveSelectionBy (0, -1); return true; }
        if (id == "playlist.moveDown")     { moveSelectionBy (0, 1); return true; }
        return false;
    }

    // Daqui para baixo, as ações que nasceram numa letra só. Com o teclado-piano ligado a letra vira nota (no
    // MainComponent); se o usuário pôs a ação numa tecla com Ctrl ou Alt, ou numa tecla que não é de texto, ela vale.
    const auto mods = key.getModifiers();
    const int code = key.getKeyCode();

    if (! singleKeyShortcuts && ! mods.isCommandDown() && ! mods.isAltDown() && code > 32 && code < 127)
        return false;

    const std::pair<const char*, Tool> tools[] = { { "playlist.tool.draw", Tool::draw }, { "playlist.tool.paint", Tool::paint },
                                                   { "playlist.tool.slice", Tool::slice }, { "playlist.tool.erase", Tool::erase },
                                                   { "playlist.tool.select", Tool::select }, { "playlist.tool.mute", Tool::mute },
                                                   { "playlist.tool.slip", Tool::slip }, { "playlist.tool.play", Tool::play },
                                                   { "playlist.tool.zoom", Tool::zoom } };

    for (auto& [name, t] : tools)
    {
        if (id == name)
        {
            setTool (t);
            if (onToolChanged) onToolChanged();
            return true;
        }
    }

    if (id == "playlist.follow")
    {
        setFollowing (! isFollowing());

        if (onStatus)
            onStatus (isFollowing() ? "Seguir a reprodução: ligado. A tela anda com a agulha, página por página."_t
                                    : "Seguir a reprodução: desligado. A tela fica onde você deixar."_t, false);

        return true;
    }

    return false;
}

bool PlaylistGrid::keyStateChanged (bool)
{
    if (stretchKey && ! juce::KeyPress::isKeyCurrentlyDown ('a'))
    {
        stretchKey = false;
        updateCursor();
    }

    return false;   // o teclado-piano, no MainComponent, também acompanha as teclas
}

void PlaylistGrid::focusLost (FocusChangeType)
{
    stretchKey = false;   // o A solto fora da playlist não chega aqui
}

juce::String PlaylistGrid::getTooltip()
{
    if (headerArea().toFloat().contains (hoverPos))
        return "Duplo clique renomeia a raia. Botão direito: gravar nesta raia (escolher a entrada já arma)."_t;

    if (rulerArea().toFloat().contains (hoverPos))
    {
        if (auto* m = markerAt (hoverPos))
            return m->name + " (" + positionName (m->t) + "): clique leva a agulha para cá; duplo clique seleciona o trecho até o "
                   "próximo marcador (loop e exportação); arraste para mover; botão direito renomeia ou apaga."_t;

        if (punchOn)
            return "Punch: com o REC, grava só de "_t + positionName (punchIn) + " a "_t + positionName (punchOut)
                   + ". Arraste as pontas da faixa vermelha; botão direito muda ou desliga."_t;

        if (! timeSelection.isEmpty())
            return "Trecho de "_t + positionName (timeSelection.getStart()) + " a " + positionName (timeSelection.getEnd())
                   + ": o loop e o começo do play. Gravando com o loop, cada volta vira um take. Ctrl+B repete, e Exportar oferece só ele."
                     " Duplo clique limpa."_t;

        return "Clique: o play e a gravação começam daqui. Ctrl+arrastar: seleciona um trecho. Botão direito: marcador (intro, refrão...) "
               "e punch. Alt+T: marcador na agulha. Rodinha: zoom."_t;
    }

    if (! gridArea().toFloat().contains (hoverPos))
        return {};

    Drag part;

    if (auto* b = blockAt (hoverPos, part))
    {
        if (const auto pill = pillBounds (*b); ! pill.isEmpty() && pill.contains (hoverPos))
            return juce::String (groupTakes[b->item.takeGroup]) + " takes: clique para abrir e escolher o take de cada trecho"_t;

        if (part == Drag::fadeIn || part == Drag::fadeOut)
            return "Arraste para o fade "_t + (part == Drag::fadeIn ? "de entrada"_t : "de saída"_t) + " (agora "
                   + juce::String (part == Drag::fadeIn ? b->item.fadeIn : b->item.fadeOut, 2).replaceCharacter ('.', ',') + " s)";

        if (part == Drag::curvePoint)
            return "Curva de ganho: clique na linha cria um ponto, arraste para mover; duplo clique ou botão direito apaga o ponto."_t;

        if (part == Drag::gain)
            return "Arraste para cima ou para baixo: o ganho do bloco (agora "_t + juce::String (b->item.gainDb, 1).replaceCharacter ('.', ',')
                   + " dB). Com Shift, mais fino."_t;

        if (b->takeRow)
            return b->item.muted ? "Usar o Take "_t + juce::String (b->item.take) + " neste trecho (clique)"_t
                                 : "O Take "_t + juce::String (b->item.take) + " toca neste trecho"_t;

        if (b->item.takeGroup.isNotEmpty())
            return "Take "_t + juce::String (b->item.take) + " de " + juce::String (groupTakes[b->item.takeGroup])
                   + ": arraste para mover os takes juntos. Cortar (C) corta todos no mesmo ponto; \"takes\" abre o grupo."_t;

        if (b->audio)
            return b->name + (b->item.stretch != 1.0 ? " (" + stretchLabel (b->item.stretch) + ")" : juce::String())
                   + ": arraste as bordas para aparar; segure A para esticar no tempo. Shift+arraste copia, "
                     "botão direito apaga, a setinha abre o menu do bloco."_t;

        return b->name + ": duplo clique abre o padrão. Borda direita muda a duração, Shift+arraste copia. "
                         "A setinha: tocar só um canal do padrão, ou separar o bloco por canal."_t;
    }

    return "Clique coloca \""_t + brushName + "\". Ctrl+arrastar seleciona, botão direito apaga, Ctrl+roda faz zoom. "
           "Ferramentas: P B C D E T S Y."_t;
}

//==============================================================================
bool PlaylistGrid::isInterestedInFileDrag (const juce::StringArray& files)
{
    for (auto& f : files)
        if (isAudioFile (f))
            return true;

    return false;
}

void PlaylistGrid::fileDragEnter (const juce::StringArray&, int x, int y)
{
    dragOver = true;
    dropPos = { x, y };
    repaint();
}

void PlaylistGrid::fileDragMove (const juce::StringArray&, int x, int y)
{
    auto repaintMark = [this]
    {
        const int at = snapDown (xToTick ((float) dropPos.x));
        repaintSpan (at, at);
    };

    repaintMark();
    dropPos = { x, y };
    repaintMark();
}

void PlaylistGrid::fileDragExit (const juce::StringArray&)
{
    dragOver = false;
    repaint();
}

namespace
{
    juce::String draggedSample (const juce::DragAndDropTarget::SourceDetails& details)
    {
        const auto text = details.description.toString();
        return text.startsWith (SampleBrowser::dragPrefix) ? text.fromFirstOccurrenceOf (SampleBrowser::dragPrefix, false, false)
                                                           : juce::String();
    }
}

bool PlaylistGrid::isInterestedInDragSource (const SourceDetails& details)
{
    const auto path = draggedSample (details);
    return path.isNotEmpty() && isAudioFile (path);
}

void PlaylistGrid::itemDragEnter (const SourceDetails& details)
{
    fileDragEnter ({ draggedSample (details) }, details.localPosition.x, details.localPosition.y);
}

void PlaylistGrid::itemDragMove (const SourceDetails& details)
{
    fileDragMove ({ draggedSample (details) }, details.localPosition.x, details.localPosition.y);
}

void PlaylistGrid::itemDragExit (const SourceDetails&)
{
    fileDragExit ({});
}

void PlaylistGrid::itemDropped (const SourceDetails& details)
{
    filesDropped ({ draggedSample (details) }, details.localPosition.x, details.localPosition.y);
}

void PlaylistGrid::filesDropped (const juce::StringArray& files, int x, int y)
{
    dragOver = false;
    int track = yToTrack ((float) y);
    const int start = snapDown (xToTick ((float) x));
    int placed = 0;

    CommandRegistry::ScopedGesture gesture (app.getCommands(), "Colocar áudio na playlist"_t);

    for (auto& f : files)
    {
        if (! isAudioFile (f))
            continue;

        const auto result = app.run ("playlist.addItem", args ({ { "path", f }, { "track", track + 1 }, { "start", start } }));

        if (! result.ok)
        {
            if (onStatus) onStatus (result.error, true);
            continue;
        }

        ++placed;
        selectedItem = result.value["item"].toString();
        brushKind = "audio";
        brushRef = result.value["ref"].toString();
        brushFile = {};
        brushChannel = {};
        track = juce::jmin (track + 1, juce::jmax (0, (int) tracks.size() - 1));
    }

    // O áudio da playlist só toca no SONG (revisão de iniciante, 22/10): no PAT, o Espaço tocaria o padrão vazio.
    // Passa para o SONG no mesmo passo de desfazer.
    const bool toSong = placed > 0 && ! app.getModel().get().songMode;

    if (toSong)
        app.run ("transport.setSongMode", args ({ { "on", true } }));

    const auto songNote = toSong ? juce::String (" Passei para SONG: o Espaço toca a playlist."_t) : juce::String();

    if (placed > 0 && onStatus)
        onStatus ((placed == 1 ? "Clipe de áudio colocado na playlist."_t : juce::String (placed) + " clipes de áudio colocados na playlist."_t)
                      + songNote, false);

    // o beat em um gesto (gravar voz): no projeto vazio, o BPM vai para o do beat (pelo nome do arquivo ou pela
    // análise), no mesmo passo de desfazer; com mais coisa na playlist, só diz o andamento dele
    if (placed == 1)
    {
        const double before = app.getModel().get().bpm;
        const auto matched = app.run ("audio.matchBpm", args ({ { "item", selectedItem }, { "auto", true }, { "background", true } }));   // (fluidez) a análise numa thread
        const double bpmFound = matched.ok ? (double) matched.value["bpm"] : 0.0;
        const auto how = matched.value["source"].toString() == "nome" ? "pelo nome do arquivo"_t : "pela análise"_t;

        if (matched.ok && (bool) matched.value["applied"] && onStatus)
            onStatus ("Beat em "_t + juce::String (bpmFound, 2).trimCharactersAtEnd ("0").trimCharactersAtEnd (".") + " BPM (" + how
                          + "): o projeto foi para esse andamento. Errou o dobro ou a metade? A setinha do bloco acerta."_t + songNote, false);
        else if (matched.ok)
        {
            // um loop (até 32 s) fora do tempo do projeto entra no BPM dele sem mudar o tom, como o warp do Ableton
            // (bloco 3); um beat inteiro só avisa, como antes
            const auto warped = app.run ("audio.warpToProject", args ({ { "item", selectedItem }, { "auto", true }, { "background", true } }));

            if (warped.ok && (bool) warped.value["applied"] && onStatus)
                onStatus ("O loop estava em "_t + juce::String ((double) warped.value["bpm"], 2).trimCharactersAtEnd ("0").trimCharactersAtEnd (".")
                              + " BPM (" + how + ") e já toca nos "_t + juce::String (before, 2).trimCharactersAtEnd ("0").trimCharactersAtEnd (".")
                              + " do projeto, com o mesmo tom. A setinha do bloco volta ao tempo do arquivo."_t + songNote, false);
            else if (std::abs (bpmFound - before) > 0.01 && onStatus)
                onStatus ("O áudio parece estar em "_t + juce::String (bpmFound, 2).trimCharactersAtEnd ("0").trimCharactersAtEnd (".") + " BPM ("
                              + how + "); o projeto está em "_t + juce::String (before, 2).trimCharactersAtEnd ("0").trimCharactersAtEnd (".")
                              + ". A setinha do bloco acerta."_t + songNote, false);
        }
    }

    refresh (app.getModel().get());
}

//==============================================================================
Playlist::Playlist (AppController& a) : app (a), grid (a), lanes (a)
{
    for (int i = 0; i < (int) std::size (snapOptions); ++i)
    {
        if (i == barOption || i == noGridOption)
            snapBox.addSeparator();

        if (i == firstTripletOption)
            snapBox.addSectionHeading ("Tercinas");

        snapBox.addItem (snapOptions[i].name, i + 1);
    }

    // abre na Auto (pedido do usuário, 21/10): no compasso, o bloco pulava 96 px e o vocal não
    // saía do lugar do compasso; a Auto encaixa no tempo e fica mais fina com o zoom, como a Line do FL
    snapBox.setSelectedId (1, juce::dontSendNotification);
    theme::styleComboBox (snapBox, Icon::magnet);
    snapBox.setTooltip ("Grade: onde os blocos encaixam. Na Auto, ela segue o zoom (Ctrl+rodinha, ou a rodinha em cima da régua): "
                        "de perto fica mais fina, até 1/16 de passo. Segure Alt enquanto arrasta para ignorar."_t);
    snapBox.onChange = [this]
    {
        const int index = juce::jlimit (0, (int) std::size (snapOptions) - 1, snapBox.getSelectedId() - 1);
        grid.setSnap (snapOptions[(size_t) index].ticks);
        updateSnapLabel();
    };
    snapBox.setWantsKeyboardFocus (false);

    toolSwitch.setItems ({
        { "Desenhar", Icon::pencil,  "Desenhar (P): clique coloca o bloco escolhido, arrastar move. Ctrl+arrastar seleciona."_t },
        { "Pintar",   Icon::brush,   "Pintar (B): arraste para a direita e os blocos entram um atrás do outro."_t },
        { "Cortar",   Icon::scissors, "Cortar (C): clique num bloco, ou arraste na vertical por várias raias. Alt corta fora da grade."_t },
        { "Apagar",   Icon::eraser,  "Apagar (D): clique ou arraste por cima dos blocos."_t },
        { "Selecionar", Icon::select, "Selecionar (E): arraste uma caixa, Shift soma. Ctrl+C, Ctrl+V, Ctrl+B duplica, Delete apaga."_t },
        { "Mudo",     Icon::speaker, "Mudo (T): clique ou arraste por cima para calar só esses blocos."_t },
        { "Deslizar", Icon::slip,    "Deslizar (S): arraste para andar com o conteúdo dentro do bloco, sem mexer nas bordas."_t },
        { "Tocar",    Icon::play,    "Tocar (Y): clique para tocar a partir dali."_t },
        { "Zoom",     Icon::search,  "Zoom (Z): arraste uma caixa para enquadrar o trecho, o clique aproxima, o botão direito volta. "
                                     "Shift+Z: zoom na seleção; Alt+Z: a música inteira."_t } });
    toolSwitch.setLabels (SegmentedControl::Labels::selected);   // nove ícones: só a ferramenta escolhida mostra o nome
    toolSwitch.setSelected (0);
    toolSwitch.onChange = [this] (int index) { grid.setTool ((PlaylistGrid::Tool) index); };
    toolSwitch.setWantsKeyboardFocus (false);

    songButton.setTooltip ("Muda para o modo SONG: o play passa a tocar a playlist inteira"_t);
    songButton.onClick = [this] { app.run ("transport.setSongMode", args ({ { "on", true } })); };
    songButton.setWantsKeyboardFocus (false);

    // Gravar voz (fatia 8, revisão de iniciante de 22/10): um clique arma a trilha "Voz" (cria, se não tem), conta e
    // grava; gravando, o mesmo botão para e guarda o take
    voiceButton.setTooltip ("Gravar voz: arma a trilha Voz (cria, se não tem), liga a contagem (o último tamanho; 1 compasso no começo) e grava. "
                            "Clique de novo para parar."_t);
    voiceButton.onClick = [this]
    {
        if (auto* rec = app.recorder(); rec != nullptr && rec->isRecording())
        {
            app.run ("transport.stop");
            return;
        }

        const auto prepared = app.run ("record.voice");

        if (! prepared.ok)
        {
            if (onStatus) onStatus (prepared.error, true);
            return;
        }

        app.run ("transport.play");
    };
    voiceButton.setWantsKeyboardFocus (false);

    // Seguir a reprodução: aceso enquanto a tela acompanha a agulha; rolar ou dar zoom apaga até tocar de novo
    followButton.setNeutralWhenOn (true);   // é da vista, não é som ligado: sem laranja
    followButton.setTooltip ("Seguir a reprodução (F): tocando, a tela anda com a agulha, página por página. "
                             "Rolar ou dar zoom desliga até você tocar de novo ou clicar aqui."_t);
    followButton.setToggleState (grid.isFollowing(), juce::dontSendNotification);
    followButton.onClick = [this] { grid.setFollowing (! grid.isFollowing()); };
    followButton.setWantsKeyboardFocus (false);
    grid.onFollowChanged = [this] { followButton.setToggleState (grid.isFollowing(), juce::dontSendNotification); };

    grid.onStatus = [this] (const juce::String& m, bool e) { if (onStatus) onStatus (m, e); };
    grid.onOpenPattern = [this] (const juce::String& id) { if (onOpenPattern) onOpenPattern (id); };
    grid.onBrushChanged = [this] { repaint (0, 0, getWidth(), toolbarHeight); };
    grid.onToolChanged = [this] { toolSwitch.setSelected ((int) grid.getTool()); };
    grid.onGridChanged = [this] { updateSnapLabel(); };
    grid.onViewChanged = [this] { lanes.setView (grid.getScrollTicks(), grid.getPxPerTick()); };

    lanes.getSnapTicks = [this] { return grid.getSnapTicks(); };
    lanes.onHeightChanged = [this] { resized(); };
    lanes.onStatus = [this] (const juce::String& m, bool e) { if (onStatus) onStatus (m, e); };

    // arranjos alternativos (08/12): os itens 1..N trocam; os de 1000 em diante são ações
    theme::styleComboBox (arrangementBox, Icon::pattern);
    arrangementBox.setTooltip ("Arranjos: versões da música com os mesmos padrões e o mesmo mixer (a versão curta, a "
                               "estendida, a do clipe). Cada um tem a própria playlist e os próprios marcadores."_t);
    arrangementBox.setWantsKeyboardFocus (false);
    arrangementBox.onChange = [this]
    {
        const int id = arrangementBox.getSelectedId();
        const int active = app.getModel().get().activeArrangement;

        if (id >= 1 && id < 1000 && id - 1 != active)
            app.run ("arrangement.select", args ({ { "index", id - 1 } }));
        else if (id == 1000 || id == 1001)
            app.run ("arrangement.add", args ({ { "clone", id == 1001 } }));
        else if (id == 1002)
            askArrangementName();
        else if (id == 1003)
            app.run ("arrangement.delete");

        arrangementsShown.clear();   // volta a mostrar o ativo (e a lista nova, se mudou)
        fillArrangements (app.getModel().get());
    };

    addAndMakeVisible (snapBox);
    addAndMakeVisible (arrangementBox);
    addAndMakeVisible (toolSwitch);
    addChildComponent (songButton);
    addAndMakeVisible (voiceButton);
    addAndMakeVisible (followButton);
    addAndMakeVisible (grid);
    addAndMakeVisible (lanes);
    updateSnapLabel();
}

void Playlist::updateSnapLabel()
{
    // A Auto mostra a divisão do zoom de agora: "Auto: tempo". A seleção é lida antes de trocar o
    // nome, porque o getSelectedId() do JUCE dá 0 quando o texto à vista não bate com o do item.
    const bool showing = snapBox.getSelectedId() == 1;
    snapBox.changeItemText (1, "Auto: " + grid.getAutoGridName());

    if (showing)
        snapBox.setSelectedId (1, juce::dontSendNotification);   // o texto à vista só muda assim
}

void Playlist::fillArrangements (const Project& p)
{
    juce::StringArray names;

    if (p.arrangements.empty())
        names.add ("Arranjo 1"_t);

    for (auto& a : p.arrangements)
        names.add (a.name);

    const auto shown = names.joinIntoString ("|") + "#" + juce::String (p.activeArrangement);

    if (shown == arrangementsShown)
        return;

    arrangementsShown = shown;
    arrangementBox.clear (juce::dontSendNotification);

    for (int i = 0; i < names.size(); ++i)
        arrangementBox.addItem (names[i], i + 1);

    arrangementBox.addSeparator();
    arrangementBox.addItem ("Novo arranjo (playlist vazia)"_t, 1000);
    arrangementBox.addItem ("Duplicar este arranjo"_t, 1001);
    arrangementBox.addItem ("Renomear este arranjo..."_t, 1002);
    arrangementBox.addItem ("Apagar este arranjo"_t, 1003);
    arrangementBox.setItemEnabled (1003, names.size() > 1);
    arrangementBox.setSelectedId (p.activeArrangement + 1, juce::dontSendNotification);
}

void Playlist::askArrangementName()
{
    const auto& p = app.getModel().get();
    const auto current = p.arrangements.empty() ? juce::String ("Arranjo 1"_t) : p.arrangements[(size_t) p.activeArrangement].name;
    renameDialog = std::make_unique<juce::AlertWindow> ("Renomear o arranjo"_t, "O nome aparece no seletor da playlist."_t,
                                                        juce::MessageBoxIconType::NoIcon, this);
    renameDialog->addTextEditor ("name", current, "Nome"_t);
    renameDialog->addButton ("Renomear", 1, juce::KeyPress (juce::KeyPress::returnKey));
    renameDialog->addButton ("Cancelar", 0, juce::KeyPress (juce::KeyPress::escapeKey));

    juce::Component::SafePointer<Playlist> safe (this);
    renameDialog->enterModalState (true, juce::ModalCallbackFunction::create ([safe] (int choice)
    {
        if (safe == nullptr)
            return;

        const auto name = safe->renameDialog != nullptr ? safe->renameDialog->getTextEditorContents ("name").trim() : juce::String();
        juce::MessageManager::callAsync ([safe] { if (safe != nullptr) safe->renameDialog.reset(); });   // fora do aviso dele

        if (choice == 1 && name.isNotEmpty())
            safe->app.run ("arrangement.rename", args ({ { "to", name } }));
    }), false);
}

void Playlist::refresh (const Project& p)
{
    fillArrangements (p);
    songMode = p.songMode;
    songButton.setVisible (! songMode);
    grid.refresh (p);
    lanes.refresh (p);
    repaint (0, 0, getWidth(), toolbarHeight);
}

void Playlist::paint (juce::Graphics& g)
{
    using namespace theme;
    auto bar = getLocalBounds().removeFromTop (toolbarHeight);
    g.setColour (colour::panel);
    g.fillRect (bar);
    g.setColour (colour::line);
    g.fillRect (bar.removeFromBottom (1));

    bar.reduce (metric::pad, 0);
    bar.removeFromLeft (arrangementBox.getRight() + metric::gap);

    // o que um clique na grade coloca: pílula com o ícone do padrão e o nome
    g.setColour (colour::textFaint);
    g.setFont (font (type::small, Weight::medium));
    g.drawText ("Clique coloca", bar.removeFromLeft (86), juce::Justification::centredLeft);

    const auto name = grid.getBrushName();
    const float nameWidth = juce::GlyphArrangement::getStringWidth (font (type::body, Weight::semibold), name);
    const auto brush = bar.removeFromLeft (juce::jmin (260, juce::roundToInt (nameWidth) + 42))
                          .withSizeKeepingCentre (juce::jmin (260, juce::roundToInt (nameWidth) + 42), metric::control).toFloat();
    g.setColour (colour::raised);
    g.fillRoundedRectangle (brush, metric::radius);
    icons::draw (g, Icon::pattern, { brush.getX() + 10.0f, brush.getCentreY() - 8.0f, 16.0f, 16.0f }, colour::textDim);
    g.setColour (colour::text);
    g.setFont (font (type::body, Weight::semibold));
    g.drawText (name, brush.withTrimmedLeft (33.0f).withTrimmedRight (8.0f), juce::Justification::centredLeft, true);

    auto right = bar;
    right.removeFromRight (voiceButton.getWidth() + metric::gap);
    right.removeFromRight (followButton.getWidth() + metric::gap);

    if (! songMode)
        right.removeFromRight (songButton.getWidth() + metric::gap);

    g.setColour (songMode ? colour::textDim : colour::textFaint);
    g.setFont (font (type::body, Weight::medium));
    g.drawText (songMode ? "Modo SONG: o play toca a playlist"_t : "Modo PAT: o play toca só o padrão"_t,
                right, juce::Justification::centredRight, true);
}

void Playlist::resized()
{
    auto r = getLocalBounds();
    auto bar = r.removeFromTop (toolbarHeight).withSizeKeepingCentre (r.getWidth() - 2 * theme::metric::gap, theme::metric::control);
    lanes.setBounds (r.removeFromBottom (juce::jmin (lanes.getIdealHeight(), r.getHeight() / 2)));   // a grade fica com a maior parte
    grid.setBounds (r);
    snapBox.setBounds (bar.removeFromLeft (156));
    bar.removeFromLeft (theme::metric::gap);
    toolSwitch.setBounds (bar.removeFromLeft (toolSwitch.getIdealWidth()));
    bar.removeFromLeft (theme::metric::gap);
    arrangementBox.setBounds (bar.removeFromLeft (170));
    voiceButton.setBounds (bar.removeFromRight (voiceButton.getIdealWidth (theme::metric::control)));
    bar.removeFromRight (theme::metric::gap);
    followButton.setBounds (bar.removeFromRight (followButton.getIdealWidth (theme::metric::control)));
    bar.removeFromRight (theme::metric::gap);
    songButton.setBounds (bar.removeFromRight (songButton.getIdealWidth (theme::metric::control)));
}

//==============================================================================
// Voz na playlist (27/10): editar o áudio gravado por trecho de tempo, como numa fita.

int PlaylistGrid::needleTicks() const
{
    return playhead >= 0.0 ? juce::roundToInt (playhead) : app.playStart();   // tocando, onde o play está
}

void PlaylistGrid::cutAtNeedle()
{
    // com uma seleção de tempo, corta nas duas bordas dela; senão, na agulha. Com blocos selecionados, só neles.
    std::vector<int> points;

    if (! timeSelection.isEmpty())
        points = { timeSelection.getStart(), timeSelection.getEnd() };
    else
        points = { needleTicks() };

    juce::Array<juce::var> only;

    for (auto& id : selection)
        if (! isLocked (id))
            only.add (id);

    // o travado não é cortado (fatia 6): sem seleção, a lista vira todos os outros
    const auto& all = app.getModel().get().playlistItems;
    const bool anyLocked = std::any_of (all.begin(), all.end(), [] (const PlaylistItem& i) { return i.locked; });

    if (only.isEmpty() && selection.empty() && anyLocked)
        for (auto& i : all)
            if (! i.locked)
                only.add (i.id);

    if (only.isEmpty() && (anyLocked || ! selection.empty()))
        return lockedNotice();

    app.getCommands().beginGesture ("Cortar aqui"_t);
    int pieces = 0;

    for (int at : points)
    {
        auto a = args ({ { "at", at } });

        if (! only.isEmpty())
            a.getDynamicObject()->setProperty ("items", only);

        if (const auto r = app.run ("playlist.cutAt", a); r.ok)
        {
            if (auto* list = r.value["items"].getArray())
            {
                pieces += list->size();

                if (! only.isEmpty())   // o pedaço novo também é dos selecionados: a outra borda corta nele
                    for (auto& id : *list)
                        only.add (id);
            }
        }
    }

    app.getCommands().endGesture();

    if (onStatus)
        onStatus (pieces > 0 ? juce::String (pieces) + (pieces == 1 ? " corte"_t : " cortes"_t)
                                 + (timeSelection.isEmpty() ? " na agulha (Ctrl+Z desfaz)."_t : " nas bordas do trecho (Ctrl+Z desfaz)."_t)
                             : (timeSelection.isEmpty() ? "Nenhum bloco passa pela agulha."_t : "Nenhum bloco passa pelas bordas do trecho."_t),
                  pieces == 0);
}

void PlaylistGrid::removeTimeSelection()
{
    if (timeSelection.isEmpty())
    {
        if (onStatus)
            onStatus ("Selecione um trecho na régua (Ctrl+arrastar) para apagar e puxar o resto."_t, true);

        return;
    }

    const auto range = timeSelection;

    if (lockedFrom (range.getStart()))
        return lockedNotice();   // o apagar por trecho cortaria ou puxaria um bloco travado (fatia 6)

    const auto r = app.run ("playlist.removeSpace", args ({ { "from", range.getStart() }, { "to", range.getEnd() } }));
    selection.clear();
    setTimeSelection ({});

    if (onStatus)
        onStatus (r.ok ? "Trecho de "_t + positionName (range.getStart()) + " a " + positionName (range.getEnd())
                             + " apagado; o resto andou para trás (Ctrl+Z desfaz)."_t
                       : r.error,
                  ! r.ok);
}

void PlaylistGrid::insertTimeSelection()
{
    if (timeSelection.isEmpty())
    {
        if (onStatus)
            onStatus ("Selecione um trecho na régua (Ctrl+arrastar): o espaço aberto tem o tamanho dele."_t, true);

        return;
    }

    const auto range = timeSelection;

    if (lockedFrom (range.getStart()))
        return lockedNotice();   // abrir espaço cortaria ou empurraria um bloco travado (fatia 6)

    const auto r = app.run ("playlist.insertSpace", args ({ { "at", range.getStart() }, { "length", range.getLength() } }));

    if (onStatus)
        onStatus (r.ok ? "Espaço aberto em "_t + positionName (range.getStart()) + "; o resto andou para a frente (Ctrl+Z desfaz)."_t
                       : r.error,
                  ! r.ok);
}

void PlaylistGrid::addVoiceMenu (juce::PopupMenu& menu, const PlaylistItem& item)
{
    // ids de 60 em diante, cada item com a ação dele (o callback do showBlockMenu ignora de 60 para cima)
    juce::Component::SafePointer<PlaylistGrid> safe (this);
    const auto id = item.id;
    auto run = [safe] (const juce::String& command, const juce::var& a, const juce::String& done)
    {
        if (safe == nullptr)
            return;

        const auto r = safe->app.run (command, a);

        if (safe->onStatus)
            safe->onStatus (r.ok ? done : r.error, ! r.ok);
    };

    menu.addSectionHeader ("Voz: tom, curvas dos fades e limpeza"_t);

    // o tom do bloco: transpõe só ele, sem canal novo e sem mudar o tempo
    juce::PopupMenu pitch;
    int next = 60;

    for (int st : { 12, 7, 5, 2, 1, 0, -1, -2, -5, -7, -12 })
    {
        const auto name = st == 0 ? "Original (0)"_t : (st > 0 ? "+" : "") + juce::String (st) + (std::abs (st) == 1 ? " semitom"_t : " semitons"_t);
        juce::PopupMenu::Item i (name);
        i.itemID = next++;
        i.isTicked = std::abs (item.pitch - (float) st) < 0.005f;
        i.action = [run, id, st, name] { run ("audio.setPitch", args ({ { "item", id }, { "semitones", st } }),
                                              "Tom do bloco: "_t + name + " (Ctrl+Z desfaz)."_t); };
        pitch.addItem (std::move (i));
    }

    const auto pitchNow = item.pitch == 0.0f ? juce::String ("0") : (item.pitch > 0.0f ? "+" : "") + juce::String (item.pitch, 2).trimCharactersAtEnd ("0").trimCharactersAtEnd (".");
    menu.addSubMenu ("Tom do bloco ("_t + pitchNow.replaceCharacter ('.', ',') + " st)", pitch);

    // as curvas dos fades (também arrastando a alça para cima ou para baixo)
    const std::pair<int, juce::String> curves[] = { { fadeCurveLinear, "Reta"_t }, { fadeCurveConvex, "Rápida"_t },
                                                    { fadeCurveConcave, "Lenta"_t }, { fadeCurveS, "Em S"_t } };

    for (int side = 0; side < 2; ++side)
    {
        juce::PopupMenu sub;
        const int now = side == 0 ? item.fadeInCurve : item.fadeOutCurve;

        for (auto& [curve, label] : curves)
        {
            juce::PopupMenu::Item i (label);
            i.itemID = 71 + side * 4 + curve;
            i.isTicked = now == curve;
            i.action = [run, id, side, curve = curve, label = label]
            {
                run ("audio.setFades", args ({ { "item", id }, { side == 0 ? "inCurve" : "outCurve", juce::String (fadeCurveName (curve)) } }),
                     (side == 0 ? "Fade de entrada: curva "_t : "Fade de saída: curva "_t) + label.toLowerCase() + " (Ctrl+Z desfaz).");
            };
            sub.addItem (std::move (i));
        }

        menu.addSubMenu (side == 0 ? "Curva do fade de entrada"_t : "Curva do fade de saída"_t, sub);
    }

    // normalizar os selecionados juntos: o mesmo ganho, o pico mais alto em -1 dB (o equilíbrio entre eles fica)
    juce::Array<juce::var> group;

    for (auto& i : app.getModel().get().playlistItems)
        if (i.kind == "audio" && (selection.count (i.id) != 0 || i.id == id))
            group.add (i.id);

    if (group.size() > 1)
        addAction (menu, 80, "Normalizar os "_t + juce::String (group.size()) + " selecionados juntos (o mesmo ganho)"_t,
                   [run, group] { run ("audio.normalize", args ({ { "items", group }, { "together", true } }),
                                       "Normalizados juntos: o pico mais alto em -1 dB, o mesmo ganho em todos (Ctrl+Z desfaz)."_t); });

    addAction (menu, 81, "Tirar silêncio e respiração..."_t, [safe, id] { if (safe != nullptr) safe->showSilenceTool (id); });

    // afinação nota a nota (27/10): a voz do bloco como notas sobre um teclado (NoteTuneEditor); invertido, não
    if (! item.reversed)
        addAction (menu, 82, "Afinar nota a nota..."_t, [safe, id] { if (safe != nullptr) NoteTuneWindow::open (safe->app, id, safe.getComponent()); });
}

void PlaylistGrid::setSilencePreview (const juce::String& item, std::vector<juce::Range<int>> regions)
{
    silenceItem = regions.empty() ? juce::String() : item;
    silenceRegions = std::move (regions);
    repaint();
}

void PlaylistGrid::showSilenceTool (const juce::String& item)
{
    const auto* b = findBlock (item);

    if (b == nullptr)
        return;

    if (b->item.locked)
        return lockedNotice();   // tirar o silêncio corta o bloco

    auto panel = std::make_unique<SilenceTool> (app, *this, item);
    juce::Component::SafePointer<PlaylistGrid> safe (this);
    panel->onDone = [safe] (bool ok, const juce::String& message) { if (safe != nullptr && safe->onStatus) safe->onStatus (message, ! ok); };
    juce::CallOutBox::launchAsynchronously (std::move (panel), localAreaToGlobal (blockBounds (*b).toNearestInt()), nullptr);
}

//==============================================================================
SilenceTool::SilenceTool (AppController& a, PlaylistGrid& g, const juce::String& i) : app (a), grid (&g), item (i)
{
    using namespace theme;
    title.setText ("Tirar silêncio e respiração"_t, juce::dontSendNotification);
    title.setFont (font (type::body, Weight::semibold));
    title.setColour (juce::Label::textColourId, colour::text);
    thresholdLabel.setText ("Limiar"_t, juce::dontSendNotification);
    minimumLabel.setText ("Silêncio mínimo"_t, juce::dontSendNotification);
    summary.setColour (juce::Label::textColourId, colour::textDim);

    for (auto* l : { &thresholdLabel, &minimumLabel })
        l->setColour (juce::Label::textColourId, colour::textDim);

    // o limiar: -45 dB tira só o silêncio; perto de -30 dB pega a respiração também
    threshold.setRange (-70.0, -20.0, 1.0);
    threshold.setValue (-45.0, juce::dontSendNotification);
    threshold.setTextValueSuffix (" dB");
    threshold.setTooltip ("Abaixo disso é silêncio. Uns -45 dB tiram o silêncio; perto de -30 dB, a respiração também."_t);
    minimum.setRange (100.0, 1000.0, 10.0);
    minimum.setValue (250.0, juce::dontSendNotification);
    minimum.setTextValueSuffix (" ms");
    minimum.setTooltip ("Só tira trechos quietos pelo menos deste tamanho."_t);

    for (auto* s : { &threshold, &minimum })
    {
        s->setTextBoxStyle (juce::Slider::TextBoxRight, false, 64, metric::control);
        s->setColour (juce::Slider::trackColourId, colour::signal);        // as cores da casa, não o azul do JUCE
        s->setColour (juce::Slider::backgroundColourId, colour::raised);
        s->setColour (juce::Slider::thumbColourId, colour::text);
        s->setColour (juce::Slider::textBoxBackgroundColourId, colour::raised);
        s->setColour (juce::Slider::textBoxOutlineColourId, colour::line);
        s->onValueChange = [this] { updatePreview(); };
        addAndMakeVisible (*s);
    }

    lower.setTooltip ("Em vez de apagar, deixa os trechos quietos 15 dB mais baixos (a respiração fica, mais discreta)."_t);
    cancel.onClick = [this] { if (auto* box = findParentComponentOfClass<juce::CallOutBox>()) box->dismiss(); };
    remove.onClick = [this]
    {
        juce::String message;
        const bool ok = apply (message);

        if (onDone)
            onDone (ok, message);

        if (auto* box = findParentComponentOfClass<juce::CallOutBox>())
            box->dismiss();
    };

    for (juce::Component* c : { (juce::Component*) &title, (juce::Component*) &thresholdLabel, (juce::Component*) &minimumLabel,
                                (juce::Component*) &summary, (juce::Component*) &lower, (juce::Component*) &cancel, (juce::Component*) &remove })
        addAndMakeVisible (c);

    // Cancelar é a saída, Tirar é a ação: o texto do Cancelar fica mais apagado (revisão de 28/10)
    cancel.setColour (juce::TextButton::textColourOffId, colour::textDim);

    // a altura soma as linhas do resized() (com 176 px, os botões saíam achatados: revisão de 28/10)
    setSize (360, 2 * metric::gap + 22 + 4 + 2 * (metric::control + 4) + 24 + 20 + metric::gap + metric::control);
    updatePreview();
}

SilenceTool::~SilenceTool()
{
    if (grid != nullptr)
        grid->setSilencePreview ({}, {});
}

void SilenceTool::paint (juce::Graphics& g)
{
    g.fillAll (theme::colour::floating);
}

void SilenceTool::resized()
{
    using namespace theme;
    auto r = getLocalBounds().reduced (metric::gap);
    title.setBounds (r.removeFromTop (22));
    r.removeFromTop (4);

    for (auto [label, slider] : { std::pair { &thresholdLabel, &threshold }, std::pair { &minimumLabel, &minimum } })
    {
        auto row = r.removeFromTop (metric::control);
        label->setBounds (row.removeFromLeft (110));
        slider->setBounds (row);
        r.removeFromTop (4);
    }

    lower.setBounds (r.removeFromTop (24));
    summary.setBounds (r.removeFromTop (20));
    r.removeFromTop (metric::gap);
    auto buttons = r.removeFromTop (metric::control);
    remove.setBounds (buttons.removeFromRight (90));
    buttons.removeFromRight (metric::gap);
    cancel.setBounds (buttons.removeFromRight (90));
}

void SilenceTool::updatePreview()
{
    const auto found = app.run ("audio.findSilence", args ({ { "item", item }, { "thresholdDb", threshold.getValue() }, { "minMs", minimum.getValue() } }));
    std::vector<juce::Range<int>> ranges;

    if (auto* list = found.value["regions"].getArray())
        for (auto& q : *list)
            ranges.push_back ({ (int) q["from"], (int) q["to"] });

    regions = (int) ranges.size();
    seconds = found.ok ? (double) found.value["seconds"] : 0.0;
    summary.setText (! found.ok ? found.error
                     : regions == 0 ? "Nenhum trecho quieto com esse limiar."_t
                                    : juce::String (regions) + (regions == 1 ? " trecho quieto, "_t : " trechos quietos, "_t)
                                          + juce::String ((double) found.value["seconds"], 2).replaceCharacter ('.', ',') + " s (em vermelho no bloco)"_t,
                     juce::dontSendNotification);
    remove.setEnabled (regions > 0);

    if (grid != nullptr)
        grid->setSilencePreview (item, std::move (ranges));
}

bool SilenceTool::apply (juce::String& message)
{
    auto a = args ({ { "item", item }, { "thresholdDb", threshold.getValue() }, { "minMs", minimum.getValue() } });

    if (lower.getToggleState())
        a.getDynamicObject()->setProperty ("reduceDb", -15.0);

    const auto r = app.run ("audio.removeSilence", a);
    const int n = r.ok ? (int) r.value[lower.getToggleState() ? "lowered" : "removed"] : 0;
    message = ! r.ok ? r.error
            : (lower.getToggleState() ? juce::String (n) + " trechos quietos 15 dB mais baixos (Ctrl+Z desfaz)."_t
                                      : juce::String (n) + " trechos quietos tirados do clipe (Ctrl+Z desfaz)."_t);
    return r.ok;
}

} // namespace whynot
