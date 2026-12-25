#include "ChannelRack.h"
#include "NoteNames.h"
#include "FavoriteStar.h"
#include "SampleBrowser.h"
#include "SamplerPanel.h"
#include "Theme.h"
#include "../app/AppController.h"
#include "../audio/PianoPresets.h"
#include "../model/LaneStack.h"
#include "../record/RecordEngine.h"
#include "../synth/SynthPresets.h"

namespace whynot
{

namespace
{
    juce::var args (std::initializer_list<std::pair<const char*, juce::var>> kv)
    {
        auto o = new juce::DynamicObject();
        for (auto& [k, v] : kv) o->setProperty (k, v);
        return juce::var (o);
    }

    const int rolls[] = { 1, 2, 3, 4, 6, 8 };

    int nextRoll (int current, bool up)
    {
        int index = 0;
        for (int i = 0; i < 6; ++i) if (rolls[i] == current) index = i;
        return rolls[juce::jlimit (0, 5, index + (up ? 1 : -1))];
    }

    const char* const audioWildcard = "*.wav;*.aif;*.aiff;*.flac;*.ogg;*.mp3";
}

ChannelRack::~ChannelRack()
{
    // (25/12) destruída no meio do arraste do swing ou da pintura dos passos: o gesto fecha aqui
    if (swingDragging)
        app.getCommands().endGesture();

    if (painting)
        app.getCommands().endGesture();
}

ChannelRack::ChannelRack (AppController& a) : app (a)
{
    // (N6, 24/12) o beat fatiado em segundo plano: o canal novo fica selecionado quando chega, como no fatiar na hora
    app.addBackgroundListener ([safe = juce::Component::SafePointer<ChannelRack> (this)] (const juce::String& command, const juce::var& value)
    {
        const auto channel = value["channel"].toString();

        if (safe != nullptr && command == "channel.addSlicer" && channel.isNotEmpty())
        {
            // (revisão da #247) a pessoa escolheu outro canal enquanto lia: a escolha dela fica
            const bool moved = safe->sliceAsked && safe->selectedChannel != safe->selectionAtSlice;
            safe->sliceAsked = false;

            if (moved)
                return;

            safe->setSelectedChannel (channel);

            if (safe->onChannelSelected)
                safe->onChannelSelected (channel);
        }
    });

    setOpaque (true);   // pinta o fundo inteiro: a agulha repinta só as colunas dela (fluidez, 21/10)
    setRepaintsOnMouseActivity (false);

    // O swing global (29/10): soma ao swing de cada canal nos passos. Um arrasto = um passo de desfazer.
    swingKnob.setRange (0.0, 100.0, 1.0);
    swingKnob.setDoubleClickReturnValue (true, 0.0);
    swingKnob.setTooltip ("Swing de todos os canais: atrasa os passos dos contratempos para o beat ficar menos quadrado "
                          "(100% = sensação de tercina). Soma ao swing de cada canal (botão direito no nome). Duplo clique zera."_t);
    swingKnob.onDragStart = [this] { swingDragging = true; app.getCommands().beginGesture ("Swing"_t); };
    swingKnob.onDragEnd = [this] { swingDragging = false; app.getCommands().endGesture(); };
    swingKnob.onValueChange = [this]
    {
        if (std::abs (swingKnob.getValue() - (double) swing) < 0.5)
            return;   // o refresh pondo o valor do projeto, ou o mesmo número

        app.run ("project.setSwing", args ({ { "amount", swingKnob.getValue() } }));
    };
    addAndMakeVisible (swingKnob);

    // Filtro de canais (11/12): no projeto com 30 canais, achar o hat sem rolar o rack
    filterBox.setTextToShowWhenEmpty ("Filtrar canais"_t, theme::colour::textFaint);
    filterBox.setFont (theme::font (theme::type::body));
    filterBox.setIndents (30, 8);
    filterBox.setTooltip ("Mostra só os canais com este texto no nome. Esc limpa. Só a tela: o projeto não muda."_t);
    filterBox.setColour (juce::TextEditor::backgroundColourId, juce::Colours::transparentBlack);
    filterBox.setColour (juce::TextEditor::outlineColourId, juce::Colours::transparentBlack);
    filterBox.setColour (juce::TextEditor::focusedOutlineColourId, juce::Colours::transparentBlack);
    filterBox.onTextChange = [this] { setChannelFilter (filterBox.getText()); };
    filterBox.onEscapeKey = [this] { filterBox.clear(); setChannelFilter ({}); };
    addAndMakeVisible (filterBox);
}

void ChannelRack::setChannelFilter (const juce::String& text)
{
    const auto clean = text.trim();

    if (filterBox.getText() != text)
        filterBox.setText (text, juce::dontSendNotification);

    if (clean == channelFilter)
        return;

    channelFilter = clean;
    refresh (app.getModel().get());
    repaint();   // o rodapé diz quantos aparecem
}

juce::StringArray ChannelRack::visibleChannels() const
{
    juce::StringArray ids;

    for (auto& r : rows)
        ids.add (r.id);

    return ids;
}

int ChannelRack::getIdealHeight() const
{
    return headerHeight + (int) rows.size() * rowHeight + footerHeight;
}

void ChannelRack::refresh (const Project& p)
{
    const auto* pattern = p.currentPatternPtr();
    numSteps = pattern != nullptr ? pattern->lengthSteps : 16;

    if (std::abs (p.swing - swing) > 0.01f)
    {
        swing = p.swing;
        repaint (swingBounds());
    }

    if (! swingDragging || std::abs (swingKnob.getValue() - (double) swing) >= 0.5)
        swingKnob.setValue (swing, juce::dontSendNotification);
    patternTicks = numSteps * ticksPerStep;
    const auto& problems = app.getProjector().sampleProblems();

    // um clique num passo mexe numa linha só: guarda o desenho de antes para repintar só o que mudou
    // (o rack inteiro, a 1920x1080, levava uns 15 ms por clique; fluidez, 21/10)
    const auto previousRows = std::move (rows);
    const int previousSteps = numSteps, previousSelected = selectedRow, previousWidth = stepsLeft + stepSize;
    rows.clear();
    totalChannels = (int) p.channels.size();

    for (auto& c : p.channels)
    {
        if (channelFilter.isNotEmpty() && ! c.name.containsIgnoreCase (channelFilter))
            continue;   // filtro de canais (11/12): a linha some só da tela

        Row r;
        r.id = c.id;
        r.name = c.name;
        r.colour = theme::fromHex (c.colour);
        r.mute = c.mute;
        r.cutItself = c.cutItself;
        r.mono = c.mono;
        r.oneShot = c.oneShot;
        r.chokeGroup = c.chokeGroup;
        r.swing = c.swing;
        r.isAudio = c.isAudio();
        r.output = p.resolveOutput (c.output);

        if (auto* m = p.findMixer (r.output))
        {
            r.outputName = m->name;
            r.frozen = m->frozen && ! m->isMaster();
            r.ownTrack = m->autoFor == c.id;
        }

        r.armed = c.armed && ! c.isAudio();

        r.problemText = problems[c.id];
        r.problem = r.problemText.isNotEmpty();
        r.isPlugin = c.isPlugin();
        r.isSynth = c.isSynth();
        r.isPiano = c.isPiano();
        r.slices = (int) c.slices.size();
        r.pianoPreset = c.instrumentPreset;

        if (pattern != nullptr)
        {
            if (auto it = pattern->steps.find (c.id); it != pattern->steps.end())
                r.steps = it->second;

            if (auto* list = pattern->notesFor (c.id))
                r.notes = *list;
        }

        r.grid = pattern != nullptr ? pattern->stepTicksFor (c.id) : ticksPerStep;
        r.steps.resize ((size_t) (pattern != nullptr ? pattern->stepCountFor (c.id) : numSteps));
        rows.push_back (std::move (r));
    }

    selectedRow = -1;

    for (size_t i = 0; i < rows.size(); ++i)
        if (rows[i].id == selectedChannel)
            selectedRow = (int) i;

    layoutRows();

    if (rows.size() != previousRows.size() || numSteps != previousSteps || selectedRow != previousSelected
        || stepsLeft + stepSize != previousWidth)
    {
        repaint();
        return;
    }

    for (size_t i = 0; i < rows.size(); ++i)
        if (! (rows[i] == previousRows[i]))
            repaint (rowBounds ((int) i));
}

void ChannelRack::setSelectedChannel (const juce::String& id)
{
    if (id == selectedChannel)
        return;

    selectedChannel = id;
    selectedRow = -1;

    for (size_t i = 0; i < rows.size(); ++i)
        if (rows[i].id == id)
            selectedRow = (int) i;

    repaint();
}

juce::Rectangle<int> ChannelRack::playheadColumn (int s) const
{
    if (s < 0 || rows.empty())
        return {};

    // o quadrado do passo, com o aro da agulha, e a linha da prévia das notas (proporcional à linha)
    const int top = headerHeight - 14, bottom = headerHeight + (int) rows.size() * rowHeight;
    const auto b = gridBounds (0, s);
    const auto inner = notesBounds (0).toFloat().reduced (5.0f, 4.0f);
    const int lineX = (int) (inner.getX() + inner.getWidth() * (float) s / (float) juce::jmax (1, numSteps));
    return juce::Rectangle<int> (b.getX() - 4, top, b.getWidth() + 8, bottom - top)
               .getUnion ({ lineX - 2, top, 6, bottom - top });
}

void ChannelRack::setPlayheadStep (int step)
{
    if (step != playhead)
    {
        // só as duas colunas que mudam (a de antes e a de agora), não o rack inteiro (fluidez, 21/10)
        repaint (playheadColumn (playhead));
        playhead = step;
        repaint (playheadColumn (playhead));
    }

    // este tique vem do timer da tela: serve também para o armado ficar vermelho enquanto grava
    auto* rec = app.recorder();
    const bool nowRecording = rec != nullptr && rec->isRecording();

    if (nowRecording != recording)
    {
        recording = nowRecording;
        repaint (armLeft, headerHeight, armWidth, (int) rows.size() * rowHeight);
    }
}

void ChannelRack::setPatternStart (int ticks)
{
    if (ticks == startTicks)
        return;

    startTicks = ticks;
    repaint (stepRulerBounds().expanded (4, 2));
}

void ChannelRack::resized()
{
    layoutRows();
    const auto s = swingBounds();
    swingKnob.setBounds (s.getX(), s.getCentreY() - 14, 28, 28);
    filterBox.setBounds (filterBounds());
}

juce::Rectangle<int> ChannelRack::filterBounds() const
{
    return { addButtonBounds().getRight() + 10, getHeight() - footerHeight + 4, 180, 32 };
}

void ChannelRack::layoutRows()
{
    stepsLeft = tapeLeft + tapeWidth + 8 + outputWidth + 16;
    const int groups = (numSteps + 3) / 4;
    const int available = getWidth() - stepsLeft - 16 - (groups - 1) * 10;
    stepSize = juce::jlimit (14, 36, numSteps > 0 ? available / numSteps - 3 : 30);
}

//==============================================================================
juce::Rectangle<int> ChannelRack::rowBounds (int row) const
{
    return { 0, headerHeight + row * rowHeight, getWidth(), rowHeight };
}

juce::Rectangle<int> ChannelRack::muteBounds (int row) const
{
    return rowBounds (row).withX (16).withWidth (muteWidth).reduced (3, 9);
}

juce::Rectangle<int> ChannelRack::armBounds (int row) const
{
    return rowBounds (row).withX (armLeft).withWidth (armWidth).reduced (0, 10);
}

juce::Rectangle<int> ChannelRack::tapeBounds (int row) const
{
    return rowBounds (row).withX (tapeLeft).withWidth (tapeWidth).reduced (0, 6);
}

juce::Rectangle<int> ChannelRack::outputBounds (int row) const
{
    return rowBounds (row).withX (tapeLeft + tapeWidth + 8).withWidth (outputWidth).reduced (0, 8);
}

juce::Rectangle<int> ChannelRack::gridBounds (int row, int step) const
{
    const int x = stepsLeft + step * (stepSize + 3) + (step / 4) * 10;
    const auto r = rowBounds (row);
    return { x, r.getCentreY() - stepSize / 2, stepSize, stepSize };
}

juce::Rectangle<int> ChannelRack::stepBounds (int row, int step) const
{
    const int grid = juce::isPositiveAndBelow (row, (int) rows.size()) ? rows[(size_t) row].grid : ticksPerStep;

    if (grid == ticksPerStep)
        return gridBounds (row, step);

    // tercina: o tempo (as 4 casas de 1/16) dividido em partes iguais, 6 (1/16t) ou 3 (1/8t)
    const int perBeat = 960 / grid, beat = step / perBeat, k = step % perBeat;
    const auto first = gridBounds (row, beat * 4), last = gridBounds (row, beat * 4 + 3);
    const float cell = (float) (last.getRight() - first.getX() + 3) / (float) perBeat;
    const int x0 = first.getX() + juce::roundToInt (cell * (float) k), x1 = first.getX() + juce::roundToInt (cell * (float) (k + 1));
    return { x0, first.getY(), juce::jmax (6, x1 - x0 - 3), first.getHeight() };
}

int ChannelRack::stepsIn (int row) const
{
    return juce::isPositiveAndBelow (row, (int) rows.size()) ? (int) rows[(size_t) row].steps.size() : numSteps;
}

juce::Rectangle<int> ChannelRack::notesBounds (int row) const
{
    const auto first = gridBounds (row, 0);
    const auto last = gridBounds (row, juce::jmax (0, numSteps - 1));
    return { first.getX(), rowBounds (row).getY() + 5, last.getRight() - first.getX(), rowHeight - 10 };
}

juce::Rectangle<int> ChannelRack::addButtonBounds() const
{
    return { 16, getHeight() - footerHeight + 4, 172, 32 };
}

juce::Rectangle<int> ChannelRack::lengthBounds() const
{
    return { getWidth() - 16 - 136, 8, 136, 32 };
}

juce::Rectangle<int> ChannelRack::swingBounds() const
{
    // depois do título "Channel rack", antes dos números dos tempos (que começam em stepsLeft)
    return { tapeLeft + 70, 6, 120, headerHeight - 12 };
}

juce::Rectangle<int> ChannelRack::stepRulerBounds() const
{
    const auto first = gridBounds (0, 0), last = gridBounds (0, juce::jmax (0, numSteps - 1));
    return { first.getX() - 2, headerHeight - 22, last.getRight() - first.getX() + 4, 22 };
}

int ChannelRack::stepAtX (int x) const
{
    // o passo debaixo do x, ou o mais perto (o espaço entre os grupos de 4 conta para o da esquerda)
    int best = 0;

    for (int s = 0; s < numSteps; ++s)
        if (gridBounds (0, s).getX() - 2 <= x)
            best = s;

    return best;
}

juce::Point<int> ChannelRack::stepRulerPoint (int step) const
{
    return { gridBounds (0, juce::jlimit (0, juce::jmax (0, numSteps - 1), step)).getCentreX(), stepRulerBounds().getCentreY() };
}

ChannelRack::Hit ChannelRack::hitTest (juce::Point<int> p) const
{
    if (addButtonBounds().contains (p))   return { Hit::Kind::addButton, -1, -1 };
    if (lengthBounds().contains (p))      return { Hit::Kind::lengthBox, -1, -1 };
    if (! rows.empty() && stepRulerBounds().contains (p))   return { Hit::Kind::stepRuler, -1, stepAtX (p.x) };

    for (int row = 0; row < (int) rows.size(); ++row)
    {
        if (! rowBounds (row).contains (p))
            continue;

        const auto& r = rows[(size_t) row];

        if (muteBounds (row).expanded (3, 9).contains (p))  return { Hit::Kind::mute, row, -1 };
        if (armBounds (row).contains (p) && ! r.isAudio)   return { Hit::Kind::arm, row, -1 };   // áudio arma no mixer
        if (tapeBounds (row).contains (p))                  return { Hit::Kind::tape, row, -1 };
        if (outputBounds (row).contains (p))                return { Hit::Kind::output, row, -1 };

        if (r.isAudio)
            return { Hit::Kind::none, row, -1 };

        if (! r.notes.empty())
            return notesBounds (row).contains (p) ? Hit { Hit::Kind::notes, row, -1 } : Hit { Hit::Kind::none, row, -1 };

        for (int s = 0; s < stepsIn (row); ++s)
            if (stepBounds (row, s).expanded (2, 4).contains (p))
                return { Hit::Kind::step, row, s };

        return { Hit::Kind::none, row, -1 };
    }

    return {};
}

//==============================================================================
void ChannelRack::paint (juce::Graphics& g)
{
    using namespace theme;
    g.fillAll (colour::panel);

    // A agulha repinta só duas colunas (a cada quadro do play): o que fica fora da parte suja não é desenhado
    // (texto e caminhos custam mesmo recortados). Com 64 canais, o cabeçalho inteiro ia junto a cada passo.
    const auto dirty = g.getClipBounds();

    // cabeçalho: título do cartão, números dos tempos sobre os passos e o tamanho do padrão
    if (dirty.intersects (juce::Rectangle<int> (metric::pad, 0, 200, headerHeight)))
    {
        g.setColour (colour::text);
        g.setFont (font (type::title, Weight::semibold));
        g.drawText ("Channel rack", metric::pad, 0, 200, headerHeight, juce::Justification::centredLeft);
    }

    g.setColour (colour::textFaint);
    g.setFont (font (type::small, Weight::semibold));

    for (int beat = 0; beat * 4 < numSteps; ++beat)
    {
        const auto b = gridBounds (0, beat * 4);
        const juce::Rectangle<int> number (b.getX() + 2, headerHeight - 18, stepSize, 14);

        if (dirty.intersects (number))
            g.drawText (juce::String (beat + 1), number, juce::Justification::centredLeft);
    }

    // a faixa dos tempos marca de onde o padrão começa a tocar no PAT (29/10): com o mouse, um aro no passo; a
    // marca é o triângulo da agulha da playlist, sobre o passo escolhido (só quando não é o começo)
    if (hover.kind == Hit::Kind::stepRuler && startTicks >= 0)
    {
        const auto b = gridBounds (0, hover.step);
        g.setColour (colour::raised);
        g.fillRoundedRectangle (juce::Rectangle<float> ((float) b.getX(), (float) headerHeight - 4.0f, (float) b.getWidth(), 2.0f), 1.0f);
    }

    if (startTicks > 0)
    {
        const auto b = gridBounds (0, juce::jlimit (0, juce::jmax (0, numSteps - 1), startTicks / ticksPerStep));
        const float x = (float) b.getCentreX(), y = (float) headerHeight - 7.0f;
        juce::Path marker;
        marker.addTriangle (x - 5.0f, y - 1.0f, x + 5.0f, y - 1.0f, x, y + 6.0f);
        g.setColour (colour::text);
        g.fillPath (marker);
    }

    // o swing global: o knob (filho) e, ao lado, o nome e o valor
    if (dirty.intersects (swingBounds()))
    {
        const auto s = swingBounds().withTrimmedLeft (34);
        g.setColour (colour::textDim);
        g.setFont (captionFont());
        g.drawText ("Swing", s.withHeight (s.getHeight() / 2), juce::Justification::bottomLeft, false);
        g.setColour (swing > 0.0f ? colour::text : colour::textDim);
        g.setFont (numberFont (13.0f));
        g.drawText (swing > 0.0f ? juce::String (juce::roundToInt (swing)) + "%" : juce::String ("Desligado"),
                    s.withTrimmedTop (s.getHeight() / 2), juce::Justification::topLeft, false);
    }

    if (dirty.intersects (lengthBounds()))
    {
        const auto r = lengthBounds().toFloat();
        g.setColour (hover.kind == Hit::Kind::lengthBox ? colour::raisedHigh : colour::raised);
        g.fillRoundedRectangle (r, metric::radius);
        icons::draw (g, Icon::channelRack, { r.getX() + 9.0f, r.getCentreY() - 8.0f, 16.0f, 16.0f }, colour::textDim);
        icons::draw (g, Icon::chevronDown, { r.getRight() - 22.0f, r.getCentreY() - 7.0f, 14.0f, 14.0f }, colour::textDim);
        g.setColour (colour::text);
        g.setFont (font (type::body, Weight::medium));
        g.drawText (juce::String (numSteps) + " passos", r.withTrimmedLeft (31.0f).withTrimmedRight (24.0f), juce::Justification::centredLeft);
    }

    // linhas: só as que encostam na parte suja
    for (int row = 0; row < (int) rows.size(); ++row)
    {
        const auto& r = rows[(size_t) row];

        if (! dirty.intersects (rowBounds (row)))
            continue;

        if (row == selectedRow)
        {
            g.setColour (colour::raised.withAlpha (0.5f));
            g.fillRoundedRectangle (rowBounds (row).reduced (8, 1).toFloat(), metric::radius);
        }

        // LED de mute no hexágono da marca: laranja cheio = tocando, contorno cinza = mudo
        if (dirty.intersects (muteBounds (row).expanded (8)))
        {
            const auto hex = hexagon (muteBounds (row).toFloat().withSizeKeepingCentre (15.0f, 15.0f));
            g.setColour (r.mute ? colour::raised : colour::signal);
            g.fillPath (hex);
            g.setColour (r.mute ? colour::textDim : colour::signal.darker (0.25f));
            g.strokePath (hex, juce::PathStrokeType (1.2f));
        }

        // armar (notas ao vivo): bolinha cheia em laranja quando armado, vermelha enquanto grava.
        // Desarmado, o aro só aparece com o mouse na linha: raro para quem começa, não enche o rack.
        // Canal de áudio não tem: ele grava pela trilha do mixer.
        if (! r.isAudio && (r.armed || hover.row == row) && dirty.intersects (armBounds (row).expanded (2)))
        {
            const auto dot = armBounds (row).toFloat().withSizeKeepingCentre (9.0f, 9.0f);
            const bool over = hover.kind == Hit::Kind::arm && hover.row == row;

            if (r.armed)
            {
                g.setColour (recording ? colour::meterHigh : colour::signal);
                g.fillEllipse (dot);
            }
            else
            {
                g.setColour (over ? colour::textDim : colour::textFaint.withAlpha (0.55f));
                g.drawEllipse (dot.reduced (0.5f), 1.2f);
            }
        }

        if (dirty.intersects (tapeBounds (row)))
            drawNamePlate (g, tapeBounds (row).toFloat(), r.name, r.colour, row == selectedRow, r.problem, 14.0f,
                           r.frozen ? std::optional<Icon> (Icon::snowflake) : std::nullopt);

        // saída sempre visível: para onde vai o som deste canal
        // saída padrão (o Master ou a trilha que o mixer criou para o canal) em cinza; um destino escolhido,
        // como um grupo "Bateria", fica em branco e chama a atenção
        if (dirty.intersects (outputBounds (row)))
            drawRoutePill (g, outputBounds (row).toFloat(), r.outputName, hover.kind == Hit::Kind::output && hover.row == row,
                           r.output == masterTrackId || r.ownTrack, type::body);

        if (r.isAudio)
        {
            g.setColour (colour::textDim);
            g.setFont (font (type::body));
            g.drawText ("Canal de áudio: os clipes dele ficam na playlist (F5)"_t, notesBounds (row), juce::Justification::centredLeft);
            continue;
        }

        if (! r.notes.empty())
        {
            paintNotesPreview (g, row);
            continue;
        }

        // passos
        for (int s = 0; s < stepsIn (row); ++s)
        {
            if (! dirty.intersects (stepBounds (row, s).expanded (4)))
                continue;

            const auto b = stepBounds (row, s).toFloat();
            const auto& step = r.steps[(size_t) s];
            const bool over = hover.kind == Hit::Kind::step && hover.row == row && hover.step == s;

            if (step.on)
            {
                const float strength = 0.35f + 0.65f * (step.velocity / 127.0f);
                g.setColour (colour::signal.withAlpha (r.mute ? strength * 0.4f : strength));
                g.fillRoundedRectangle (b, metric::radiusSmall);

                if (step.roll > 1)
                {
                    g.setColour (colour::onSignal.withAlpha (0.8f));
                    const float w = b.getWidth() - 8.0f;

                    for (int k = 0; k < step.roll; ++k)
                    {
                        const float x = b.getX() + 4.0f + w * (k + 0.5f) / step.roll;
                        g.fillRect (x - 1.0f, b.getBottom() - 9.0f, 2.0f, 5.0f);
                    }
                }

                // Passos mais ricos (26/10): o tom em cima à esquerda, a chance em cima à direita (ou um ponto,
                // se o passo for pequeno) e o pan num traço embaixo, do meio para o lado.
                const bool roomy = b.getWidth() >= 24.0f;
                g.setColour (colour::onSignal.withAlpha (0.9f));
                g.setFont (font (10.0f, Weight::semibold));

                if (step.pitch != 0)
                {
                    if (roomy)
                        g.drawText ((step.pitch > 0 ? "+" : "") + juce::String (step.pitch), b.reduced (3.0f, 1.0f).withHeight (11.0f),
                                    juce::Justification::topLeft, false);
                    else
                        g.fillEllipse (b.getX() + 2.0f, b.getY() + 2.0f, 3.0f, 3.0f);
                }

                if (step.chance < 100)
                {
                    // Com o "%", a chance não se confunde com o tom (revisão de 28/10: "-12 75" não dizia o que era o 75).
                    // Com o tom também escrito, o número só cabe num passo largo; senão, o ponto.
                    if (b.getWidth() >= (step.pitch == 0 ? 28.0f : 44.0f))
                        g.drawText (juce::String (step.chance) + "%", b.reduced (3.0f, 1.0f).withHeight (11.0f), juce::Justification::topRight, false);
                    else
                        g.fillEllipse (b.getRight() - 5.0f, b.getY() + 2.0f, 3.0f, 3.0f);
                }

                if (step.pan != 0)
                {
                    const float half = b.getWidth() * 0.5f - 3.0f, len = half * std::abs (step.pan) / 100.0f;
                    g.fillRect (step.pan > 0 ? b.getCentreX() : b.getCentreX() - len, b.getBottom() - 3.0f, juce::jmax (1.0f, len), 2.0f);
                }

                // atraso do passo (10/12): um traço na borda para onde ele anda (direita = atrasado), do tamanho do atraso
                if (step.shift != 0)
                {
                    const float len = (b.getHeight() - 6.0f) * std::abs (step.shift) / 50.0f;
                    g.fillRect (step.shift > 0 ? b.getRight() - 3.0f : b.getX() + 1.0f, b.getCentreY() - len * 0.5f, 2.0f, juce::jmax (2.0f, len));
                }
            }
            else
            {
                // grupos de 4 passos alternam o tom: dá para contar os tempos de relance
                const auto off = (s * r.grid / 960) % 2 == 0 ? colour::raised : colour::raised.brighter (0.07f);
                g.setColour (over ? colour::raisedHigh.brighter (0.1f) : off);
                g.fillRoundedRectangle (b, metric::radiusSmall);
            }

            if (s == (r.grid == ticksPerStep ? playhead : playhead * ticksPerStep / r.grid))
            {
                g.setColour (colour::text.withAlpha (0.85f));
                g.drawRoundedRectangle (b.expanded (2.0f), metric::radiusSmall + 2.0f, 1.5f);
            }
        }
    }

    if (rows.empty())
    {
        g.setColour (colour::textDim);
        g.setFont (font (type::title));
        g.drawText (channelFilter.isNotEmpty() ? "Nenhum canal com \""_t + channelFilter + "\" no nome." : "Arraste samples do Explorer para cá, ou use Adicionar canal."_t,
                    getLocalBounds().withTrimmedTop (headerHeight).withTrimmedBottom (footerHeight), juce::Justification::centred);
    }

    // rodapé
    if (dirty.intersects (getLocalBounds().removeFromBottom (footerHeight)))
    {
        const auto b = addButtonBounds().toFloat();
        g.setColour (hover.kind == Hit::Kind::addButton ? colour::raisedHigh : colour::raised);
        g.fillRoundedRectangle (b, metric::radius);
        icons::draw (g, Icon::plus, { b.getX() + 10.0f, b.getCentreY() - 8.0f, 16.0f, 16.0f }, colour::text);
        g.setColour (colour::text);
        g.setFont (font (type::body, Weight::medium));
        g.drawText ("Adicionar canal", b.withTrimmedLeft (33.0f), juce::Justification::centredLeft);
        icons::draw (g, Icon::chevronDown, { b.getRight() - 24.0f, b.getCentreY() - 7.0f, 14.0f, 14.0f }, colour::textDim);   // abre menu

        // o filtro de canais (11/12): fundo de controle com a lupa (o TextEditor fica transparente por cima)
        const auto fb = filterBounds().toFloat();
        g.setColour (colour::raised);
        g.fillRoundedRectangle (fb, metric::radius);
        icons::draw (g, Icon::search, fb.withWidth (30.0f).withSizeKeepingCentre (15.0f, 15.0f), colour::textDim);

        g.setColour (channelFilter.isNotEmpty() ? colour::textDim : colour::textFaint);
        g.setFont (font (type::body));   // dica: 13 px, a revisão de iniciante pediu
        const auto hint = channelFilter.isNotEmpty()
            ? juce::String ((int) rows.size()) + " de " + juce::String (totalChannels) + " canais com \"" + channelFilter + "\" no nome. Esc limpa o filtro."_t
            : "Clique liga o passo, arraste pinta, botão direito apaga. Roda: Ctrl força, Alt roll, Ctrl+Shift tom. Shift+botão direito: o menu do passo (chance, tom, pan, atraso, ajuste fino, mod e duração)."_t;
        g.drawText (hint, filterBounds().getRight() + 16, getHeight() - footerHeight, getWidth() - filterBounds().getRight() - 32, footerHeight - 4,
                    juce::Justification::centredLeft);
    }

    if (dragOver)
    {
        g.setColour (colour::signal.withAlpha (0.12f));
        g.fillRect (getLocalBounds());
        g.setColour (colour::signal);
        g.drawRect (getLocalBounds(), 2);
    }
}

void ChannelRack::paintNotesPreview (juce::Graphics& g, int row)
{
    using namespace theme;
    const auto& r = rows[(size_t) row];
    const auto b = notesBounds (row).toFloat();
    const bool over = hover.kind == Hit::Kind::notes && hover.row == row;

    g.setColour (over ? colour::raisedHigh : colour::raised);
    g.fillRoundedRectangle (b, metric::radiusSmall);

    // tempos marcados de leve, como os grupos de 4 passos
    g.setColour (colour::shade.withAlpha (0.45f));
    for (int beat = 1; beat * 4 < numSteps; ++beat)
        g.fillRect (b.getX() + b.getWidth() * (float) (beat * 4) / (float) numSteps, b.getY() + 3.0f, 1.0f, b.getHeight() - 6.0f);

    int lo = 127, hi = 0;

    for (auto& n : r.notes)
    {
        lo = juce::jmin (lo, n.key);
        hi = juce::jmax (hi, n.key);
    }

    const auto inner = b.reduced (5.0f, 4.0f);
    const int span = hi - lo;
    const float noteH = juce::jlimit (3.0f, 6.0f, inner.getHeight() / (float) (span + 1));

    for (auto& n : r.notes)
    {
        const float x = inner.getX() + inner.getWidth() * (float) n.start / (float) patternTicks;
        const float w = juce::jmax (2.0f, inner.getWidth() * (float) n.length / (float) patternTicks);
        const float y = span == 0 ? inner.getCentreY() - noteH * 0.5f
                                  : inner.getY() + (inner.getHeight() - noteH) * (float) (hi - n.key) / (float) span;
        const float strength = 0.45f + 0.55f * ((float) n.velocity / 127.0f);
        g.setColour (colour::signal.withAlpha (r.mute ? strength * 0.4f : strength));
        g.fillRoundedRectangle (juce::Rectangle<float> (x, y, juce::jmax (1.0f, juce::jmin (w, inner.getRight() - x)), noteH), 1.0f);
    }

    if (playhead >= 0)
    {
        g.setColour (colour::text);
        g.fillRect (inner.getX() + inner.getWidth() * (float) playhead / (float) juce::jmax (1, numSteps), b.getY() + 2.0f, 1.5f, b.getHeight() - 4.0f);
    }
}

//==============================================================================
void ChannelRack::mouseMove (const juce::MouseEvent& e)
{
    const auto h = hitTest (e.getPosition());

    if (h.kind != hover.kind || h.row != hover.row || h.step != hover.step)
    {
        // só o que o hover acende, o de antes e o de agora (23/12): o rack inteiro, com 64 canais, custava 20 a 30 ms
        // a cada passo que o mouse cruzava, e a agulha e o cursor travavam
        repaint (hoverArea (hover));
        hover = h;
        repaint (hoverArea (hover));
        setMouseCursor (h.kind == Hit::Kind::none ? juce::MouseCursor::NormalCursor : juce::MouseCursor::PointingHandCursor);
    }
}

void ChannelRack::mouseExit (const juce::MouseEvent&)
{
    repaint (hoverArea (hover));
    hover = {};
}

juce::Rectangle<int> ChannelRack::hoverArea (const Hit& h) const
{
    switch (h.kind)
    {
        case Hit::Kind::none:      return {};
        case Hit::Kind::addButton: return addButtonBounds().expanded (2);
        case Hit::Kind::lengthBox: return lengthBounds().expanded (2);
        case Hit::Kind::stepRuler: return { 0, 0, getWidth(), headerHeight };
        default:                   break;
    }

    // na linha, o hover acende o passo, o aro do armar, a saída ou a prévia das notas: a linha inteira (40 px)
    return juce::isPositiveAndBelow (h.row, (int) rows.size()) ? rowBounds (h.row) : getLocalBounds();
}

void ChannelRack::setStepGrid (const juce::String& channel, const juce::String& grid)
{
    const auto result = app.run ("steps.setResolution", args ({ { "channel", channel }, { "grid", grid } }));

    if (onStatus)
        onStatus (result.ok ? "Grade dos passos: "_t + grid + " (" + juce::String ((int) result.value["steps"]) + " passos"
                                  + ((int) result.value["merged"] > 0 ? ", " + juce::String ((int) result.value["merged"]) + " juntados" : juce::String())
                                  + "). Ctrl+Z volta."_t
                            : result.error,
                  ! result.ok);
}

void ChannelRack::fillSteps (const juce::String& channel, int every)
{
    const auto result = app.run ("steps.fill", args ({ { "channel", channel }, { "every", every } }));

    if (onStatus)
        onStatus (result.ok ? "Um passo a cada "_t + juce::String (every) + " (" + juce::String ((int) result.value["on"])
                                  + " ligados). Ctrl+Z volta."_t
                            : result.error,
                  ! result.ok);
}

void ChannelRack::shiftSteps (const juce::String& channel, int by)
{
    const auto result = app.run ("steps.shift", args ({ { "channel", channel }, { "by", by } }));

    if (onStatus && ! result.ok)
        onStatus (result.error, true);
}

void ChannelRack::rampSteps (const juce::String& channel, int from, int to)
{
    const auto result = app.run ("steps.ramp", args ({ { "channel", channel }, { "from", from }, { "to", to } }));

    if (onStatus)
        onStatus (result.ok ? "Força de "_t + juce::String (from) + " a " + juce::String (to) + " em " + juce::String ((int) result.value["on"])
                                  + " passos. Ctrl+Z volta."_t
                            : result.error,
                  ! result.ok);
}

void ChannelRack::transformSteps (const juce::String& channel, const juce::String& mode)
{
    const auto result = app.run ("steps.transform", args ({ { "channel", channel }, { "mode", mode } }));

    if (onStatus)
        onStatus (result.ok ? (mode == "reverse"  ? "Passos espelhados. Ctrl+Z volta."_t
                               : mode == "humanize" ? "Força humanizada (até 20 para cima ou para baixo). Ctrl+Z volta."_t
                                                    : "Passos invertidos: "_t + juce::String ((int) result.value["on"]) + " ligados. Ctrl+Z volta."_t)
                            : result.error,
                  ! result.ok);
}

void ChannelRack::setStep (int row, int step, bool on)
{
    if (! juce::isPositiveAndBelow (row, (int) rows.size()) || ! juce::isPositiveAndBelow (step, stepsIn (row)))
        return;

    if (rows[(size_t) row].steps[(size_t) step].on == on)
        return;

    app.run ("steps.set", args ({ { "channel", rows[(size_t) row].id }, { "index", step }, { "on", on } }));
}

void ChannelRack::mouseDown (const juce::MouseEvent& e)
{
    const auto h = hitTest (e.getPosition());

    switch (h.kind)
    {
        case Hit::Kind::step:
        {
            if (e.mods.isPopupMenu() && e.mods.isShiftDown())
            {
                showStepMenu (h.row, h.step);
                break;
            }

            paintRow = h.row;
            painting = true;
            paintValue = ! e.mods.isPopupMenu() && ! rows[(size_t) h.row].steps[(size_t) h.step].on;
            lastPaintedStep = h.step;
            app.getCommands().beginGesture ("Editar passos");
            setStep (h.row, h.step, paintValue);
            break;
        }

        case Hit::Kind::mute:
            app.run ("channel.setMute", args ({ { "channel", rows[(size_t) h.row].id } }));
            break;

        case Hit::Kind::stepRuler:
        {
            // de onde o padrão começa a tocar no PAT (29/10), como o clique na régua da playlist; no SONG, quem manda é a agulha
            if (app.getModel().get().songMode)
            {
                if (onStatus) onStatus ("No SONG o play começa da agulha da playlist. No PAT, o clique aqui escolhe de onde o padrão toca."_t, false);
                break;
            }

            const auto r = app.run ("transport.setPatternStart", args ({ { "at", h.step }, { "unit", "steps" } }));
            if (! r.ok && onStatus) onStatus (r.error, true);
            break;
        }

        case Hit::Kind::arm:
        {
            const auto& r = rows[(size_t) h.row];
            const auto result = app.run ("record.arm", args ({ { "channel", r.id }, { "on", ! r.armed } }));
            if (! result.ok && onStatus) onStatus (result.error, true);
            break;
        }

        case Hit::Kind::tape:
        {
            const auto id = rows[(size_t) h.row].id;
            setSelectedChannel (id);
            if (onChannelSelected) onChannelSelected (id);
            if (e.mods.isPopupMenu())
                showTapeMenu (h.row);
            break;
        }

        case Hit::Kind::notes:
        {
            const auto id = rows[(size_t) h.row].id;
            setSelectedChannel (id);
            if (onOpenPianoRoll) onOpenPianoRoll (id);
            break;
        }

        case Hit::Kind::output:     showOutputMenu (h.row); break;
        case Hit::Kind::addButton:  showAddMenu(); break;
        case Hit::Kind::lengthBox:  showLengthMenu(); break;
        case Hit::Kind::none:       break;
    }
}

void ChannelRack::mouseDrag (const juce::MouseEvent& e)
{
    if (! painting)
        return;

    // pinta ao longo da mesma linha, preenchendo passos pulados num arrasto rápido
    for (int s = 0; s < stepsIn (paintRow); ++s)
    {
        const auto b = stepBounds (paintRow, s);

        if (e.x >= b.getX() - 2 && e.x < b.getRight() + (((s + 1) * rows[(size_t) paintRow].grid) % 960 == 0 ? 12 : 3))
        {
            if (s != lastPaintedStep)
            {
                const int from = juce::jmin (s, lastPaintedStep), to = juce::jmax (s, lastPaintedStep);
                for (int k = from; k <= to; ++k)
                    setStep (paintRow, k, paintValue);
                lastPaintedStep = s;
            }
            break;
        }
    }
}

void ChannelRack::mouseUp (const juce::MouseEvent&)
{
    if (painting)
    {
        painting = false;
        paintRow = -1;
        app.getCommands().endGesture();
    }
}

void ChannelRack::mouseDoubleClick (const juce::MouseEvent& e)
{
    const auto h = hitTest (e.getPosition());

    if (h.kind != Hit::Kind::tape)
        return;

    // instrumento VST3 ou WHYNOT Synth: duplo clique abre a janela dele (renomear fica no menu)
    if (rows[(size_t) h.row].isPlugin || rows[(size_t) h.row].isSynth)
    {
        const auto result = app.run ("plugin.openEditor", args ({ { "channel", rows[(size_t) h.row].id } }));

        if (! result.ok && onStatus)
            onStatus (rows[(size_t) h.row].problem ? rows[(size_t) h.row].problemText : result.error, true);

        return;
    }

    // WHYNOT Piano: duplo clique abre o piano roll (o timbre fica no botão direito)
    if (rows[(size_t) h.row].isPiano)
    {
        if (onOpenPianoRoll)
            onOpenPianoRoll (rows[(size_t) h.row].id);

        return;
    }

    // sampler: duplo clique abre os ajustes do canal, como o VST3 abre o plugin (renomear fica no menu)
    if (! rows[(size_t) h.row].isAudio)
    {
        showSamplerPanel (h.row);
        return;
    }

    renameChannel (h.row);
}

void ChannelRack::showSamplerPanel (int row)
{
    if (! juce::isPositiveAndBelow (row, (int) rows.size()))
        return;

    SamplerPanel::show (app, rows[(size_t) row].id, localAreaToGlobal (tapeBounds (row)), onStatus);
}

void ChannelRack::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
{
    const auto h = hitTest (e.getPosition());

    // Shift sozinho continua rolando o rack para o lado (o Viewport); Alt+Shift troca o layout do teclado no Windows.
    if (h.kind == Hit::Kind::step && (e.mods.isCommandDown() || e.mods.isAltDown()))
    {
        const auto& step = rows[(size_t) h.row].steps[(size_t) h.step];
        const float delta = w.deltaY != 0.0f ? w.deltaY : w.deltaX;   // com Shift, alguns mouses viram a rodinha para o lado

        if (delta == 0.0f)
            return;

        const bool up = delta > 0;
        auto params = args ({ { "channel", rows[(size_t) h.row].id }, { "index", h.step } });
        auto* o = params.getDynamicObject();

        // Ctrl+Shift: tom (26/10), só num passo ligado. Como antes: Ctrl força, Alt roll (esses ligam o passo).
        if (e.mods.isCommandDown() && e.mods.isShiftDown())
        {
            if (! step.on)
                return;

            o->setProperty ("pitch", juce::jlimit (-24, 24, step.pitch + (up ? 1 : -1)));
        }
        else if (e.mods.isCommandDown())
        {
            o->setProperty ("on", true);
            o->setProperty ("velocity", juce::jlimit (1, 127, step.velocity + (up ? 8 : -8)));
        }
        else
        {
            o->setProperty ("on", true);
            o->setProperty ("roll", nextRoll (step.roll, up));
        }

        app.run ("steps.set", params);
        return;
    }

    juce::Component::mouseWheelMove (e, w);
}

juce::String ChannelRack::getTooltip()
{
    if (hover.kind == Hit::Kind::stepRuler)
        return "Clique para o padrão começar a tocar deste passo (no PAT); o stop volta para cá. Alt+← e Alt+→ andam um tempo"_t;

    if (hover.kind == Hit::Kind::tape && juce::isPositiveAndBelow (hover.row, (int) rows.size()))
    {
        const auto& r = rows[(size_t) hover.row];
        if (r.problem)
            return r.problemText;

        const juce::String frozenNote = r.frozen ? " Congelado: o som sai de um WAV até descongelar (botão direito)."_t : juce::String();

        if (r.isSynth)
            return r.name + ": duplo clique abre o WHYNOT Synth, botão direito abre opções."_t + frozenNote;

        if (r.isPiano)
            return r.name + ": duplo clique abre o piano roll, botão direito troca o timbre."_t + frozenNote;

        return r.name + (r.isPlugin  ? ": duplo clique abre o plugin, botão direito abre opções."_t
                         : r.isAudio ? ": duplo clique renomeia, botão direito abre opções."_t
                                     : ": duplo clique abre os ajustes do sampler, botão direito abre opções."_t)
               + frozenNote;
    }

    if (hover.kind == Hit::Kind::arm && juce::isPositiveAndBelow (hover.row, (int) rows.size()))
        return rows[(size_t) hover.row].armed
                 ? "Armado: com o REC aceso, o que você tocar no teclado MIDI vira notas deste canal. Clique para desarmar."_t
                 : "Armar para gravar notas: com o REC aceso, o que você tocar no teclado MIDI vira notas deste canal."_t;

    if (hover.kind == Hit::Kind::output)   return "Para onde vai o som deste canal: a trilha do mixer com os efeitos dele (em cinza, o padrão). Clique para mandar para outra, como um grupo."_t;
    if (hover.kind == Hit::Kind::notes)    return "Notas do piano roll. Clique para editar (F7)."_t;
    if (hover.kind == Hit::Kind::mute)     return "Silenciar o canal";
    if (hover.kind == Hit::Kind::step && juce::isPositiveAndBelow (hover.row, (int) rows.size()))
    {
        const auto& s = rows[(size_t) hover.row].steps[(size_t) hover.step];
        if (s.on)
            return "Passo " + juce::String (hover.step + 1) + ": força "_t + juce::String (s.velocity)
                   + (s.roll > 1 ? ", roll de " + juce::String (s.roll) : juce::String())
                   + (s.pitch != 0 ? ", tom "_t + (s.pitch > 0 ? "+" : "") + juce::String (s.pitch) : juce::String())
                   + (s.chance < 100 ? ", chance de "_t + juce::String (s.chance) + "%" : juce::String())
                   + (s.pan != 0 ? ", pan "_t + juce::String (std::abs (s.pan)) + (s.pan < 0 ? " E" : " D") : juce::String())
                   + (s.shift != 0 ? ", "_t + (s.shift > 0 ? "atrasado "_t : "adiantado "_t) + juce::String (std::abs (s.shift)) + "%" : juce::String())
                   + (s.fine != 0 ? ", ajuste fino "_t + (s.fine > 0 ? "+" : "") + juce::String (s.fine) + " cents" : juce::String())
                   + (s.mod != 0 ? ", mod "_t + juce::String (s.mod) + "%" : juce::String())
                   + (s.gate != 0 ? ", duração "_t + juce::String (s.gate) + "% do passo" : juce::String())
                   + ". Rodinha: Ctrl força, Alt roll, Ctrl+Shift tom. Shift+botão direito: o menu do passo (chance, tom, pan, atraso, ajuste fino, mod e duração)."_t;
    }

    return {};
}

//==============================================================================
bool ChannelRack::stepPanWorks (int row) const
{
    const auto& r = rows[(size_t) row];
    return ! r.isAudio && ! r.isPlugin && ! r.isSynth && ! r.isPiano;
}

void ChannelRack::showStepMenu (int row, int step)
{
    if (! juce::isPositiveAndBelow (row, (int) rows.size()) || ! juce::isPositiveAndBelow (step, stepsIn (row)))
        return;

    const auto& s = rows[(size_t) row].steps[(size_t) step];
    juce::PopupMenu menu, chance, pitch, pan, shift, fine, mod, gate;
    menu.addSectionHeader ("Passo "_t + juce::String (step + 1));

    // ids: 1000 + chance, 2024 + tom, 3100 + pan, 4000 voltar ao padrão
    for (int c : { 100, 75, 50, 33, 25, 10 })
        chance.addItem (1000 + c, juce::String (c) + "%", true, s.chance == c);

    for (int t : { 12, 7, 5, 3, 2, 1, 0, -1, -2, -3, -5, -7, -12 })
        pitch.addItem (2024 + t, (t > 0 ? "+" : "") + juce::String (t) + (t == 0 ? " (a nota do canal)"_t : juce::String (" st")), true, s.pitch == t);

    const std::pair<int, const char*> pans[] = { { -100, "Toda à esquerda" }, { -50, "Esquerda" }, { 0, "Centro" }, { 50, "Direita" },
                                                 { 100, "Toda à direita" } };

    for (auto& [v, label] : pans)
        pan.addItem (3100 + v, juce::String::fromUTF8 (label), true, s.pan == v);

    // ids: 5050 + atraso (10/12): o micro-timing do passo, em % do passo
    for (int v : { 25, 15, 10, 5, 0, -5, -10, -15, -25 })
        shift.addItem (5050 + v, v == 0 ? "Na grade"_t : (v > 0 ? "Atrasado "_t : "Adiantado "_t) + juce::String (std::abs (v)) + "%", true, s.shift == v);

    menu.addSubMenu ("Chance de tocar"_t, chance);
    menu.addSubMenu ("Tom"_t, pitch);
    menu.addSubMenu (stepPanWorks (row) ? juce::String ("Pan") : juce::String ("Pan (só em canal de sample)"_t), pan, stepPanWorks (row));
    menu.addSubMenu ("Atraso (fora da grade)"_t, shift);

    // ids: 6100 + cents (11/12): o ajuste fino do tom do passo
    for (int v : { 50, 25, 10, 5, 0, -5, -10, -25, -50 })
        fine.addItem (6100 + v, v == 0 ? "Sem ajuste"_t : (v > 0 ? "+" : "") + juce::String (v) + " cents", true, s.fine == v);

    menu.addSubMenu ("Ajuste fino do tom"_t, fine);

    // ids: 7000 + % (11/12): a roda de mod (CC1) do passo
    for (int v : { 100, 75, 50, 25, 0 })
        mod.addItem (7000 + v, v == 0 ? "Sem mod"_t : juce::String (v) + "%", true, s.mod == v);

    menu.addSubMenu ("Mod (roda de mod, CC1)"_t, mod);

    // ids: 8000 + % (11/12): a duração do passo; 0 = automática
    for (int v : { 100, 75, 50, 25, 10, 0 })
        gate.addItem (8000 + v, v == 0 ? "Automática"_t : juce::String (v) + "% do passo"_t, true, s.gate == v);

    menu.addSubMenu ("Duração (gate)"_t, gate);
    menu.addSeparator();
    menu.addItem (4000, "Voltar ao padrão (chance, tom, pan, atraso, ajuste fino, mod e duração)"_t,
                  s.chance != 100 || s.pitch != 0 || s.pan != 0 || s.shift != 0 || s.fine != 0 || s.mod != 0 || s.gate != 0);

    const auto id = rows[(size_t) row].id;
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this).withTargetScreenArea (localAreaToGlobal (stepBounds (row, step))),
                        [this, id, step] (int choice)
                        {
                            if (choice <= 0)
                                return;

                            auto params = args ({ { "channel", id }, { "index", step }, { "on", true } });
                            auto* o = params.getDynamicObject();

                            if (choice == 4000)
                            {
                                o->setProperty ("chance", 100);
                                o->setProperty ("pitch", 0);
                                o->setProperty ("pan", 0);
                                o->setProperty ("shift", 0);
                                o->setProperty ("fine", 0);
                                o->setProperty ("mod", 0);
                                o->setProperty ("gate", 0);
                            }
                            else if (choice >= 8000)  o->setProperty ("gate", choice - 8000);
                            else if (choice >= 7000)  o->setProperty ("mod", choice - 7000);
                            else if (choice >= 6000)  o->setProperty ("fine", choice - 6100);
                            else if (choice >= 5000)  o->setProperty ("shift", choice - 5050);
                            else if (choice >= 3000)  o->setProperty ("pan", choice - 3100);
                            else if (choice >= 2000)  o->setProperty ("pitch", choice - 2024);
                            else                      o->setProperty ("chance", choice - 1000);

                            const auto result = app.run ("steps.set", params);

                            if (! result.ok && onStatus)
                                onStatus (result.error, true);
                        });
}

bool ChannelRack::placeInPlaylist (const juce::String& channel)
{
    const auto& p = app.getModel().get();
    const auto* pat = p.currentPatternPtr();
    const auto* ch = p.findChannel (channel);

    if (pat == nullptr || ch == nullptr || ch->isAudio() || ! pat->hasContent (channel))
    {
        if (onStatus)
            onStatus ("O canal não tem notas nem passos neste padrão: não há o que pôr na playlist."_t, true);

        return false;
    }

    // na agulha (o começo do play no SONG), ou no começo do trecho selecionado; na primeira raia livre ali
    const auto selected = app.getTimeSelection();
    const int start = juce::jlimit (0, maxTimelineTicks - pat->lengthTicks(), selected.isEmpty() ? app.playStart() : selected.getStart());
    std::vector<lanestack::Busy> busy;

    for (int t = 0; t < (int) p.playlistTracks.size(); ++t)
        for (auto& i : p.playlistItems)
            if (i.track == p.playlistTracks[(size_t) t].id)
                busy.push_back ({ t, i.start, i.end() });

    // o normalise deixa sempre uma raia vazia no fim; no teto de raias, vale a última
    const int lanes = (int) p.playlistTracks.size();
    const int freeLane = lanestack::firstFree (busy, 0, start, start + pat->lengthTicks(), lanes);
    const int lane = freeLane >= 0 ? freeLane : juce::jmax (0, lanes - 1);
    const auto patternName = pat->name, channelName = ch->name;
    const auto laneName = juce::isPositiveAndBelow (lane, lanes) ? p.playlistTracks[(size_t) lane].name : juce::String();

    const auto result = app.run ("playlist.addItem", args ({ { "kind", "pattern" }, { "ref", pat->id }, { "track", lane + 1 },
                                                             { "start", start }, { "channel", channel } }));

    if (onStatus)
        onStatus (result.ok ? "\""_t + patternName + " · "_t + channelName + "\" na playlist, na raia \""_t + laneName
                                  + "\": só este canal toca nesse bloco (F5 abre a playlist; Ctrl+Z desfaz)."_t
                            : result.error,
                  ! result.ok);

    return result.ok;
}

juce::PopupMenu ChannelRack::makeColourMenu (juce::Colour current)
{
    // a paleta dos canais (laranja, branco e cinza da marca e tons deles); cada item na própria cor
    static const char* names[] = { "Laranja", "Branco", "Cinza", "Laranja claro", "Cinza claro", "Laranja escuro", "Pêssego", "Cinza escuro" };
    juce::PopupMenu menu;

    for (int i = 0; i < colourMenuCount; ++i)
    {
        const auto hex = channelColourForIndex (i);
        juce::PopupMenu::Item item (juce::String::fromUTF8 (names[i]));
        item.itemID = colourMenuBase + i;
        item.colour = theme::fromHex (hex);
        item.isTicked = item.colour == current;
        menu.addItem (item);
    }

    menu.addSeparator();
    menu.addItem (colourMenuBase + colourMenuCount, "Automática (pela posição do canal)"_t);
    return menu;
}

void ChannelRack::showTapeMenu (int row)
{
    juce::PopupMenu menu;
    const auto& r = rows[(size_t) row];

    if (r.isPlugin)
    {
        menu.addItem (8, "Abrir plugin", ! r.problem);
        menu.addSeparator();
    }

    if (r.isSynth)
    {
        menu.addItem (8, "Abrir WHYNOT Synth");
        menu.addSeparator();
    }

    if (r.isPiano)
    {
        for (int i = 0; i < (int) std::size (audio::pianoPresets); ++i)
            menu.addItem (20 + i, "Timbre: "_t + juce::String::fromUTF8 (audio::pianoPresets[i].name), true,
                          r.pianoPreset == audio::pianoPresets[i].id);

        menu.addSeparator();
    }

    const bool instrument = r.isPlugin || r.isSynth || r.isPiano;

    if (! instrument && ! r.isAudio)
    {
        menu.addItem (9, "Ajustes do sampler: afinação, envelope, queda de tom"_t);
        menu.addSeparator();
    }

    menu.addItem (1, "Renomear");
    menu.addSubMenu ("Cor"_t, makeColourMenu (r.colour));

    if (! instrument)
        menu.addItem (2, r.isAudio ? "Trocar arquivo" : "Trocar sample");

    if (! r.isAudio)
    {
        menu.addItem (5, "Abrir no piano roll (F7)");

        // bloco por canal (16/11): o canal sozinho na playlist, para montar o arranjo (a melodia entra antes do kick...)
        {
            const auto* pat = app.getModel().get().currentPatternPtr();
            const bool has = pat != nullptr && pat->hasContent (r.id);
            menu.addItem (13, has ? "Pôr na playlist (só este canal)"_t
                                  : "Pôr na playlist (só este canal): sem notas nem passos neste padrão"_t, has);
        }

        menu.addSeparator();
        if (! instrument)
            menu.addItem (4, "Cortar a si mesmo (nota nova corta a anterior)", true, r.cutItself);

        if (! r.isPiano)
            menu.addItem (6, "Mono: uma nota por vez, com slide (808)", true, r.mono);

        if (! instrument)
            menu.addItem (7, "Respeitar a duração da nota (808)"_t, true, ! r.oneShot);

        if (! instrument)
        {
            // Fatiador: uma fatia por tecla, da grave para a aguda, e as notas no piano roll.
            juce::PopupMenu slicing;
            slicing.addSectionHeader ("Pelas batidas"_t);
            slicing.addItem (30, "Suave (só as fortes)"_t);
            slicing.addItem (31, "Médio"_t);
            slicing.addItem (32, "Forte (até as fracas)"_t);
            slicing.addSectionHeader ("Pela grade"_t);
            slicing.addItem (33, "1/4 (um tempo)"_t);
            slicing.addItem (34, "1/8");
            slicing.addItem (35, "1/16");
            slicing.addSeparator();
            slicing.addItem (36, "Mandar as fatias para o piano roll"_t, r.slices > 0);
            slicing.addItem (37, "Tirar as fatias (volta o sample inteiro)"_t, r.slices > 0);
            menu.addSubMenu (r.slices > 0 ? "Fatiar ("_t + juce::String (r.slices) + " fatias)" : "Fatiar"_t, slicing);
        }

        // Grupo de corte: uma nota de um canal do grupo corta os outros (o chimbal fechado corta o aberto).
        juce::PopupMenu choke;
        choke.addItem (50, "Nenhum", true, r.chokeGroup == 0);

        for (int g = 1; g <= 8; ++g)
            choke.addItem (50 + g, juce::String (g), true, r.chokeGroup == g);

        menu.addSubMenu (r.chokeGroup > 0 ? "Grupo de corte: "_t + juce::String (r.chokeGroup) : "Grupo de corte"_t, choke);

        // Swing: atrasa os passos dos contratempos (100% = sensação de tercina); passos fixos, mais fáceis.
        juce::PopupMenu swingMenu;
        const float swings[] = { 0.0f, 25.0f, 50.0f, 66.0f, 75.0f };

        for (int i = 0; i < (int) std::size (swings); ++i)
            swingMenu.addItem (60 + i, i == 0 ? juce::String ("Sem swing") : juce::String (juce::roundToInt (swings[i])) + "%", true,
                           std::abs (r.swing - swings[i]) < 0.5f);

        menu.addSubMenu (r.swing > 0.0f ? "Swing: "_t + juce::String (juce::roundToInt (r.swing)) + "%" : "Swing"_t, swingMenu);
    }

    if (! r.isAudio && r.notes.empty())
    {
        // passos em tercina (07/12): 3 passos no lugar de 2 (1/16 tercina) ou de 4 (1/8 tercina)
        juce::PopupMenu gridMenu;
        gridMenu.addItem (70, "1/16", true, r.grid == ticksPerStep);
        gridMenu.addItem (71, "1/16 tercina (trap, hi-hat de 3)"_t, true, r.grid == 160);
        gridMenu.addItem (72, "1/8 tercina"_t, true, r.grid == 320);
        menu.addSubMenu (r.grid == 160 ? "Grade dos passos: 1/16 tercina"_t : r.grid == 320 ? "Grade dos passos: 1/8 tercina"_t
                                                                                           : "Grade dos passos"_t, gridMenu);

        // preencher e girar (10/12): o hat a cada 2, o kick a cada 4; girar desloca a linha inteira
        juce::PopupMenu fillMenu;
        for (int i = 0; i < 4; ++i)
            fillMenu.addItem (80 + i, "A cada "_t + juce::String (fillChoices[i]) + " passos"_t);
        fillMenu.addSeparator();
        fillMenu.addItem (84, "Girar um passo para a direita"_t);
        fillMenu.addItem (85, "Girar um passo para a esquerda"_t);
        fillMenu.addSeparator();   // rampa de força (11/12): o hat que cresce ou some
        fillMenu.addItem (86, "Crescendo na força (40 a 127)"_t);
        fillMenu.addItem (87, "Decrescendo na força (127 a 40)"_t);
        fillMenu.addSeparator();   // espelhar e inverter (11/12)
        fillMenu.addItem (88, "Espelhar (de trás para frente)"_t);
        fillMenu.addItem (89, "Inverter (ligados viram desligados)"_t);
        fillMenu.addItem (90, "Humanizar a força (varia um pouco ao acaso)"_t);   // 12/12
        menu.addSubMenu ("Preencher e girar passos"_t, fillMenu);
    }

    // congelar: a trilha do mixer por onde o canal sai (e os canais que saem por ela) vira um WAV
    menu.addSeparator();

    if (r.output == masterTrackId)
        menu.addItem (10, "Congelar canal (mande para uma trilha do mixer antes)"_t, false, false);
    else
        menu.addItem (10, "Congelar canal: o som vira um WAV e a CPU folga"_t, true, r.frozen);

    // renderizar no lugar (bloco 2, 23/10): o que o canal toca na música vira áudio numa raia, e ele fica mudo
    menu.addItem (11, "Renderizar no lugar: vira áudio na playlist, com os efeitos da trilha"_t);
    menu.addItem (12, "Renderizar seco: vira áudio, sem os efeitos (eles continuam ao vivo)"_t);

    if (! r.isAudio)
        menu.addItem (14, "Exportar o MIDI só deste canal..."_t);

    // o 808 no ritmo do kick (12/12): ids 9100 + linha do canal do ritmo
    if (! r.isAudio && rows.size() > 1)
    {
        juce::PopupMenu rhythm;

        for (size_t i = 0; i < rows.size(); ++i)
            if ((int) i != row && ! rows[i].isAudio)
                rhythm.addItem (9100 + (int) i, rows[i].name);

        menu.addSubMenu ("Notas no ritmo de outro canal (o 808 seguindo o kick)"_t, rhythm);
    }

    // sidechain em um clique (12/12): ids 9300 + linha (forte) e 9500 + linha (leve) do canal que dispara; o kick primeiro
    if (rows.size() > 1)
    {
        juce::PopupMenu duck, soft;

        for (int pass = 0; pass < 2; ++pass)   // os que têm "kick" no nome primeiro
            for (size_t i = 0; i < rows.size(); ++i)
                if ((int) i != row && rows[i].name.containsIgnoreCase ("kick") == (pass == 0))
                {
                    duck.addItem (9300 + (int) i, rows[i].name);
                    soft.addItem (9500 + (int) i, rows[i].name);
                }

        duck.addSeparator();
        duck.addSubMenu ("Leve (discreto)"_t, soft);
        menu.addSubMenu ("Sidechain: abaixar quando outro canal toca"_t, duck);
    }

    menu.addSeparator();
    menu.addItem (15, "Duplicar canal (com os passos e as notas)"_t);
    menu.addItem (3, "Remover canal");

    const auto id = rows[(size_t) row].id;
    const bool frozen = r.frozen;
    std::vector<juce::String> rowIds;

    for (auto& x : rows)
        rowIds.push_back (x.id);

    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this).withTargetScreenArea (localAreaToGlobal (tapeBounds (row))),
                        [this, row, id, frozen, rowIds] (int choice)
                        {
                            if (choice == 10)
                            {
                                const auto result = app.run ("channel.setFrozen", args ({ { "channel", id }, { "on", ! frozen } }));

                                if (onStatus && ! result.ok)
                                    onStatus (result.error, true);
                                else if (onStatus && result.value["message"].toString().isNotEmpty())
                                    onStatus (result.value["message"].toString(), false);
                            }

                            if (choice == 11 || choice == 12)
                            {
                                // o render roda aqui, na hora (como o consolidar): o cursor de espera mostra que não travou
                                juce::MouseCursor::showWaitCursor();
                                const auto result = app.run ("channel.renderInPlace", args ({ { "channel", id }, { "effects", choice == 11 } }));
                                juce::MouseCursor::hideWaitCursor();

                                if (onStatus)
                                {
                                    const auto& p = app.getModel().get();
                                    const auto* lane = result.ok ? p.findPlaylistTrack (result.value["lane"].toString()) : nullptr;
                                    onStatus (result.ok ? "Renderizado: virou áudio na raia \""_t + (lane != nullptr ? lane->name : juce::String())
                                                              + "\", e o canal ficou mudo. Ctrl+Z desfaz."_t
                                                        : result.error,
                                              ! result.ok);
                                }
                            }

                            if (choice == 14) chooseChannelMidi (id);
                            if (choice >= colourMenuBase && choice <= colourMenuBase + colourMenuCount)
                            {
                                const auto colour = choice == colourMenuBase + colourMenuCount ? juce::String ("auto")
                                                                                              : channelColourForIndex (choice - colourMenuBase);
                                const auto result = app.run ("channel.setColour", args ({ { "channel", id }, { "colour", colour } }));

                                if (onStatus && ! result.ok)
                                    onStatus (result.error, true);
                            }

                            if (choice == 1) renameChannel (row);
                            if (choice == 2) chooseSamples (row);
                            if (choice == 3) app.run ("channel.remove", args ({ { "channel", id } }));
                            if (choice == 4) app.run ("channel.setCutItself", args ({ { "channel", id } }));
                            if (choice == 5 && onOpenPianoRoll) onOpenPianoRoll (id);
                            if (choice == 6) app.run ("channel.setMono", args ({ { "channel", id } }));
                            if (choice == 7) app.run ("channel.setOneShot", args ({ { "channel", id } }));
                            if (choice == 8) app.run ("plugin.openEditor", args ({ { "channel", id } }));
                            if (choice == 9) showSamplerPanel (row);
                            if (choice == 13) placeInPlaylist (id);
                            if (choice == 15) app.run ("channel.duplicate", args ({ { "channel", id } }));

                            if ((choice >= 9300 && choice < 9300 + (int) rowIds.size()) || (choice >= 9500 && choice < 9500 + (int) rowIds.size()))
                            {
                                const bool soft = choice >= 9500;
                                const auto source = rowIds[(size_t) (choice - (soft ? 9500 : 9300))];
                                const auto result = app.run ("mixer.duck", args ({ { "channel", id }, { "source", source },
                                                                                   { "strength", soft ? "leve" : "forte" } }));

                                if (onStatus)
                                    onStatus (result.ok ? "Sidechain ligado: o canal abaixa a cada batida do outro (compressor na trilha dele, no mixer). Ctrl+Z volta."_t
                                                        : result.error, ! result.ok);
                            }

                            if (choice >= 9100 && choice < 9100 + (int) rowIds.size())
                            {
                                const auto result = app.run ("pianoroll.followRhythm", args ({ { "channel", id }, { "from", rowIds[(size_t) (choice - 9100)] } }));

                                if (onStatus)
                                    onStatus (result.ok ? juce::String ((int) result.value["notes"]) + " notas no ritmo do outro canal, no piano roll. Ctrl+Z volta."_t
                                                        : result.error, ! result.ok);
                            }

                            if (choice >= 50 && choice <= 58)
                                app.run ("channel.setChoke", args ({ { "channel", id }, { "group", choice - 50 } }));

                            if (choice >= 80 && choice <= 83) fillSteps (id, fillChoices[choice - 80]);
                            if (choice == 84 || choice == 85) shiftSteps (id, choice == 84 ? 1 : -1);
                            if (choice == 88 || choice == 89) transformSteps (id, choice == 88 ? "reverse" : "invert");
                            if (choice == 90) transformSteps (id, "humanize");
                            if (choice == 86 || choice == 87) rampSteps (id, choice == 86 ? 40 : 127, choice == 86 ? 127 : 40);

                            if (choice >= 70 && choice <= 72)
                                setStepGrid (id, choice == 70 ? "1/16" : choice == 71 ? "1/16t" : "1/8t");

                            if (choice >= 60 && choice <= 64)
                            {
                                const float swings[] = { 0.0f, 25.0f, 50.0f, 66.0f, 75.0f };
                                app.run ("channel.setSwing", args ({ { "channel", id }, { "amount", swings[choice - 60] } }));
                            }

                            if (choice >= 30 && choice <= 32)
                                slice (id, args ({ { "mode", "attack" }, { "sensitivity", choice == 30 ? "dull" : choice == 31 ? "medium" : "sharp" } }));

                            if (choice >= 33 && choice <= 35)
                                slice (id, args ({ { "mode", "grid" }, { "division", choice == 33 ? "1/4" : choice == 34 ? "1/8" : "1/16" } }));

                            if (choice == 36)
                            {
                                const auto result = app.run ("channel.slicesToPianoRoll", args ({ { "channel", id } }));
                                if (onStatus) onStatus (result.ok ? "Uma nota por fatia no piano roll do padrão atual."_t : result.error, ! result.ok);
                            }

                            if (choice == 37)
                                app.run ("channel.slice", args ({ { "channel", id }, { "mode", "none" } }));

                            if (choice >= 20 && choice < 20 + (int) std::size (audio::pianoPresets))
                                app.run ("piano.setPreset", args ({ { "channel", id }, { "preset", juce::String (audio::pianoPresets[choice - 20].id) } }));
                        });
}

void ChannelRack::showOutputMenu (int row)
{
    juce::PopupMenu menu;
    const auto& p = app.getModel().get();
    const auto current = rows[(size_t) row].output;
    juce::StringArray ids;

    for (auto& m : p.mixer)
    {
        ids.add (m.id);
        menu.addItem (ids.size(), m.name, true, m.id == current);
    }

    const auto channel = rows[(size_t) row].id;

    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this).withTargetScreenArea (localAreaToGlobal (outputBounds (row))),
                        [this, ids, channel] (int choice)
                        {
                            if (choice > 0)
                                app.run ("channel.setOutput", args ({ { "channel", channel }, { "track", ids[choice - 1] } }));
                        });
}

void ChannelRack::showLengthMenu()
{
    juce::PopupMenu menu;

    for (int steps : { 8, 16, 32, 64 })
        menu.addItem (steps, juce::String (steps) + " passos", true, steps == numSteps);

    // dobrar repetindo (12/12): o loop de 1 compasso vira 2, com a segunda metade igual, para variar
    menu.addSeparator();
    menu.addItem (1000, "Dobrar, repetindo o que já tem ("_t + juce::String (numSteps * 2) + " passos)", numSteps * 2 <= 256);

    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this).withTargetScreenArea (localAreaToGlobal (lengthBounds())),
                        [this, doubled = numSteps * 2] (int choice)
                        {
                            if (choice == 1000)
                                app.run ("pattern.setLength", args ({ { "steps", doubled }, { "repeat", true } }));
                            else if (choice > 0)
                                app.run ("pattern.setLength", args ({ { "steps", choice } }));
                        });
}

void ChannelRack::chooseSamples (int row)
{
    chooser = std::make_unique<juce::FileChooser> (row < 0 ? "Escolha os samples"_t : "Escolha o novo sample"_t,
                                                   juce::File::getSpecialLocation (juce::File::userMusicDirectory),
                                                   audioWildcard);

    const auto chooserFlags = juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles
                       | (row < 0 ? juce::FileBrowserComponent::canSelectMultipleItems : 0);
    const auto channel = row >= 0 ? rows[(size_t) row].id : juce::String();

    chooser->launchAsync (chooserFlags, [this, channel] (const juce::FileChooser& fc)
    {
        for (auto& f : fc.getResults())
        {
            const auto result = channel.isEmpty()
                ? app.run ("channel.addSampler", args ({ { "path", f.getFullPathName() }, { "background", true } }))   // fluidez (25/12)
                : app.run ("channel.setSample", args ({ { "channel", channel }, { "path", f.getFullPathName() }, { "background", true } }));

            if (! result.ok && onStatus)
                onStatus (result.error, true);
        }
    });
}

juce::PopupMenu ChannelRack::createAddMenu (std::vector<std::function<void()>>& actions)
{
    using Kind = Favorites::Kind;
    auto& favourites = Favorites::get();
    auto add = [&actions] (std::function<void()> f) { actions.push_back (std::move (f)); return (int) actions.size(); };
    juce::PopupMenu menu;

    std::vector<juce::PluginDescription> instruments;

    for (auto& d : app.knownPlugins())
        if (d.isInstrument)
            instruments.push_back (d);

    favourites.favoritesFirst (instruments, Kind::plugin, [] (const juce::PluginDescription& d) { return d.createIdentifierString(); });

    // Favoritos primeiro (pedido de 21/10). A estrela de cada item desmarca sem fechar o menu.
    int numFavourites = 0;
    auto favouritesHeader = [&menu, &numFavourites]
    {
        if (numFavourites++ == 0)
            menu.addSectionHeader ("Favoritos");
    };

    for (auto& d : instruments)
    {
        if (const auto id = d.createIdentifierString(); favourites.contains (Kind::plugin, id))
        {
            favouritesHeader();
            menu.addItem (favui::menuItem (add ([this, id] { addPluginChannel (id); }), d.name + " (VST3)", Kind::plugin, id));
        }
    }

    for (auto& id : favourites.list (Kind::synthPreset))
    {
        if (const auto* preset = synth::findPreset (id.toStdString()))
        {
            favouritesHeader();
            menu.addItem (favui::menuItem (add ([this, id] { addSynth (id); }), juce::String::fromUTF8 (preset->name.c_str()) + " (WHYNOT Synth)",
                                           Kind::synthPreset, id));
        }
    }

    if (numFavourites > 0)
        menu.addSeparator();

    menu.addItem (add ([this] { chooseSamples (-1); }), "Sample ou loop (arquivo de áudio)..."_t);
    menu.addItem (add ([this] { addSynth(); }), "WHYNOT Synth (melodias, baixos e 808)");
    menu.addItem (add ([this] { addSynth ("3osc-init"); }), "WHYNOT Synth 3 OSC (três osciladores, o jeito simples)"_t);
    menu.addItem (add ([this] { addPiano(); }), "WHYNOT Piano (piano de cauda gravado)");
    menu.addItem (add ([this] { chooseBeatToSlice(); }), "Fatiar um beat ou loop (arquivo de áudio)..."_t);

    juce::PopupMenu vst;

    for (auto& d : instruments)
    {
        const auto id = d.createIdentifierString();
        vst.addItem (favui::menuItem (add ([this, id] { addPluginChannel (id); }),
                                      d.name + (d.manufacturerName.isNotEmpty() ? " (" + d.manufacturerName + ")" : juce::String()),
                                      Kind::plugin, id));
    }

    if (vst.getNumItems() > 0)
        menu.addSubMenu ("Instrumentos VST3", vst);

    return menu;
}

void ChannelRack::showAddMenu()
{
    auto actions = std::make_shared<std::vector<std::function<void()>>>();
    auto menu = createAddMenu (*actions);
    juce::Component::SafePointer<ChannelRack> safe (this);

    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this).withTargetScreenArea (localAreaToGlobal (addButtonBounds())),
                        [safe, actions] (int choice)
                        {
                            if (safe != nullptr && choice > 0 && choice <= (int) actions->size())
                                (*actions)[(size_t) choice - 1]();
                        });
}

void ChannelRack::chooseChannelMidi (const juce::String& channel)
{
    const auto& model = app.getModel();
    const auto* c = model.get().findChannel (channel);

    if (c == nullptr)
        return;

    const auto folder = model.file != juce::File() ? model.projectFolder() : app.getDefaultProjectsFolder();
    chooser = std::make_unique<juce::FileChooser> ("Salvar o MIDI do canal "_t + c->name,
                                                   folder.getChildFile (juce::File::createLegalFileName (c->name) + ".mid"), "*.mid");

    chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles
                              | juce::FileBrowserComponent::warnAboutOverwriting,
                          [this, channel] (const juce::FileChooser& fc)
                          {
                              if (const auto file = fc.getResult(); file != juce::File())
                                  exportChannelMidi (channel, file);
                          });
}

bool ChannelRack::exportChannelMidi (const juce::String& channel, const juce::File& file)
{
    juce::Array<juce::var> only { channel };
    const auto result = app.run ("project.exportMidi", args ({ { "path", file.getFullPathName() }, { "channels", only } }));

    if (onStatus)
        onStatus (result.ok ? "MIDI do canal exportado: "_t + file.withFileExtension ("mid").getFileName()
                                  + (app.getModel().get().songMode ? " (a música inteira)"_t : " (o padrão atual)"_t)
                            : result.error,
                  ! result.ok);

    return result.ok;
}

void ChannelRack::chooseBeatToSlice()
{
    chooser = std::make_unique<juce::FileChooser> ("Escolha o beat ou o loop para fatiar"_t,
                                                   juce::File::getSpecialLocation (juce::File::userMusicDirectory),
                                                   audioWildcard);

    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                          [this] (const juce::FileChooser& fc)
                          {
                              if (const auto file = fc.getResult(); file.existsAsFile())
                                  sliceInBackground (file);
                          });
}

void ChannelRack::sliceInBackground (const juce::File& file)
{
    const auto result = app.run ("channel.addSlicer", args ({ { "path", file.getFullPathName() }, { "background", true } }));

    if (! result.ok)
    {
        if (onStatus) onStatus (result.error, true);
        return;
    }

    if ((bool) result.value["pending"])   // (N6) lido numa thread; o fim avisa na barra
    {
        sliceAsked = true;
        selectionAtSlice = selectedChannel;

        if (onStatus) onStatus ("Fatiando "_t + file.getFileNameWithoutExtension() + "...", false);
        return;
    }

    const auto channel = result.value["channel"].toString();
    setSelectedChannel (channel);

    if (onChannelSelected) onChannelSelected (channel);

    if (onStatus)
        onStatus (juce::String ((int) result.value["slices"]) + " fatias nas teclas "_t
                      + Project::keyName ((int) result.value["firstKey"]) + " a " + Project::keyName ((int) result.value["lastKey"])
                      + ", a " + juce::String ((double) result.value["bpm"], 0) + " BPM. As notas estão no piano roll (F7)."_t,
                  false);
}

void ChannelRack::slice (const juce::String& channel, const juce::var& how)
{
    auto a = how;
    a.getDynamicObject()->setProperty ("channel", channel);
    a.getDynamicObject()->setProperty ("toPianoRoll", true);
    const auto result = app.run ("channel.slice", a);

    if (onStatus)
        onStatus (result.ok ? juce::String ((int) result.value["slices"]) + " fatias nas teclas "_t
                                  + Project::keyName ((int) result.value["firstKey"]) + " a " + Project::keyName ((int) result.value["lastKey"])
                                  + ". As notas do piano roll deste canal foram trocadas por uma por fatia (Ctrl+Z desfaz)."_t
                            : result.error,
                  ! result.ok);
}

void ChannelRack::addPluginChannel (const juce::String& pluginId)
{
    const auto result = app.run ("channel.addPlugin", args ({ { "plugin", pluginId } }));

    if (! result.ok)
    {
        if (onStatus) onStatus (result.error, true);
        return;
    }

    const auto channel = result.value["channel"].toString();
    setSelectedChannel (channel);

    if (onChannelSelected) onChannelSelected (channel);
    if (onStatus) onStatus ("Instrumento no channel rack. Duplo clique no nome abre o plugin."_t, false);
}

void ChannelRack::addSynth (const juce::String& preset)
{
    const auto result = preset.isEmpty() ? app.run ("channel.addSynth") : app.run ("channel.addSynth", args ({ { "preset", preset } }));

    if (! result.ok)
    {
        if (onStatus) onStatus (result.error, true);
        return;
    }

    const auto channel = result.value["channel"].toString();
    setSelectedChannel (channel);

    if (onChannelSelected) onChannelSelected (channel);

    if (onStatus)
        onStatus (preset.isEmpty()            ? "WHYNOT Synth no channel rack. Escolha um preset na janela; duplo clique no nome reabre."_t
                  : preset.startsWith ("3osc") ? "WHYNOT Synth na página 3 OSC: três osciladores lado a lado. Os presets \"3 OSC\" estão na lista."_t
                                               : "WHYNOT Synth com o favorito no channel rack. Duplo clique no nome reabre a janela."_t,
                  false);

    app.run ("plugin.openEditor", args ({ { "channel", channel } }));
}

void ChannelRack::addPiano()
{
    const auto result = app.run ("channel.addPiano");

    if (! result.ok)
    {
        if (onStatus) onStatus (result.error, true);
        return;
    }

    const auto channel = result.value["channel"].toString();
    setSelectedChannel (channel);

    if (onChannelSelected) onChannelSelected (channel);
    if (onStatus) onStatus ("WHYNOT Piano no channel rack. Duplo clique abre o piano roll; botão direito troca o timbre."_t, false);
}

void ChannelRack::renameChannel (int row)
{
    auto* w = new juce::AlertWindow ("Renomear canal", {}, juce::MessageBoxIconType::NoIcon, this);
    w->addTextEditor ("name", rows[(size_t) row].name);
    w->addButton ("Renomear", 1, juce::KeyPress (juce::KeyPress::returnKey));
    w->addButton ("Cancelar", 0, juce::KeyPress (juce::KeyPress::escapeKey));

    const auto id = rows[(size_t) row].id;

    w->enterModalState (true, juce::ModalCallbackFunction::create ([this, w, id] (int choice)
    {
        if (choice == 1)
        {
            const auto result = app.run ("channel.rename", args ({ { "channel", id }, { "name", w->getTextEditorContents ("name") } }));

            if (! result.ok && onStatus)
                onStatus (result.error, true);
        }
    }), true);
}

//==============================================================================
bool ChannelRack::isInterestedInDragSource (const SourceDetails& details)
{
    const auto text = details.description.toString();

    if (text.startsWith (SampleBrowser::dragPrefix))
        return isInterestedInFileDrag ({ text.fromFirstOccurrenceOf (SampleBrowser::dragPrefix, false, false) });

    if (! text.startsWith ("plugin:"))
        return false;

    const auto id = text.fromFirstOccurrenceOf ("plugin:", false, false);

    for (auto& d : app.knownPlugins())
        if (d.createIdentifierString() == id)
            return d.isInstrument;   // efeito vai no mixer, não no rack

    return false;
}

void ChannelRack::itemDropped (const SourceDetails& details)
{
    dragOver = false;
    repaint();

    // som do navegador: o mesmo caminho de um arquivo solto do Explorer (no nome troca o sample, fora cria canal)
    if (const auto text = details.description.toString(); text.startsWith (SampleBrowser::dragPrefix))
    {
        filesDropped ({ text.fromFirstOccurrenceOf (SampleBrowser::dragPrefix, false, false) },
                      details.localPosition.x, details.localPosition.y);
        return;
    }

    addPluginChannel (details.description.toString().fromFirstOccurrenceOf ("plugin:", false, false));
}

bool ChannelRack::isInterestedInFileDrag (const juce::StringArray& files)
{
    for (auto& f : files)
        if (juce::File (f).hasFileExtension ("wav;aif;aiff;flac;ogg;mp3") || juce::File (f).isDirectory())   // pasta = kit
            return true;

    return false;
}

void ChannelRack::filesDropped (const juce::StringArray& files, int x, int y)
{
    dragOver = false;
    const auto h = hitTest ({ x, y });

    // soltar sobre o nome de um canal troca o sample dele; em qualquer outro lugar, cria canais
    if (h.kind == Hit::Kind::tape && files.size() == 1)
    {
        // (fluidez, 25/12) a nota do sample novo é achada numa thread; a troca entra quando ela acaba
        const auto swap = app.run ("channel.setSample", args ({ { "channel", rows[(size_t) h.row].id }, { "path", files[0] }, { "background", true } }));

        if (onStatus && swap.ok && (bool) swap.value["pending"])
            onStatus ("Lendo "_t + juce::File (files[0]).getFileName() + "...", false);
        else if (onStatus && ! swap.ok)
            onStatus (swap.error, true);

        repaint();
        return;
    }

    int added = 0, reading = 0;
    juce::String lastRoot;   // nota achada no último sample com tom (808, melodia)
    juce::String last808;    // o último 808, que nasce mono, com glide e respeitando a nota

    // Pasta de kit: um canal por som, na ordem da bateria, com o papel de cada um.
    for (auto& f : files)
    {
        if (! juce::File (f).isDirectory())
            continue;

        const auto kit = app.run ("channel.addKit", args ({ { "folder", f }, { "background", true } }));

        if (! kit.ok)
        {
            if (onStatus) onStatus (kit.error, true);
            continue;
        }

        if ((bool) kit.value["pending"])   // (N6) os sons são lidos numa thread; o fim avisa na barra
        {
            if (onStatus) onStatus ("Lendo o kit "_t + juce::File (f).getFileName() + "...", false);
            continue;
        }

        const int count = kit.value["channels"].size(), skipped = (int) kit.value["skipped"];
        int bass = 0, hats = 0;

        for (auto& role : *kit.value["roles"].getArray())
        {
            bass += role.toString() == "808" ? 1 : 0;
            hats += role.toString() == "hat" || role.toString() == "openHat" ? 1 : 0;
        }

        if (onStatus)
            onStatus ("Kit "_t + juce::File (f).getFileName() + ": " + juce::String (count) + " canais"
                          + (bass > 0 ? ", " + juce::String (bass) + " 808 mono com glide"_t : juce::String())
                          + (hats > 0 ? ", chimbais no grupo de corte 1"_t : juce::String())
                          + (skipped > 0 ? " (" + juce::String (skipped) + " sons ficaram de fora: o limite é 64)"_t : juce::String()),
                      false);
    }

    for (auto& f : files)
    {
        if (! juce::File (f).hasFileExtension ("wav;aif;aiff;flac;ogg;mp3"))
            continue;

        // (fluidez, 25/12) a leitura do som (nota e papel) vai para a thread de fundo; o canal entra quando ela acaba
        const auto result = app.run ("channel.addSampler", args ({ { "path", f }, { "background", true } }));

        if (result.ok && (bool) result.value["pending"])
        {
            ++reading;
            continue;
        }

        if (result.ok)
        {
            ++added;

            if (result.value["role"].toString() == "808")
                last808 = juce::File (f).getFileNameWithoutExtension();

            if ((bool) result.value["rootDetected"])
            {
                const int cents = juce::roundToInt ((double) result.value["rootCents"]);
                lastRoot = noteNamePt ((int) result.value["rootKey"])
                           + (cents != 0 ? (cents > 0 ? " +" : " ") + juce::String (cents) + " cents" : juce::String());
            }
        }
        else if (onStatus)
            onStatus (result.error, true);
    }

    if (added > 0 && onStatus)   // só arquivos: a pasta de kit já deu o aviso dela
        onStatus ((added == 1 ? juce::String ("Canal adicionado") : juce::String (added) + " canais adicionados")
                      + (lastRoot.isNotEmpty() ? juce::String (". Nota do sample: ") + lastRoot : juce::String())
                      + (last808.isNotEmpty() ? ". "_t + last808 + " entrou como 808: mono, com glide e respeitando a nota"_t : juce::String())
                      + ". Duplo clique no nome abre os ajustes."_t,
                  false);
    else if (reading > 0 && onStatus)   // o aviso de cada som sai na barra quando ele chega
        onStatus (reading == 1 ? juce::String ("Lendo o som...") : "Lendo "_t + juce::String (reading) + " sons...", false);

    repaint();
}

} // namespace whynot
