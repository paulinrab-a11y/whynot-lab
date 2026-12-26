#include "MainComponent.h"
#include "../common/Log.h"
#include "../common/SettingsFolder.h"
#include "../common/StartupTimes.h"
#include "DeviceSettings.h"
#include "DeviceWatch.h"
#include "NoteNames.h"
#include "MainWindow.h"
#include "ShortcutEditor.h"
#include "PluginWindow.h"
#include "StemsUi.h"
#include "WindowOwner.h"
#include "fx/FxEditor.h"
#include "synth/SynthEditor.h"
#include "../app/AppController.h"
#include "../app/CrashReport.h"
#include "../app/Updater.h"
#include "../library/Examples.h"
#include "BeginnerTips.h"
#include "PlayHint.h"
#include "../library/Templates.h"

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

    constexpr int statusHeight = theme::metric::status;
    constexpr int transportHeight = theme::metric::topBar;
    constexpr int gap = theme::metric::gap;

    // O rack ocupa a largura toda do cartão; só cede espaço à barra de rolagem quando ela aparece.
    void fitRack (ChannelRack& rack, juce::Viewport& viewport)
    {
        const bool scrolls = rack.getIdealHeight() > viewport.getHeight();
        rack.setSize (juce::jmax (viewport.getWidth() - (scrolls ? viewport.getScrollBarThickness() : 0), 900), rack.getIdealHeight());
    }

    // altura que sobra para os cartões (tela de cima + fresta + mixer)
    int contentHeight (int totalHeight)   { return totalHeight - statusHeight - transportHeight - gap; }

    // Teclado do computador como piano, no desenho do FL: a fileira de baixo é uma oitava
    // (Z = Dó, S = Dó#...), a de cima é a seguinte (Q = Dó central).
    const std::vector<std::pair<int, int>>& typingLayout()
    {
        static const std::vector<std::pair<int, int>> keys {
            { 'Z', 48 }, { 'S', 49 }, { 'X', 50 }, { 'D', 51 }, { 'C', 52 }, { 'V', 53 }, { 'G', 54 },
            { 'B', 55 }, { 'H', 56 }, { 'N', 57 }, { 'J', 58 }, { 'M', 59 }, { ',', 60 },
            { 'Q', 60 }, { '2', 61 }, { 'W', 62 }, { '3', 63 }, { 'E', 64 }, { 'R', 65 }, { '5', 66 },
            { 'T', 67 }, { '6', 68 }, { 'Y', 69 }, { '7', 70 }, { 'U', 71 }, { 'I', 72 }, { '9', 73 },
            { 'O', 74 }, { '0', 75 }, { 'P', 76 },
        };
        return keys;
    }

    bool isTypingKey (const juce::KeyPress& k)
    {
        const int code = (int) juce::CharacterFunctions::toUpperCase ((juce::juce_wchar) k.getKeyCode());

        for (auto& [key, note] : typingLayout())
            if (key == code)
                return true;

        return false;
    }

    // a saída `name` ainda aparece na lista do driver `type`? (o WASAPI refaz a lista antes de avisar da mudança)
    bool outputListed (juce::AudioDeviceManager& dm, const juce::String& type, const juce::String& name)
    {
        for (auto* t : dm.getAvailableDeviceTypes())
            if (t->getTypeName() == type)
                return t->getDeviceNames (false).contains (name);

        return false;
    }

    // Atalho "de uma tecla": sem Ctrl nem Alt e numa tecla de escrever (L, R...). Espaço e F5-F10 continuam.
    bool isSingleKeyShortcut (const juce::KeyPress& k)
    {
        const auto mods = k.getModifiers();
        const int code = k.getKeyCode();
        return ! mods.isCommandDown() && ! mods.isAltDown() && code > 32 && code < 127;
    }
}

MainComponent::MainComponent (AppController& a)
    : app (a), transport (a), browser (a), sounds (a), playlist (a), rack (a), pianoRoll (a), projects (a.library()), mixer (a)
{
    startup::mark ("painéis da tela");
    juce::LookAndFeel::setDefaultLookAndFeel (&lookAndFeel);
    setLookAndFeel (&lookAndFeel);

    juce::PropertiesFile::Options options;
    options.applicationName = "WHYNOT LAB";
    options.filenameSuffix = ".settings";
    options.folderName = settingsFolderName();
    options.osxLibrarySubFolder = "Application Support";
    settings = std::make_unique<juce::PropertiesFile> (options);

    auto toStatus = [this] (const juce::String& m, bool e) { showStatus (m, e); };
    transport.onFileMenu = [this] { showFileMenu(); };
    transport.onSave = [this] { saveProject (false); };
    transport.onStatus = [this] (const juce::String& m, bool isError) { showStatus (m, isError); };
    transport.onTypingKeyboard = [this] { setTypingKeyboard (! typingKeyboard); };
    rack.onStatus = toStatus;
    mixer.onStatus = toStatus;
    pianoRoll.onStatus = toStatus;
    playlist.onStatus = toStatus;
    projects.onStatus = toStatus;
    projects.onOpenProject = [this] (const juce::File& f) { openProjectFile (f); };
    projects.onCommand = [this] (const juce::String& id, const juce::var& params) { return app.run (id, params); };
    app.onTogglePanel = [this] (const juce::String& panel) { togglePanel (panel); };
    rail.onToggle = [this] (const juce::String& panel) { togglePanel (panel); };
    rail.onSettings = [this] { showAudioSettings(); };
    sounds.onStatus = toStatus;
    app.onShortcutsChanged = [this] { repaint(); };

    // tom do beat: a análise acabou (em segundo plano) -> aviso discreto no pé e as dicas do piano roll
    addChildComponent (beatNotice);
    beatNotice.onUse = [this] { useBeatKey(); };
    beatNotice.onDismiss = [this]
    {
        dismissedBeatKey = beatNoticeId;
        updateBeatNotice();
    };
    app.onBeatKey = [this] (const juce::File&) { beatKeyAnalysed(); };

    // MIDI learn (bloco 4d): "mexa um knob...", "CC 21 ligado a...", no pé
    app.onNotice = [this] (const juce::String& text, bool isError) { showStatus (text, isError); };
    app.onPluginOpening = [this] (const juce::String& text) { showPluginOpening (text); };
    app.onPluginFailure = [this] (const juce::String& text, std::function<void()> reload) { statusBar.showError (text, "Recarregar", std::move (reload)); };

    // separação de stems (06/12): o aviso no fim (os stems já entraram na playlist)
    app.onStems = [this] (const StemSeparator::Status& s, const CommandResult& placed)
    {
        stemsProgress = {};
        stemsui::finished (app, s, placed, [this] (const juce::String& m, bool e) { showStatus (m, e); });
    };

    // a IA (Fase 4): o aviso no pé só aparece com a ponte ligada (--control), pelo setAiHooks
    addChildComponent (aiNotice);
    aiNotice.onToggle = [this]
    {
        if (aiHooks.setEnabled && aiHooks.enabled)
        {
            const bool turnOn = ! aiHooks.enabled();
            aiHooks.setEnabled (turnOn);
            showStatus (turnOn ? "IA ligada: ela volta a usar a WHYNOT no próximo pedido."_t
                               : "IA desligada: a conexão fechou, e as próximas são recusadas até você ligar de novo."_t, false);
        }

        updateAiNotice();
    };

    // a dica tem cantos redondos: a janela dela não pode ser opaca
    tooltips.setOpaque (false);

    // plugins: janela do editor, navegador (F8) e aviso de plugin bloqueado na abertura
    app.setPluginWindowFactory ([this] (te::Plugin& p)
    {
        auto window = PluginWindow::create (p);

        // A janela do plugin pertence à principal: clicar no app não a esconde atrás dele
        // (como as janelas soltas do FL), mas ela não fica por cima dos outros programas.
        if (window != nullptr)
            if (auto* top = getTopLevelComponent(); top != nullptr && top->getPeer() != nullptr && window->getPeer() != nullptr)
                setNativeWindowOwner (window->getWindowHandle(), top->getWindowHandle());

        return window;
    });
    PluginWindow::onClosed = [this] (te::Plugin&) { app.pluginWindowClosed(); updateTitle(); };

    // Janelas dos efeitos nativos (EQ, compressor...): a mesma janela de plugin, com o nosso editor.
    PluginWindow::nativeEditorFactory = [this] (te::Plugin& p) -> std::unique_ptr<juce::Component>
    {
        if (auto* fx = dynamic_cast<WhynotFxPlugin*> (&p))
            return std::make_unique<FxEditor> (app, *fx);

        if (auto* synthPlugin = dynamic_cast<WhynotSynthPlugin*> (&p))
            return std::make_unique<SynthEditor> (app, *synthPlugin);

        return {};
    };
    app.onPluginsChanged = [this] { browser.refresh(); };

    // Um sample que acabou de carregar (ou falhou) fora da thread de mensagem: o aviso de "sem sample" é do rack.
    app.getProjector().onSampleLoadsChanged = [this]
    {
        pendingScreens |= refreshplan::rack;
        refreshScreens (shownScreens());
    };
    app.onScanProgress = [this] (const juce::String& t, double p) { browser.setScanStatus (t, p); };
    browser.onStatus = toStatus;
    browser.onAddInstrument = [this] (const juce::PluginDescription& d)
    {
        const auto r = app.run ("channel.addPlugin", args ({ { "plugin", d.createIdentifierString() } }));

        if (! r.ok)
        {
            showStatus (r.error, true);
            return;
        }

        selectChannel (r.value["channel"].toString());
        showStatus (d.name + " no channel rack", false);
    };
    browser.onAddEffect = [this] (const juce::PluginDescription& d)
    {
        showStatus (d.name + ": para usar este efeito, abra o mixer (F9) e clique em \"Adicionar efeito\" numa trilha."_t, false);
    };
    browser.refresh();
    startup::mark ("navegador");

    // o canal escolhido no rack é o que o piano roll edita
    rack.onChannelSelected = [this] (const juce::String& id) { selectChannel (id); };
    rack.onOpenPianoRoll = [this] (const juce::String& id) { selectChannel (id); showView (View::pianoRoll); };
    pianoRoll.onChannelPicked = [this] (const juce::String& id) { selectChannel (id); };

    playlist.onOpenPattern = [this] (const juce::String& id)
    {
        runCommand ("pattern.select", args ({ { "pattern", id } }));
        showView (View::channelRack);
    };

    rackViewport.setViewedComponent (&rack, false);
    rackViewport.setScrollBarsShown (true, true);

    addAndMakeVisible (rail);
    addAndMakeVisible (transport);
    addChildComponent (browser);
    addChildComponent (sounds);
    addChildComponent (playlist);
    addChildComponent (rackViewport);
    addChildComponent (pianoRoll);
    addChildComponent (projects);
    addAndMakeVisible (divider);
    addAndMakeVisible (mixer);
    addAndMakeVisible (statusBar);
    addChildComponent (welcome);

    // paleta de comandos: executa as ações pelo mesmo mapa das teclas; o resultado dos comandos vai para o pé
    addChildComponent (palette);
    palette.onStatus = toStatus;
    palette.onAction = [this] (const juce::String& id)
    {
        const auto it = actions.find (id);

        if (it == actions.end())
            return false;

        it->second();
        return true;
    };

    // "Comece aqui" (revisão de iniciante, 22/10): três passos; cada um encolhe o cartão e deixa a orientação no pé
    welcome.onBeat = [this]
    {
        // kick, clap e hats no padrão atual, num passo de desfazer: o play já toca alguma coisa
        const auto& p = app.getModel().get();
        auto find = [&p] (const char* word)
        {
            for (auto& c : p.channels)
                if (! c.isAudio() && c.name.equalsIgnoreCase (word))
                    return c.id;

            for (auto& c : p.channels)
                if (! c.isAudio() && c.name.containsIgnoreCase (word))
                    return c.id;

            return juce::String();
        };

        const auto kick = find ("kick"), clap = find ("clap"), hat = find ("hat");

        if (kick.isEmpty() && clap.isEmpty() && hat.isEmpty())
        {
            statusBar.showNote ("Não achei kick, clap e hat no rack. Arraste sons do navegador de Sons (Alt+F8) para o rack."_t);
            return;
        }

        auto put = [this] (const juce::String& channel, std::initializer_list<int> steps)
        {
            if (channel.isNotEmpty())
                for (int s : steps)
                    app.run ("steps.set", args ({ { "channel", channel }, { "index", s }, { "on", true } }));
        };

        app.getCommands().beginGesture ("Beat de exemplo"_t);
        app.run ("transport.setSongMode", args ({ { "on", false } }));
        put (kick, { 0, 10 });
        put (clap, { 4, 12 });
        put (hat, { 0, 2, 4, 6, 8, 10, 12, 14 });
        app.getCommands().endGesture();

        showView (View::channelRack);
        welcome.setCollapsed (true);
        statusBar.showNote ("Beat de exemplo no padrão: aperte o play (espaço) para ouvir. Clique nos passos para mudar."_t);
    };

    welcome.onVoice = [this]
    {
        if (! showMixer)
            togglePanel ("mixer");

        welcome.setCollapsed (true);

        // com o "gravar voz em um clique" da Gravação, o passo grava de verdade: o record.voice monta e arma a trilha
        // "Voz" e liga a contagem e o REC; o play começa (como o botão "Gravar voz" da playlist). Sem ele, mostra o caminho.
        if (app.getCommands().find ("record.voice") != nullptr)
        {
            auto result = app.run ("record.voice");

            if (result.ok)
                result = app.run ("transport.play");

            if (! result.ok)
                statusBar.showError (result.error, "Abrir Áudio e MIDI"_t, [this] { showAudioSettings(); });
            else
                statusBar.showNote ("Gravando a voz depois da contagem. Para parar, aperte o espaço (ou PARAR)."_t);

            return;
        }

        statusBar.showNote ("Para gravar a voz: no mixer, aperte REC numa trilha e depois GRAVAR, lá em cima. "
                            "O microfone e o fone se escolhem em Áudio e MIDI."_t,
                            "Abrir Áudio e MIDI"_t, [this] { showAudioSettings(); });
    };

    welcome.onExport = [this]
    {
        welcome.setCollapsed (true);
        showExport (ExportDialog::Format::mp3);
    };

    addChildComponent (tour);
    tour.onDone = [this] (bool finished)
    {
        settings->setValue ("tourDone", true);
        statusBar.showInfo (finished ? "Pronto. Ajuda > Tour rápido mostra o tour de novo."_t
                                        : "Tour pulado. Ajuda > Tour rápido mostra de novo quando quiser."_t);
    };

    welcome.onClose = [this] (bool forever)
    {
        welcome.setVisible (false);
        welcomeAsked = false;

        if (forever)
            settings->setValue ("welcomeHidden", true);
    };

    layout.setItemLayout (0, 160, -1.0, -0.48);   // tela de cima
    layout.setItemLayout (1, gap, gap, gap);      // a fresta entre os cartões é a divisória
    layout.setItemLayout (2, 220, -1.0, -0.52);   // mixer

    buildActions();
    setWantsKeyboardFocus (true);

    // Clique numa área que não guarda o foco (o fundo do rack, um cartão): sem isto ninguém fica com
    // o foco, a tecla vai para a janela e não desce até aqui, e os atalhos param.
    addMouseListener (this, true);

    app.getModel().addListener (this);
    startup::mark ("ações e ligações da tela");
    refreshAll();
    startup::mark ("tela com o projeto");

    // a placa de som é ouvida o tempo todo, não só com a janela de Áudio e MIDI aberta (ui-atualizacao, 10/11)
    if (! app.isHeadless())
    {
        app.getEngine().getDeviceManager().deviceManager.addChangeListener (this);
        watchAudioDevice();
    }
    setUiScale ((float) settings->getDoubleValue ("uiScale", 1.0));

    // só num projeto novo (não num aberto do disco) e se a pessoa não pediu para não mostrar
    welcome.setVisible (! settings->getBoolValue ("welcomeHidden", false) && app.getModel().file == juce::File());

    setSize (1440, 880);
    startTimerHz (30);

    if (const auto warning = app.takeStartupWarning(); warning.isNotEmpty())
        showStatus (warning, true);

    // queda na última sessão: oferece o autosave depois que a janela aparecer
    juce::Component::SafePointer<MainComponent> safe (this);
    juce::MessageManager::callAsync ([safe]
    {
        if (safe == nullptr)
            return;

        safe->offerRecovery();

        // (app-autosave) queda com janela de plugin aberta: oferece bloquear o suspeito, por cima da recuperação
        // (responder antes de reabrir o autosave, que traria o plugin de volta)
        const auto crash = safe->app.takeCrashNotice();

        if (crash.file.isNotEmpty())
            whynot::log ("Ao abrir, ofereci bloquear: "_t + crash.name);   // a prova de queda (queda-janela) lê o que a pessoa viu

        if (crash.file.isNotEmpty() && crash.offerIsolate)
            juce::AlertWindow::showYesNoCancelBox (juce::MessageBoxIconType::NoIcon, "Plugin suspeito", crash.question,
                                                   "Rodar isolado", "Bloquear", "Agora não"_t, safe.getComponent(),
                                                   juce::ModalCallbackFunction::create ([safe, crash] (int choice)
                                                   {
                                                       // (25/12) 1 = Rodar isolado, 2 = Bloquear, 0 = Agora não: nada muda sem o clique
                                                       if (safe != nullptr && choice == 1)
                                                           safe->showStatus (safe->app.isolateSuspect (crash), false);
                                                       else if (safe != nullptr && choice == 2)
                                                           safe->showStatus (safe->app.blockSuspect (crash), false);
                                                   }));
        else if (crash.file.isNotEmpty())
            juce::AlertWindow::showOkCancelBox (juce::MessageBoxIconType::NoIcon, "Plugin suspeito", crash.question,
                                                "Bloquear", "Agora não"_t, safe.getComponent(),
                                                juce::ModalCallbackFunction::create ([safe, crash] (int choice)
                                                {
                                                    if (safe != nullptr && choice == 1)
                                                        safe->showStatus (safe->app.blockSuspect (crash), false);
                                                }));

        safe->startupOffersDone = true;   // (avisos-tela) daqui em diante o timer oferece os takes recuperados
    });
}

MainComponent::~MainComponent()
{
    stopTimer();
    app.getEngine().getDeviceManager().deviceManager.removeChangeListener (this);
    app.getModel().removeListener (this);
    releaseTypedNotes();
    app.onTogglePanel = nullptr;
    app.onShortcutsChanged = nullptr;
    app.onBeatKey = nullptr;
    app.onNotice = nullptr;
    app.onPluginOpening = nullptr;
    app.onPluginFailure = nullptr;
    app.onStems = nullptr;
    app.onPluginsChanged = nullptr;
    app.getProjector().onSampleLoadsChanged = nullptr;
    app.onScanProgress = nullptr;
    PluginWindow::onClosed = nullptr;
    PluginWindow::nativeEditorFactory = nullptr;
    app.setPluginWindowFactory (nullptr);   // a lambda guarda this: uma tela fora (captureOffscreen) não pode ficar nela
    setLookAndFeel (nullptr);
    juce::LookAndFeel::setDefaultLookAndFeel (nullptr);
}

//==============================================================================
void MainComponent::projectChanged (const ProjectModel& model)
{
    projectChangedMasked (model, change::all);
}

void MainComponent::projectChangedMasked (const ProjectModel&, change::Mask what)
{
    refreshAll (what);
    updateBeatNotice();
}

//==============================================================================
// Tom do beat
const BeatKeyAnalyzer::Result* MainComponent::mainBeatKey (std::shared_ptr<const BeatKeyAnalyzer::Result>& keep) const
{
    auto* analyzer = app.beatKey();

    if (analyzer == nullptr)
        return nullptr;

    const auto beats = analyzer->beatsOf (app.getModel());

    if (beats.empty())
        return nullptr;

    keep = analyzer->find (beats.front().file);
    return keep != nullptr && keep->ok && keep->analysis.found() ? keep.get() : nullptr;
}

void MainComponent::updateBeatNotice()
{
    std::shared_ptr<const BeatKeyAnalyzer::Result> keep;
    const auto* r = mainBeatKey (keep);
    bool show = false;

    if (r != nullptr)
    {
        const auto& best = r->analysis.best();
        const auto& p = app.getModel().get();
        beatNoticeId = r->file.getFullPathName() + "|" + r->stamp + "|" + juce::String (best.root) + (best.major ? "M" : "m");

        // só quando muda algo: o tom do projeto já é esse, ou a pessoa disse "agora não"
        show = ! (p.keyRoot == best.root && p.scale == (best.major ? "major" : "minor")) && beatNoticeId != dismissedBeatKey;

        if (show)
            beatNotice.show (beatKeyText (r->analysis), beatKeyDetails (r->analysis));
    }

    if (show != beatNotice.isVisible())
    {
        beatNotice.setVisible (show);
        layoutBeatNotice();
        repaint (getLocalBounds().removeFromBottom (statusHeight));
    }
    else if (show)
    {
        layoutBeatNotice();
    }
}

void MainComponent::beatKeyAnalysed()
{
    pendingScreens |= refreshplan::pianoRoll;   // as dicas do 808 dependem da análise
    refreshScreens (shownScreens());
    updateBeatNotice();

    // o tom do beat é o do projeto: só uma mensagem, sem pedir nada
    std::shared_ptr<const BeatKeyAnalyzer::Result> keep;

    if (const auto* r = mainBeatKey (keep); r != nullptr && ! beatNotice.isVisible() && beatNoticeId != dismissedBeatKey)
        showStatus (beatKeyText (r->analysis) + ", o mesmo do projeto"_t, false);
}

void MainComponent::useBeatKey()
{
    std::shared_ptr<const BeatKeyAnalyzer::Result> keep;

    if (const auto* r = mainBeatKey (keep))
    {
        const auto& best = r->analysis.best();
        const auto result = app.run ("project.setKey", args ({ { "root", best.root }, { "scale", best.major ? "major" : "minor" } }));
        showStatus (result.ok ? "Tom do projeto: "_t + keyName (best) + ". No piano roll, as notas fora da escala ficam escuras."_t
                              : result.error, ! result.ok);
    }

    updateBeatNotice();
}

void MainComponent::layoutBeatNotice()
{
    auto bar = getLocalBounds().removeFromBottom (statusHeight).reduced (theme::metric::pad, 0);
    bar.removeFromRight (typingKeyboard ? 520 : 300);
    int limit = -1;

    // o pé agora é a StatusBar (Design), um componente: os avisos ficam por cima dela, e a mensagem acaba antes.
    // A IA (Fase 4) fica mais à direita; o tom do beat, à esquerda dela.
    if (aiNotice.isVisible())
    {
        aiNotice.setBounds (bar.removeFromRight (juce::jmin (aiNotice.getIdealWidth(), bar.getWidth() / 2)));
        aiNotice.toFront (false);
        limit = aiNotice.getX();
        bar.removeFromRight (16);
    }

    if (beatNotice.isVisible())
    {
        const int width = juce::jmin (beatNotice.getIdealWidth(), bar.getWidth() / 2);
        beatNotice.setBounds (bar.removeFromRight (width));
        beatNotice.toFront (false);
        limit = beatNotice.getX();
    }

    statusBar.setMessageLimit (limit < 0 ? -1 : limit - statusBar.getX() - 16);
}

//==============================================================================
// A IA (Fase 4, fatia 4.5)
void MainComponent::setAiHooks (AiHooks hooks)
{
    aiHooks = std::move (hooks);
    updateAiNotice();
}

void MainComponent::updateAiNotice()
{
    if (! aiHooks.connected)
        return;   // sem ponte (o app abriu sem --control): o aviso nunca aparece

    using State = AiStatusNotice::State;
    const auto state = ! aiHooks.enabled()                          ? State::off
                     : aiCard != nullptr                            ? State::waiting
                     : aiHooks.connected()                          ? State::connected
                                                                    : State::hidden;

    if (state != aiNotice.getState())
    {
        aiNotice.setState (state);
        layoutBeatNotice();
        repaint (getLocalBounds().removeFromBottom (statusHeight));
    }
}

void MainComponent::askAi (const juce::String& title, const juce::String& commandId, const juce::String& reason,
                           const juce::String& details, int seconds, std::function<void (bool)> answer)
{
    cancelAiQuestion();   // a ponte pergunta uma coisa por vez; uma pergunta velha aberta não vale mais

    aiCard = std::make_unique<AiConfirmCard> (title, commandId, reason, details, seconds);
    aiCard->onAnswer = [this, answer] (bool allowed)
    {
        cancelAiQuestion();   // fecha o cartão (ele sai depois: estamos dentro do clique dele)
        answer (allowed);
    };

    addAndMakeVisible (*aiCard);
    aiCard->setBounds (AiConfirmCard::boundsIn (getLocalBounds().withTrimmedTop (theme::metric::topBar).withTrimmedLeft (theme::metric::rail)));
    aiCard->toFront (false);   // por cima das telas, sem tirar o foco dos atalhos
    updateAiNotice();
}

juce::Rectangle<int> MainComponent::capturePng (const juce::String& screenName, juce::String& channel, int maxWidth, const juce::File& png, juce::String& error)
{
    static const std::map<juce::String, View> views { { "playlist", View::playlist }, { "channelRack", View::channelRack },
                                                      { "pianoRoll", View::pianoRoll }, { "projects", View::projects } };
    const auto found = views.find (screenName.isEmpty() && channel.isNotEmpty() ? juce::String ("pianoRoll") : screenName);

    if (screenName.isNotEmpty() && found == views.end())
    {
        error = "Tela desconhecida: "_t + screenName + ". Use playlist, channelRack, pianoRoll ou projects."_t;
        return {};
    }

    // o canal do piano roll (teste 6.5 da Fase 4: a IA só via o canal que estava escolhido)
    if (channel.isNotEmpty())
    {
        const auto& p = app.getModel().get();
        const auto* wanted = p.findChannel (channel);

        if (wanted == nullptr || wanted->isAudio())
        {
            juce::StringArray choices;

            for (auto& c : p.channels)
                if (! c.isAudio() && choices.size() < 24)
                    choices.add (c.name + " (" + c.id + ")");

            error = (wanted == nullptr ? "Canal desconhecido: "_t + channel : "O canal "_t + wanted->name + " é de áudio e não tem piano roll"_t)
                  + ". Os canais com piano roll: "_t + (choices.isEmpty() ? juce::String ("nenhum") : choices.joinIntoString (", ")) + ".";
            return {};
        }

        selectChannel (wanted->id);
    }

    if (found != views.end())
        showView (found->second);

    channel = pianoRoll.getChannel();

    if (getWidth() <= 0 || getHeight() <= 0)
    {
        error = "A tela ainda não tem tamanho."_t;
        return {};
    }

    flushPendingRefresh();   // nenhuma tela entra velha na captura

    // de software: no Windows a imagem nativa é do Direct2D, e ler dela com um Graphics aberto já travou o autoteste
    auto image = juce::SoftwareImageType().convert (createComponentSnapshot (getLocalBounds(), true, 1.0f));

    if (image.getWidth() > maxWidth)
        image = image.rescaled (maxWidth, juce::jmax (1, image.getHeight() * maxWidth / image.getWidth()), juce::Graphics::highResamplingQuality);

    png.deleteFile();
    juce::FileOutputStream out (png);
    juce::PNGImageFormat format;

    if (! out.openedOk() || ! format.writeImageToStream (image, out))
    {
        error = "Não consegui gravar a captura em "_t + png.getFullPathName();
        return {};
    }

    return image.getBounds();
}

juce::Rectangle<int> MainComponent::captureOffscreen (AppController& app, const juce::String& view, juce::String& channel, int maxWidth,
                                                      const juce::File& png, juce::String& error)
{
    MainComponent screen (app);
    screen.setSize (1440, 900);
    return screen.capturePng (view, channel, maxWidth, png, error);
}

void MainComponent::cancelAiQuestion()
{
    if (aiCard != nullptr)
    {
        removeChildComponent (aiCard.get());
        retiredAiCard = std::move (aiCard);   // pode estar dentro do clique do próprio cartão: sai na próxima vez
    }

    updateAiNotice();
}

void MainComponent::refreshAll (change::Mask what)
{
    const auto& p = app.getModel().get();

    // canal do piano roll: o escolhido, se ainda existe; senão o primeiro com notas
    // no padrão atual; senão o primeiro sampler
    const auto* chosen = p.findChannel (selectedChannel);

    if (chosen == nullptr || chosen->isAudio())
    {
        selectedChannel.clear();
        const auto* pattern = p.currentPatternPtr();

        for (auto& c : p.channels)
            if (! c.isAudio() && pattern != nullptr && pattern->notesFor (c.id) != nullptr) { selectedChannel = c.id; break; }

        for (auto& c : p.channels)
            if (selectedChannel.isEmpty() && ! c.isAudio()) selectedChannel = c.id;
    }

    if (selectedChannel != app.liveChannel())
        app.setLiveChannel (selectedChannel);   // o controlador e o teclado tocam o canal escolhido

    transport.refresh (p);
    rack.setSelectedChannel (selectedChannel);
    pianoRoll.setChannel (selectedChannel);

    // Só as telas que dependem do que mudou, e só as que estão à vista: a aba de trás e o mixer recolhido ficam
    // pendentes e se atualizam ao aparecer (resized) ou no flushPendingRefresh (ui-atualizacao, 10/11). Arrastar
    // uma nota no piano roll refazia as prévias e os blocos da playlist a cada passo do mouse.
    pendingScreens |= refreshplan::screensFor (what);
    refreshScreens (shownScreens());
    updateTitle();
}

refreshplan::Screens MainComponent::shownScreens() const noexcept
{
    // pelo estado (a aba e os painéis), não pelo isShowing(): a captura sem janela monta a tela fora da área de trabalho
    return refreshplan::visibleScreens (showUpper && view == View::channelRack, showUpper && view == View::pianoRoll,
                                        showUpper && view == View::playlist, showMixer);
}

void MainComponent::flushPendingRefresh()
{
    refreshScreens (refreshplan::allScreens);
}

void MainComponent::refreshScreens (refreshplan::Screens allowed)
{
    const auto plan = refreshplan::split (pendingScreens, allowed);

    if (plan.now == 0)
        return;

    pendingScreens = plan.pending;   // antes de chamar: o resized() daqui de baixo passa por aqui de novo
    const auto& p = app.getModel().get();

    if ((plan.now & refreshplan::rack) != 0)       rack.refresh (p);
    if ((plan.now & refreshplan::pianoRoll) != 0)  pianoRoll.refresh (p);
    if ((plan.now & refreshplan::playlist) != 0)   playlist.refresh (p);
    if ((plan.now & refreshplan::mixer) != 0)      mixer.refresh (p);

    if ((plan.now & refreshplan::rack) != 0)
    {
        // O channel rack ocupa a altura do conteúdo (até 60% da tela); o mixer fica com o resto.
        // Só reajusta quando o número de canais muda, para não desfazer um arrasto da divisória.
        if (rack.getIdealHeight() != lastRackHeight)
        {
            lastRackHeight = rack.getIdealHeight();
            updateSplit();
            resized();
        }

        fitRack (rack, rackViewport);
    }
}

void MainComponent::selectChannel (const juce::String& id)
{
    if (id == selectedChannel)
        return;

    releaseTypedNotes();   // a nota segurada não fica presa no canal anterior
    selectedChannel = id;
    app.setLiveChannel (id);
    rack.setSelectedChannel (id);
    pianoRoll.setChannel (id);

    if (view == View::pianoRoll && showUpper)
        pianoRoll.focusGrid();   // o Ctrl+V depois de trocar de canal já cola (vídeo do produtor, 22/10)
}

void MainComponent::updateSplit()
{
    // O channel rack ocupa a altura do conteúdo (até 60%); playlist e piano roll pedem mais espaço.
    // O mixer precisa de uns 300 px para o fader ser usável.
    const int available = contentHeight (getHeight());
    const int upperHeight = view == View::channelRack
        ? juce::jlimit (120, juce::jmax (120, (int) (available * 0.6)), lastRackHeight + 2)
        : (available >= 820 ? (int) (available * 0.64) : juce::jmax (200, available - 300));
    layout.setItemLayout (0, 120, -0.85, upperHeight);
    layout.setItemLayout (2, 160, -1.0, juce::jmax (160, available - upperHeight));
}

juce::Component& MainComponent::upperComponent()
{
    switch (view)
    {
        case View::playlist:    return playlist;
        case View::pianoRoll:   return pianoRoll;
        case View::projects:    return projects;
        case View::channelRack: break;
    }

    return rackViewport;
}

void MainComponent::selectMixerTrack (const juce::String& idOrName)
{
    // Primeiro pelo id (mx_...), depois pelo nome; "Master" também vale para o master.
    const auto& p = app.getModel().get();

    if (p.findMixer (idOrName) != nullptr)
    {
        mixer.selectTrack (idOrName);
        return;
    }

    for (auto& m : p.mixer)
    {
        if (m.name == idOrName || (idOrName == "Master" && m.isMaster()))
        {
            mixer.selectTrack (m.id);
            return;
        }
    }
}

void MainComponent::showIdeas (const juce::String& idOrName)
{
    const auto& p = app.getModel().get();

    for (auto& c : p.channels)
        if (c.id == idOrName || c.name == idOrName)
            selectChannel (c.id);

    showView (View::pianoRoll);
    pianoRoll.setIdeasVisible (true);
}

void MainComponent::importMidi()
{
    app.cancelOpening ("A abertura foi cancelada: abra de novo."_t);   // a resposta desta caixa vale para o projeto de agora
    // as notas entram no canal escolhido, no padrão atual: o piano roll aparece para mostrar onde
    showView (View::pianoRoll);
    pianoRoll.chooseMidiFile();
}

void MainComponent::showView (View v)
{
    // Em tela baixa, piano roll e playlist precisam do espaço do mixer: ele sai (F9 traz de volta)
    // e volta sozinho quando o channel rack aparece de novo.
    const int available = contentHeight (getHeight());

    if (v != View::channelRack && showMixer && getHeight() > 0 && available < 820)
    {
        showMixer = false;
        mixerAutoHidden = true;
        showStatus ("Mixer escondido para dar espaço. F9 mostra de novo."_t, false);
    }
    else if (v == View::channelRack && mixerAutoHidden)
    {
        showMixer = true;
        mixerAutoHidden = false;
    }

    view = v;
    showUpper = true;
    updateSplit();
    resized();

    if (v == View::pianoRoll)
        pianoRoll.focusGrid();   // Ctrl+C/V, setas e Delete valem sem clicar na grade antes
}

void MainComponent::updateTitle()
{
    if (auto* window = findParentComponentOfClass<juce::DocumentWindow>())
    {
        const auto& model = app.getModel();
        const auto name = model.file == juce::File() ? model.get().name : model.file.getFileNameWithoutExtension();
        window->setName ((model.dirty ? "*" : "") + name + " - WHYNOT LAB");
    }
}

void MainComponent::timerCallback()
{
    // agulha, medidores e o visor andam no ritmo da tela (animateFrame, pelo VBlank). Sem VBlank (a janela
    // ainda não apareceu, área de trabalho remota) eles seguem por aqui, a 30 Hz, como antes.
    if (! frames.isActive())
        animateFrame (1.0 / 30.0);

    if (! focusedOnce && isShowing())
    {
        focusedOnce = true;
        grabKeyboardFocus();   // ao abrir, os atalhos já valem sem precisar clicar
    }

    updateAiNotice();   // "IA conectada" (só com a ponte ligada; muda a tela só quando o estado muda)

    // tecla solta sem evento (a janela perdeu o foco no meio): a nota não fica presa
    for (auto it = typedNotes.begin(); it != typedNotes.end();)
    {
        if (! juce::KeyPress::isKeyCurrentlyDown (it->first) || ! hasKeyboardFocus (true))
        {
            app.liveNote ({}, it->second, 0, false);
            it = typedNotes.erase (it);
        }
        else
        {
            ++it;
        }
    }

    const auto& p = app.getModel().get();
    const bool playing = app.isPlaying();

    // o começo do play no PAT (29/10): a marca na régua do piano roll e sobre os passos do rack
    const int patternStart = p.songMode ? -1 : app.patternStart();
    rack.setPatternStart (patternStart);
    pianoRoll.getGrid().setPatternStart (patternStart);

    // a entrada de gravação trocada na tela de Áudio (record.setInput não mexe no projeto): o cabeçalho da raia armada
    playlist.checkRecordInput();

    // a gravação avisa (passou para o SONG, nada armado, take curto...): vai para a barra de status
    if (auto* rec = app.recorder(); rec != nullptr && rec->messageSerial() != recordMessageSerial)
    {
        recordMessageSerial = rec->messageSerial();

        if (rec->lastMessage().isNotEmpty())
            showStatus (rec->lastMessage(), false);
    }

    // separação de stems (06/12): o progresso no pé, com Cancelar (só repinta quando o número muda)
    if (const auto t = stemsui::progressText (app); t != stemsProgress)
    {
        stemsProgress = t;

        if (t.isNotEmpty())
            statusBar.showNote (t, "Cancelar"_t, [this] { app.run ("audio.cancelStems"); });
    }

    // a escuta pelo app pergunta uma vez se a pessoa está de fone (fatia 8): nas caixas, a voz vira microfonia
    if (auto* rec = app.recorder(); rec != nullptr && rec->headphoneQuestionSerial() != headphoneQuestionSeen)
    {
        headphoneQuestionSeen = rec->headphoneQuestionSerial();
        askHeadphones();
    }

    // o pé: o problema que continua valendo e a luz do teclado-piano (a StatusBar só repinta se mudar)
    // (31/12) os inserts do mixer também (o plugin que falta num efeito não aparecia), e o texto diz "com problema": o
    // motivo (sample ou plugin) vem logo depois
    const auto& problems = app.getProjector().sampleProblems();
    const auto& fx = app.getProjector().insertProblems();
    const int standing = problems.size() + fx.size();
    statusBar.setStandingProblem (standing == 0 ? juce::String()
                                  : juce::String (standing) + (standing == 1 ? " problema: "_t : " problemas: "_t)
                                        + (problems.size() > 0 ? problems.getAllValues()[0] : fx.getAllValues()[0]));
    statusBar.setLamp (typingKeyboard ? "Teclado-piano: "_t + noteNamePt (juce::jlimit (0, 127, 48 + 12 * typingOctave))
                                            + " · "_t + juce::String (typingVelocity)
                                      : juce::String());

    // apertou play e a placa de som não abriu: o erro fica, com o caminho para resolver
    if (playing && ! wasPlaying && app.getEngine().getDeviceManager().deviceManager.getCurrentAudioDevice() == nullptr)
        statusBar.showError ("Sem saída de som: a placa de som não abriu. Escolha a saída e teste o som em Áudio e MIDI."_t,
                             "Abrir Áudio e MIDI"_t, [this] { showAudioSettings(); });
    else if (playing && ! wasPlaying)   // apertou play e nada vai tocar: diz por quê (12/12)
        if (const auto hint = silentPlayHint (app.getModel().get()); hint.isNotEmpty())
            statusBar.showNote (hint);

    wasPlaying = playing;

    // abriu um projeto do disco (ou a recuperação abriu): o "Comece aqui" sai
    if (welcome.isVisible() && app.getModel().file != juce::File() && ! welcomeAsked)
        welcome.setVisible (false);

    // (avisos-tela) o que o abrir e o salvar tiveram para contar (projeto de versão mais nova, caminhos recusados,
    // arquivos que não foram para samples/): um por vez no pé, e cada um fica até ser fechado. Vem depois do
    // "Aberto: ..." e do "Salvo" do mesmo gesto, que saem da frente.
    for (auto& n : app.takeProjectNotices())
        pendingNotices.emplace_back (n.text, n.warning);

    // (avisos-tela) take que uma queda deixou sem guardar (achado na partida ou ao abrir o projeto): oferece pôr na
    // playlist, um por vez, depois das caixas da partida e sem abrir caixa por cima de outra nem no meio de um take.
    if (startupOffersDone && ! app.isHeadless() && ! app.recoveredTakes.empty()
        && juce::ModalComponentManager::getInstance()->getNumModalComponents() == 0
        && ! (app.recorder() != nullptr && app.recorder()->isRecording()))
        offerRecoveredTake();

    if (! pendingNotices.empty() && ! statusBar.hasPill())
    {
        const auto next = pendingNotices.front();
        pendingNotices.erase (pendingNotices.begin());

        if (next.second)
            statusBar.showError (next.first);
        else
            statusBar.showNote (next.first);
    }

    updateTitle();
}

void MainComponent::animateFrame (double dt)
{
    transport.tick();
    mixer.tick();

    const auto& p = app.getModel().get();
    const auto* pattern = p.currentPatternPtr();
    const int length = pattern != nullptr ? pattern->lengthSteps : 16;
    const bool playing = app.isPlaying();

    // A agulha na posição que se ouve (leva 46): a do último bloco de áudio, andando no relógio, menos a latência da
    // placa (HeardClock); o suavizador segura o tremor que sobra, no andamento de agora (com a curva de andamento).
    if (! playing)
        heardClock.reset();

    const double heard = playing ? heardClock.update (app.audibleSeconds(), juce::Time::getMillisecondCounterHiRes() / 1000.0,
                                                      app.outputLatencySeconds())
                                 : -1.0;
    const double ticks = playheadSmoother.update (playing ? app.stepsAt (heard) * ticksPerStep : -1.0, dt,
                                                  (playing ? app.bpmAt (heard) : p.bpm) / 60.0 * ticksPerBeat);

    // No modo song o padrão não tem um "agora" único: o playhead fica só na playlist.
    rack.setPlayheadStep (playing && ! p.songMode ? ((int) std::floor (ticks / ticksPerStep + 1.0e-6)) % juce::jmax (1, length) : -1);
    pianoRoll.setPlayhead (playing && ! p.songMode ? std::fmod (ticks, (double) juce::jmax (1, length * ticksPerStep)) : -1.0);
    pianoRoll.getGrid().refreshLitKeys();   // a tecla acende com o teclado-piano e o MIDI também parado

    // leva 53: a rolagem, o zoom e o arrasto da playlist andam no ritmo da tela. Só com ela à vista: sem janela (o
    // autoteste, a captura) a vista vai direto ao lugar.
    if (playlist.isShowing())
        playlist.animate (dt);

    playlist.setPlayhead (playing && p.songMode ? ticks : -1.0);
    playlist.setNeedle (! playing && p.songMode ? app.playStart() : -1);   // a agulha parada responde ao clique no quadro seguinte
}

//==============================================================================
// A placa de som que some e volta (ui-atualizacao, 10/11). Antes, só o play avisava que não havia saída.
void MainComponent::watchAudioDevice()
{
    auto& dm = app.getEngine().getDeviceManager().deviceManager;
    deviceLost = false;
    watchedSetup = dm.getAudioDeviceSetup();
    watchedDeviceType = dm.getCurrentAudioDeviceType();
    watchedOutput = dm.getCurrentAudioDevice() != nullptr ? watchedSetup.outputDeviceName : juce::String();
}

juce::String MainComponent::describeAudioDevice (juce::AudioDeviceManager& dm)
{
    if (auto* device = dm.getCurrentAudioDevice())
        return device->getTypeName() + " / " + device->getName() + ", " + juce::String (device->getCurrentSampleRate(), 0)
                 + " Hz, buffer de "_t + juce::String (device->getCurrentBufferSizeSamples()) + " amostras";

    return "nenhum aparelho aberto"_t;
}

void MainComponent::changeListenerCallback (juce::ChangeBroadcaster*)
{
    auto& dm = app.getEngine().getDeviceManager().deviceManager;
    CrashReport::setAudioDevice (describeAudioDevice (dm).toStdString());   // o registro de queda diz a placa da hora
    const auto setup = dm.getAudioDeviceSetup();

    devicewatch::Facts f;
    f.watching = watchedOutput.isNotEmpty();
    f.lost = deviceLost;
    f.open = dm.getCurrentAudioDevice() != nullptr;
    f.isWatched = f.open && f.watching && dm.getCurrentAudioDeviceType() == watchedDeviceType && setup.outputDeviceName == watchedOutput;
    f.watchedListed = f.watching && outputListed (dm, watchedDeviceType, watchedOutput);

    // a última escolha da pessoa em Áudio e MIDI (o JUCE não mexe nela quando cai na saída padrão)
    if (const auto chosen = dm.createStateXml(); chosen != nullptr && f.lost)
    {
        const auto output = chosen->getStringAttribute ("audioOutputDeviceName", chosen->getStringAttribute ("audioDeviceName"));
        f.explicitOther = output.isNotEmpty() && (output != watchedOutput || chosen->getStringAttribute ("deviceType") != watchedDeviceType);
    }

    const auto keys = app.getKeyMap().describeKeys ("view.settings");
    const auto whereToFix = "Áudio e MIDI"_t + (keys.isNotEmpty() ? " (" + keys + ")" : juce::String());
    const auto name = juce::String ("\"") + watchedOutput + "\"";
    auto openSettings = [this] { showAudioSettings(); };

    switch (devicewatch::decide (f))
    {
        case devicewatch::Action::none:
            break;

        case devicewatch::Action::track:
            watchAudioDevice();
            break;

        case devicewatch::Action::lostNoSound:
            deviceLost = true;
            statusBar.showError ("A placa de som "_t + name + " foi desconectada: sem saída de som. Conecte de novo (ela volta sozinha) ou escolha outra saída em "_t
                                     + whereToFix + ".",
                                 "Abrir Áudio e MIDI"_t, openSettings);
            break;

        case devicewatch::Action::lostFallback:
            deviceLost = true;
            statusBar.showNote ("A placa de som "_t + name + " foi desconectada. O som passou para \""_t + setup.outputDeviceName
                                    + "\". Quando ela voltar, o som volta para ela. Outra saída: "_t + whereToFix + ".",
                                "Abrir Áudio e MIDI"_t, openSettings);
            break;

        case devicewatch::Action::returned:
            watchAudioDevice();
            statusBar.showInfo ("A placa de som "_t + name + " voltou: o som está nela de novo."_t);
            break;

        case devicewatch::Action::reopen:
        {
            // gravando, a placa não troca no meio do take; e se o driver agora é outro, a escolha fica com a pessoa
            auto* rec = app.recorder();

            if ((rec != nullptr && rec->isRecording()) || dm.getCurrentAudioDeviceType() != watchedDeviceType)
            {
                watchAudioDevice();
                statusBar.showNote ("A placa de som "_t + name + " voltou. Para usar de novo, escolha a saída em "_t + whereToFix + ".",
                                    "Abrir Áudio e MIDI"_t, openSettings);
                break;
            }

            // do jeito que estava (saída, taxa e buffer). O false não mexe na escolha guardada. O aviso de mudança
            // que isto dispara chega depois (é assíncrono) e só confirma a vigia.
            const auto error = dm.setAudioDeviceSetup (watchedSetup, false);
            const bool opened = error.isEmpty() && dm.getCurrentAudioDevice() != nullptr;
            watchAudioDevice();   // deu ou não, para de esperar: uma falha não vira laço de tentativas

            if (opened)
                statusBar.showInfo ("A placa de som "_t + name + " voltou: o som está nela de novo."_t);
            else
                statusBar.showError ("A placa de som "_t + name + " voltou, mas não abriu"_t + (error.isNotEmpty() ? " (" + error + ")" : juce::String())
                                         + ". Escolha a saída em "_t + whereToFix + ".",
                                     "Abrir Áudio e MIDI"_t, openSettings);
            break;
        }
    }
}

/** (26/12) O "Abrindo Nome (2 de 5)" enquanto um VST3 abre na thread da tela. Janela própria, sem foco nem clique. */
class PluginOpeningNote : public juce::Component
{
public:
    PluginOpeningNote()
    {
        setOpaque (true);   // sem janela em camadas: o peer pinta direto no WM_PAINT dele
        setWantsKeyboardFocus (false);
        setInterceptsMouseClicks (false, false);
    }

    juce::String text;
    int paints = 0;   // para o autoteste
    double shownAt = 0.0;   // quando apareceu (o log diz quanto ficou na tela)

    void paint (juce::Graphics& g) override
    {
        ++paints;
        g.fillAll (theme::colour::floating);
        g.setColour (theme::colour::floatingEdge);
        g.drawRect (getLocalBounds());
        g.setColour (theme::colour::text);
        g.setFont (theme::font (theme::type::body, theme::Weight::medium));
        g.drawText (text, getLocalBounds().reduced (16, 0), juce::Justification::centred, true);
    }
};

void MainComponent::showPluginOpening (const juce::String& text)
{
    // O sync está no meio: o modelo é o novo e o motor ainda é o velho, e os medidores do mixer e da barra apontam para
    // trilhas do Projector que podem estar saindo. Pintar a janela principal agora (performAnyPendingRepaintsNow dela)
    // pintaria tudo que estivesse sujo nela. Por isso o aviso é uma janela à parte: o peer dela pinta só ela, e nada
    // da fila de mensagens roda (nenhum clique entra com o projeto pela metade, nenhum sync recomeça).
    if (text.isEmpty())
    {
        if (openingNote != nullptr && openingNote->isVisible())
        {
            openingNote->setVisible (false);
            const auto ms = juce::Time::getMillisecondCounterHiRes() - static_cast<PluginOpeningNote&> (*openingNote).shownAt;
            whynot::log ("Aviso de abrir escondido, ficou "_t + juce::String (juce::roundToInt (ms)) + " ms na tela");
        }

        return;
    }

    if (! isShowing())
        return;

    // com outro programa na frente, o aviso não aparece por cima dele
    if (! juce::Process::isForegroundProcess())
    {
        whynot::log (text + " (aviso não mostrado: o app não está na frente)"_t);
        return;
    }

    if (openingNote == nullptr)
        openingNote = std::make_unique<PluginOpeningNote>();

    auto& note = static_cast<PluginOpeningNote&> (*openingNote);
    note.text = text;
    const auto font = theme::font (theme::type::body, theme::Weight::medium);
    const int width = juce::jlimit (240, juce::jmax (240, getWidth() - 80), juce::GlyphArrangement::getStringWidthInt (font, text) + 48);
    // junto da barra de baixo, fora do centro: a caixa de licença que o plugin abrir costuma vir no meio
    const auto bar = statusBar.getScreenBounds();
    note.setBounds (juce::Rectangle<int> (width, 44).withPosition (bar.getX() + 12, bar.getY() - 44 - 8));

    if (! note.isOnDesktop())
    {
        note.addToDesktop (juce::ComponentPeer::windowIsTemporary | juce::ComponentPeer::windowIgnoresMouseClicks
                           | juce::ComponentPeer::windowIgnoresKeyPresses);
        // a janela principal é a dona: o aviso fica acima dela, some com ela minimizada e não fica acima de outro programa
        if (auto* top = getTopLevelComponent(); top != nullptr && top->getPeer() != nullptr)
            setNativeWindowOwner (note.getWindowHandle(), top->getWindowHandle());

        // no Windows, o Direct2D só pinta no vblank (o performAnyPendingRepaintsNow dele não faz nada: a prova mostrou
        // "NÃO pintou" em todos); o GDI pinta no WM_PAINT desta janela, na hora. Só esta janelinha, a principal segue no D2D
        if (auto* peer = note.getPeer(); peer != nullptr && peer->getAvailableRenderingEngines().size() > 1)
            peer->setCurrentRenderingEngine (0);
    }

    if (! note.isVisible())
        note.shownAt = juce::Time::getMillisecondCounterHiRes();

    note.setVisible (true);   // no Windows, SW_SHOWNA: não tira o foco da janela principal
    note.repaint();
    const int before = note.paints;

    if (auto* peer = note.getPeer())
        peer->performAnyPendingRepaintsNow();

    // a prova (mcp/test/abrindo-plugin.test.ts) lê se pintou antes de o plugin abrir; no Mac pode ficar para depois
    whynot::log (text + (note.paints > before ? " (aviso pintado na hora)"_t : " (aviso NÃO pintou na hora)"_t));
}

void MainComponent::showStatus (const juce::String& text, bool isError)
{
    // o aviso comum some em 7 s; o erro fica até ser fechado (revisão de iniciante, 22/10)
    if (isError)
        statusBar.showError (text);
    else
        statusBar.showInfo (text);
}

void MainComponent::runCommand (const juce::String& id, const juce::var& params)
{
    const auto result = app.run (id, params);

    if (! result.ok)
        showStatus (result.error, true);
}

//==============================================================================
void MainComponent::paint (juce::Graphics& g)
{
    using namespace theme;
    g.fillAll (colour::background);

    // (fluidez, 25/12) a primeira pintura fecha a conta do tempo de abrir, no registro da sessão
    if (! firstPaintDone)
    {
        firstPaintDone = true;
        startup::mark ("primeira pintura");

        if (const auto times = startup::finish(); times.isNotEmpty() && sessionlog::isOpen())
            whynot::log ("Abertura: "_t + times);
    }

    // o pé (mensagem, erro, teclado-piano e escala) é a StatusBar
}

void MainComponent::paintOverChildren (juce::Graphics& g)
{
    // As telas são cartões: recorta os cantos com o preto do fundo.
    g.setColour (theme::colour::background);

    for (juce::Component* c : { &upperComponent(), (juce::Component*) &mixer, (juce::Component*) &browser, (juce::Component*) &sounds })
        if (c->isVisible())
            g.fillPath (theme::cornerMask (c->getBounds().toFloat(), theme::metric::radiusCard));
}

void MainComponent::resized()
{
    // toda troca de aba e todo painel que abre passam por aqui: a tela que apareceu se atualiza antes de ser desenhada
    refreshScreens (shownScreens());

    layoutBeatNotice();
    updateSplit();

    if (aiCard != nullptr)
        aiCard->setBounds (AiConfirmCard::boundsIn (getLocalBounds().withTrimmedTop (theme::metric::topBar).withTrimmedLeft (theme::metric::rail)));
    auto r = getLocalBounds();
    statusBar.setBounds (r.removeFromBottom (statusHeight));
    rail.setBounds (r.removeFromLeft (theme::metric::rail));
    rail.setState (view, showUpper, showMixer, showBrowser, showSounds);
    transport.setBounds (r.removeFromTop (transportHeight));
    r.removeFromRight (gap);

    // navegador de sons ou de plugins: um cartão fixo à esquerda das telas (um de cada vez).
    // O que sai é escondido antes: o de sons para a prévia ao ficar invisível.
    (showSounds ? (juce::Component&) browser : (juce::Component&) sounds).setVisible (false);
    browser.setVisible (showBrowser);
    sounds.setVisible (showSounds);

    if (showBrowser || showSounds)
    {
        (showSounds ? (juce::Component&) sounds : (juce::Component&) browser).setBounds (r.removeFromLeft (272));
        r.removeFromLeft (gap);
    }

    auto& upper = upperComponent();

    for (juce::Component* c : { (juce::Component*) &playlist, (juce::Component*) &rackViewport, (juce::Component*) &pianoRoll,
                                (juce::Component*) &projects })
        c->setVisible (showUpper && c == &upper);

    mixer.setVisible (showMixer);
    divider.setVisible (showUpper && showMixer);

    if (showUpper && showMixer)
    {
        juce::Component* comps[] = { &upper, &divider, &mixer };
        layout.layOutComponents (comps, 3, r.getX(), r.getY(), r.getWidth(), r.getHeight(), true, true);
    }
    else if (showUpper)
    {
        upper.setBounds (r);
    }
    else if (showMixer)
    {
        mixer.setBounds (r);
    }

    fitRack (rack, rackViewport);

    // "Comece aqui" no canto de cima à direita da tela de cima (ou do mixer, se ela estiver escondida)
    if (welcome.isVisible())
    {
        const auto host = showUpper ? upper.getBounds() : mixer.getBounds();
        const auto size = welcome.idealSize();
        welcome.setBounds (host.getRight() - size.x - theme::metric::pad, host.getY() + theme::metric::toolbar + theme::metric::gap,
                           size.x, size.y);
        welcome.toFront (false);
    }

    tour.setBounds (getLocalBounds());   // por cima de tudo, com o cartão ao lado da área de cada passo
}

//==============================================================================
void MainComponent::buildActions()
{
    // O que cada ação do KeyMap faz. As teclas ficam no KeyMap (preset FL ou WHYNOT, trocáveis).
    auto toggle = [this] (const char* panel) { return [this, panel] { runCommand ("view.toggle", args ({ { "panel", panel } })); }; };

    actions = {
        { "transport.togglePlay",  [this] { runCommand ("transport.togglePlay"); } },
        { "transport.togglePause", [this] { runCommand ("transport.togglePause"); } },
        { "transport.songMode",    [this] { runCommand ("transport.setSongMode"); } },
        { "transport.metronome",   [this] { runCommand ("transport.setMetronome", args ({ { "on", ! app.getModel().get().metronome } })); } },
        { "transport.record",      [this] { runCommand ("transport.record"); } },
        { "record.cancel",         [this] { runCommand ("record.cancel"); } },
        { "transport.countIn",     [this]
          {
              const auto result = app.run ("record.setCountIn");
              const int bars = result.ok ? (int) result.value["countIn"] : 0;
              showStatus (! result.ok ? result.error
                                      : bars == 0 ? "Contagem desligada."_t
                                                  : "Contagem de "_t + juce::String (bars) + (bars == 1 ? " compasso antes de gravar."_t : " compassos antes de gravar."_t),
                          ! result.ok);
          } },
        { "file.new",              [this] { newProject(); } },
        { "file.open",             [this] { openProject(); } },
        { "file.save",             [this] { saveProject (false); } },
        { "file.saveAs",           [this] { saveProject (true); } },
        { "file.saveNewVersion",   [this] { saveNewVersion(); } },
        { "file.importMidi",       [this] { importMidi(); } },
        { "export.wav",            [this] { showExport (ExportDialog::Format::wav); } },
        { "export.mp3",            [this] { showExport (ExportDialog::Format::mp3); } },
        { "export.midi",           [this] { showExport (ExportDialog::Format::midi); } },
        { "export.stems",          [this] { showExport (ExportDialog::Format::stems); } },
        { "pattern.new",           [this] { goToEmptyPattern(); } },
        { "pattern.clone",         [this] { runCommand ("pattern.clone"); } },
        { "pattern.next",          [this] { stepPattern (1); } },
        { "pattern.previous",      [this] { stepPattern (-1); } },
        { "edit.undoToggle",       [this] { runCommand ("edit.undoToggle"); } },
        { "edit.undo",             [this] { runCommand ("edit.undo"); } },
        { "edit.redo",             [this] { runCommand ("edit.redo"); } },
        { "playlist.addMarker",    [this] { addMarkerAtNeedle(); } },
        { "transport.tapTempo",    [this] { transport.tapTempo(); } },
        { "view.playlist",         toggle ("playlist") },
        { "view.channelRack",      toggle ("channelRack") },
        { "view.pianoRoll",        toggle ("pianoRoll") },
        { "view.projects",         toggle ("projects") },
        { "projects.switchDeck",   [this] { if (view == View::projects && showUpper) projects.switchDeck(); } },
        { "view.files",            toggle ("sounds") },
        { "view.plugins",          toggle ("plugins") },
        { "view.mixer",            toggle ("mixer") },
        { "view.settings",         [this] { showAudioSettings(); } },
        { "view.shortcuts",        [this] { ShortcutEditor::show (app, this); } },
        { CommandPalette::actionId, [this] { palette.open(); } },
        { "keyboard.typing",       [this] { setTypingKeyboard (! typingKeyboard); } },
        { "record.captureMidi",    [this]
          {
              // a última frase tocada ao vivo vira notas do padrão, no canal escolhido (bloco 3)
              const auto result = app.run ("record.captureMidi");
              showStatus (result.ok ? juce::String ((int) result.value["notes"]) + " notas capturadas no padrão atual."_t : result.error, ! result.ok);
          } },
        { "automation.capture",    [this]
          {
              // (22/12) o que os controles fizeram tocando no SONG, com o AUTO desligado, vira curva
              const auto result = app.run ("automation.capture");
              showStatus (result.ok ? "Automação capturada ("_t + juce::String (result.value["lanes"].size()) + " curvas). Ctrl+Z desfaz." : result.error,
                          ! result.ok);
          } },
        { "record.logger",         [this]
          {
              // gravador sempre ligado (07/12): a entrada escolhida fica na memória, para salvar o que acabou de passar
              const bool on = ! (bool) app.run ("record.setLogger").value["on"];
              const auto result = app.run ("record.setLogger", args ({ { "on", on } }));
              showStatus (! result.ok ? result.error
                          : on ? "Gravador sempre ligado: guardando os últimos "_t + juce::String (juce::roundToInt ((double) result.value["seconds"]))
                                     + " s da entrada. Salve com \"Salvar o áudio que acabou de passar\"."_t
                               : "Gravador sempre ligado: desligado."_t,
                          ! result.ok);
          } },
        { "record.captureAudio",   [this]
          {
              const auto result = app.run ("record.captureAudio");
              showStatus (result.ok ? "Salvo: "_t + juce::String ((double) result.value["seconds"], 1) + " s num canal de áudio novo, na playlist (Ctrl+Z volta)."_t
                                    : result.error, ! result.ok);
          } },
        { "record.saveMaster",     [this]
          {
              // gravador do master (23/12): o que tocou no último minuto, num WAV, sem ter apertado gravar
              const auto result = app.run ("record.saveMaster");
              showStatus (result.ok ? "Salvo: os últimos "_t + juce::String ((double) result.value["seconds"], 1) + " s do master em "
                                          + result.value["path"].toString()
                                    : result.error, ! result.ok);
          } },
        { "ui.zoomIn",             [this] { setUiScale (uiScale + 0.1f); } },
        { "ui.zoomOut",            [this] { setUiScale (uiScale - 0.1f); } },
        { "ui.zoomReset",          [this] { setUiScale (1.0f); } },
    };
}

void MainComponent::addMarkerAtNeedle()
{
    // Alt+T, como no FL: tocando a música, onde a agulha está agora; parado, na agulha (o clique na régua)
    const auto& p = app.getModel().get();
    const int at = app.isPlaying() && p.songMode ? juce::roundToInt (app.positionInSteps() * ticksPerStep) : app.playStart();
    const auto result = app.run ("playlist.addMarker", args ({ { "at", juce::jmax (0, at) } }));
    const int barTicks = juce::jmax (1, 16 / juce::jmax (1, p.timeSigDen)) * juce::jmax (1, p.timeSigNum) * ticksPerStep;

    showStatus (result.ok ? "Marcador no compasso "_t + juce::String (juce::jmax (0, at) / barTicks + 1)
                                + ". Botão direito nele (na régua da playlist) dá o nome: Intro, Refrão..."_t
                          : result.error, ! result.ok);
}

void MainComponent::stepPattern (int delta)
{
    const auto& p = app.getModel().get();

    for (int i = 0; i < (int) p.patterns.size(); ++i)
        if (p.patterns[(size_t) i].id == p.currentPattern)
        {
            const int next = i + delta;

            if (juce::isPositiveAndBelow (next, (int) p.patterns.size()))
                runCommand ("pattern.select", args ({ { "pattern", p.patterns[(size_t) next].id } }));

            return;
        }
}

void MainComponent::goToEmptyPattern()
{
    // Como o F4 do FL: o próximo padrão vazio depois do atual; se não houver, um novo
    const auto& p = app.getModel().get();
    bool afterCurrent = false;

    for (auto& pat : p.patterns)
    {
        if (pat.id == p.currentPattern)
        {
            afterCurrent = true;
            continue;
        }

        if (! afterCurrent)
            continue;

        const bool empty = pat.notes.empty() || std::all_of (pat.notes.begin(), pat.notes.end(), [] (const auto& kv) { return kv.second.empty(); });
        const bool noSteps = std::all_of (pat.steps.begin(), pat.steps.end(), [] (const auto& kv)
                                          { return std::none_of (kv.second.begin(), kv.second.end(), [] (const Step& s) { return s.on; }); });

        if (empty && noSteps)
        {
            runCommand ("pattern.select", args ({ { "pattern", pat.id } }));
            return;
        }
    }

    runCommand ("pattern.add");
}

bool MainComponent::keyPressed (const juce::KeyPress& key)
{
    // Com o teclado-piano ligado, as teclas de nota tocam (em keyStateChanged) e os atalhos
    // de uma tecla só ficam desligados, como no FL. Ctrl, Alt, Espaço e as teclas F continuam.
    // - e = mudam a oitava e [ e ] a força (o FL usa o teclado numérico, que notebook não tem).
    if (typingKeyboard && ! key.getModifiers().isCommandDown() && ! key.getModifiers().isAltDown())
    {
        const auto c = key.getTextCharacter();
        const int octave = c == '-' ? -1 : (c == '=' || c == '+' ? 1 : 0);
        const int force = c == '[' ? -20 : (c == ']' ? 20 : 0);

        if (octave != 0 || force != 0)
        {
            typingOctave = juce::jlimit (-3, 3, typingOctave + octave);
            typingVelocity = juce::jlimit (10, 127, typingVelocity + force);
            showStatus ("Teclado-piano: "_t + typingRangeText(), false);
            repaint (getLocalBounds().removeFromBottom (statusHeight));
            return true;
        }
    }

    if (typingKeyboard && isSingleKeyShortcut (key))
        return isTypingKey (key) || app.getKeyMap().actionFor (key).isNotEmpty();

    const auto id = app.getKeyMap().actionFor (key);

    if (auto it = actions.find (id); id.isNotEmpty() && it != actions.end())
    {
        it->second();
        return true;
    }

    // Alt+← e Alt+→ no PAT, com o rack ou o piano roll na tela (29/10): o começo do play anda um tempo, como o Alt+setas
    // da playlist pula a agulha de marcador em marcador
    if (const bool left = key == juce::KeyPress (juce::KeyPress::leftKey, juce::ModifierKeys::altModifier, 0);
        (left || key == juce::KeyPress (juce::KeyPress::rightKey, juce::ModifierKeys::altModifier, 0))
        && showUpper && (view == View::pianoRoll || view == View::channelRack) && ! app.getModel().get().songMode)
    {
        // um tempo para trás (o tempo inteiro antes; no meio de um tempo, o começo dele) ou para a frente
        const int now = app.patternStart();
        const int target = left ? (now <= 0 ? 0 : (now - 1) / ticksPerBeat * ticksPerBeat) : (now / ticksPerBeat + 1) * ticksPerBeat;
        const auto* pat = app.getModel().get().currentPatternPtr();

        if (pat != nullptr && target >= 0 && target < pat->lengthTicks())
            runCommand ("transport.setPatternStart", args ({ { "at", target } }));

        return true;
    }

    // Ctrl+C/X/V/B com o piano roll na tela e o foco fora da grade (o clique no channel rack para escolher o canal):
    // valem nas notas, como no FL (vídeo do produtor, 22/10)
    if (view == View::pianoRoll && showUpper && pianoRoll.handleClipboardKey (key))
        return true;

    return false;
}

bool MainComponent::keyStateChanged (bool)
{
    if (! typingKeyboard)
        return false;

    const auto mods = juce::ModifierKeys::currentModifiers;
    bool handled = false;

    for (auto& [code, note] : typingLayout())
    {
        const bool down = juce::KeyPress::isKeyCurrentlyDown (code) && ! mods.isCommandDown() && ! mods.isAltDown();
        const auto held = typedNotes.find (code);

        if (down && held == typedNotes.end())
        {
            const int played = juce::jlimit (0, 127, note + 12 * typingOctave);

            if (app.liveNote ({}, played, typingVelocity, true))
                typedNotes[code] = played;   // solta a mesma nota, mesmo se a oitava mudar no meio

            handled = true;
        }
        else if (! down && held != typedNotes.end())
        {
            app.liveNote ({}, held->second, 0, false);
            typedNotes.erase (held);
            handled = true;
        }
    }

    return handled;
}

void MainComponent::mouseDown (const juce::MouseEvent&)
{
    auto* focused = juce::Component::getCurrentlyFocusedComponent();

    if (focused == nullptr || (focused != this && ! isParentOf (focused)))
        grabKeyboardFocus();
}

void MainComponent::releaseTypedNotes()
{
    for (auto& [code, note] : typedNotes)
        app.liveNote ({}, note, 0, false);

    typedNotes.clear();
}

juce::String MainComponent::typingRangeText() const
{
    // Z é a nota mais grave do mapa e P a mais aguda (48 e 76 sem mudar a oitava)
    return noteNamePt (juce::jlimit (0, 127, 48 + 12 * typingOctave)) + " a "_t
           + noteNamePt (juce::jlimit (0, 127, 76 + 12 * typingOctave))
           + ", força "_t + juce::String (typingVelocity) + " (- = oitava, [ ] força)"_t;
}

void MainComponent::setTypingKeyboard (bool on)
{
    if (on == typingKeyboard)
        return;

    typingKeyboard = on;
    transport.setTypingKeyboard (on);
    layoutBeatNotice();
    PianoRollGrid::singleKeyShortcuts = ! on;
    PlaylistGrid::singleKeyShortcuts = ! on;
    releaseTypedNotes();

    const auto* channel = app.getModel().get().findChannel (selectedChannel);
    showStatus (on ? "Teclado-piano ligado: Z a M e Q a U tocam "_t + (channel != nullptr ? channel->name : juce::String ("o canal escolhido"))
                       + ", " + typingRangeText() + ". Atalhos de uma tecla (como L) ficam desligados até o Ctrl+T."_t
                   : "Teclado-piano desligado: as letras voltam a ser atalhos."_t,
                false);
    repaint (getLocalBounds().removeFromBottom (statusHeight));
}

void MainComponent::setUiScale (float scale)
{
    uiScale = juce::jlimit (0.8f, 2.0f, std::round (scale * 10.0f) / 10.0f);
    juce::Desktop::getInstance().setGlobalScaleFactor (uiScale);
    settings->setValue ("uiScale", (double) uiScale);
    statusBar.setRightText ("Interface " + juce::String (juce::roundToInt (uiScale * 100)) + "%   Ctrl+= / Ctrl+-");
    repaint();
}

void MainComponent::setPluginsVisible (bool visible)
{
    showBrowser = visible;
    showSounds = showSounds && ! visible;
    resized();
}

void MainComponent::setSoundsVisible (bool visible)
{
    showSounds = visible;
    showBrowser = showBrowser && ! visible;
    resized();
}

void MainComponent::togglePanel (const juce::String& panel)
{
    // templates (16/11): as duas ações da paleta (template.choose e template.saveDialog) abrem a escolha e o nome
    if (panel == "template.choose")
    {
        templateMenu().showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&transport));
        return;
    }

    if (panel == "template.saveDialog")
    {
        saveTemplateDialog();
        return;
    }

    // A tecla da tela que já está à vista esconde ela (se o mixer estiver aberto);
    // a de outra tela troca para ela. Nunca fica tudo escondido.
    if (panel == "plugins")
    {
        setPluginsVisible (! showBrowser);
        return;
    }

    if (panel == "sounds")
    {
        setSoundsVisible (! showSounds);
        return;
    }

    if (panel == "mixer")
    {
        mixerAutoHidden = false;
        showMixer = ! showMixer || ! showUpper;
        resized();
        return;
    }

    View target = View::channelRack;
    if (panel == "playlist")        target = View::playlist;
    else if (panel == "pianoRoll")  target = View::pianoRoll;
    else if (panel == "projects")   target = View::projects;
    else if (panel != "channelRack") return;

    if (target == view && showUpper && showMixer)
    {
        showUpper = false;
        resized();
        return;
    }

    showView (target);
}

//==============================================================================
void MainComponent::showFileMenu()
{
    auto& keys = app.getKeyMap();
    juce::PopupMenu menu;

    auto add = [&menu, &keys] (const char* action, const juce::String& text, std::function<void()> run, bool enabled = true)
    {
        juce::PopupMenu::Item item (text);
        item.setEnabled (enabled);
        item.shortcutKeyDescription = keysForThisSystem (keys.describeKeys (action));
        item.setAction (std::move (run));
        menu.addItem (item);
    };

    const bool saved = app.getModel().file != juce::File();

    add ("file.new", "Novo projeto", [this] { newProject(); });
    menu.addSubMenu ("Novo a partir de template"_t, templateMenu());
    add ("file.open", "Abrir...", [this] { openProject(); });
    add ("file.openAutosave", "Abrir um autosave...", [this] { openAutosave(); });
    add ("file.importMidi", "Importar MIDI...", [this] { importMidi(); });
    {
        // exemplos (12/12): um beat que já toca, para o iniciante ouvir e mexer
        juce::PopupMenu examplesMenu;

        for (auto& e : examples::all())
            examplesMenu.addItem (juce::String::fromUTF8 (e.title), [this, id = juce::String (e.id)] { openExample (id); });

        menu.addSubMenu ("Abrir exemplo (um beat que já toca)"_t, examplesMenu);
    }
    menu.addSeparator();
    add ("file.save", "Salvar", [this] { saveProject (false); });
    add ("file.saveAs", "Salvar como...", [this] { saveProject (true); });
    add ("file.saveNewVersion", "Salvar nova versão"_t, [this] { saveNewVersion(); }, saved);
    add ("template.saveDialog", "Salvar como template..."_t, [this] { saveTemplateDialog(); });
    {
        // templates (16/11): qual o "novo projeto" usa, e apagar os seus (vão para Templates/apagados)
        juce::PopupMenu choose, remove;
        const auto chosen = templates::defaultName();
        choose.addItem ("De fábrica (o kit em 140 BPM)"_t, true, chosen.isEmpty(),
                        [this] { runCommand ("template.setDefault", args ({ { "name", "" } })); });

        for (auto& t : templates::list())
        {
            choose.addItem (t.name, true, t.isDefault, [this, name = t.name] { runCommand ("template.setDefault", args ({ { "name", name } })); });

            if (! t.factory)
                remove.addItem (t.name, [this, name = t.name] { runCommand ("template.delete", args ({ { "name", name } })); });
        }

        menu.addSubMenu ("Template do novo projeto"_t, choose);
        menu.addSubMenu ("Apagar template"_t, remove, remove.getNumItems() > 0);
    }
    menu.addItem ("Limpar o projeto (tirar o que não é usado)..."_t, [this] { cleanupProject(); });
    menu.addItem ("Checar a mix (volume e mono)..."_t, [this] { checkMix(); });   // 12/12: para o iniciante, antes de exportar
    menu.addSeparator();
    add ("export.wav", "Exportar WAV...", [this] { showExport (ExportDialog::Format::wav); });
    add ("export.mp3", "Exportar MP3...", [this] { showExport (ExportDialog::Format::mp3); });
    add ("export.midi", "Exportar MIDI...", [this] { showExport (ExportDialog::Format::midi); });
    add ("export.stems", "Exportar stems...", [this] { showExport (ExportDialog::Format::stems); });
    add ("record.saveMaster", "Salvar os últimos 60 s do master (WAV)"_t, [this] { if (auto f = actions.find ("record.saveMaster"); f != actions.end()) f->second(); });
    menu.addSeparator();
    add ("view.settings", "Áudio e MIDI..."_t, [this] { showAudioSettings(); });
    add ("view.shortcuts", "Atalhos de teclado...", [this] { ShortcutEditor::show (app, this); });
    add ("keyboard.typing", typingKeyboard ? "Desligar teclado-piano" : "Ligar teclado-piano", [this] { setTypingKeyboard (! typingKeyboard); });

    // Tema de cores (docs/design.md): troca na hora, em todas as janelas abertas, e fica salvo
    auto useScheme = [this] (theme::ColourScheme s)
    {
        if (s == theme::currentScheme())
            return;

        const auto before = theme::currentScheme();
        theme::applyScheme (s);
        lookAndFeel.refreshColours();
        theme::reskinAll (before);

        if (auto* window = findParentComponentOfClass<juce::DocumentWindow>())
            window->setBackgroundColour (theme::colour::background);

        settings->setValue ("theme", theme::schemeKey (s));
        showStatus ("Tema de cores: "_t + theme::schemeName (s), false);
    };

    juce::PopupMenu themes;

    for (auto s : theme::allSchemes)
        themes.addItem (theme::schemeName (s) + (s == theme::ColourScheme::whynot ? " (padrão)"_t : juce::String()), true,
                        s == theme::currentScheme(), [useScheme, s] { useScheme (s); });

    menu.addSubMenu ("Tema de cores", themes);
    menu.addSeparator();

    juce::PopupMenu help;
    help.addItem ("Dicas para começar..."_t, [this] { showBeginnerTips(); });   // 12/12
    help.addItem ("Mostrar o \"Comece aqui\""_t, [this] { showWelcomeCard(); });
    help.addItem ("Tour rápido (5 passos)"_t, [this] { startTour(); });   // 22/12   // volta mesmo depois do "Não mostrar de novo"
    help.addSeparator();
    help.addItem ("Procurar atualização..."_t, [this] { checkForUpdate (true); });
    help.addItem ("Sobre a WHYNOT LAB...", [this] { showAbout(); });
    menu.addSubMenu ("Ajuda", help);
    menu.addItem ("Sair", [] { juce::JUCEApplication::getInstance()->systemRequestedQuit(); });

    menu.showMenuAsync (juce::PopupMenu::Options().withMinimumWidth (260));
}

void MainComponent::showAbout()
{
    // Créditos que as licenças pedem (docs/licencas.md). O do piano é da CC BY 3.0 do Salamander.
    const auto text = juce::String::fromUTF8 (
        "WHYNOT LAB, a DAW da WHYNOT.\n\n"
        "Feita com o JUCE (AGPLv3) e o Tracktion Engine (GPLv3 ou posterior). "
        "MP3 com o LAME (LGPL). ASIO pelo SDK da Steinberg (GPLv3). "
        "Esticar o áudio no tempo com o signalsmith-stretch (Signalsmith Audio, MIT). "
        "Separar stems com o demucs.cpp (Sevag H, MIT) e o Eigen (MPL-2.0); o modelo HTDemucs (Meta) é baixado à parte.\n\n"
        "WHYNOT Piano: Salamander Grand Piano V3, gravado por Alexander Holm, licença CC BY 3.0 "
        "(creativecommons.org/licenses/by/3.0). Modificado para a WHYNOT LAB: 8 das 16 camadas de força, "
        "sem o ruído do pedal. Origem: freepats.zenvoid.org.");

    juce::AlertWindow::showAsync (juce::MessageBoxOptions()
                                      .withIconType (juce::MessageBoxIconType::NoIcon)
                                      .withTitle ("Sobre a WHYNOT LAB")
                                      .withMessage (text)
                                      .withButton ("Fechar")
                                      .withAssociatedComponent (this),
                                  nullptr);
}

//==============================================================================
// Atualização automática (05/12, src/app/Updater.h). Nada aqui interrompe quem está produzindo: a conferência e o
// download rodam em segundo plano, o aviso fica no pé até ser fechado, e o app só fecha quando a pessoa clica em
// "Reabrir e atualizar" (perguntando antes do projeto não salvo).
void MainComponent::startUpdateCheck()
{
    juce::Component::SafePointer<MainComponent> safe (this);

    // a instalação da partida (--instalar-atualizacao) não deu certo: conta o porquê
    if (auto& notice = update::startupNotice(); notice.isNotEmpty())
    {
        statusBar.showError (notice);
        notice.clear();
    }

    // depois das caixas da partida e do carregamento do piano
    juce::Timer::callAfterDelay (8000, [safe] { if (safe != nullptr) safe->checkForUpdate (false); });
}

void MainComponent::checkForUpdate (bool userAsked)
{
   #if ! JUCE_WINDOWS
    // A release traz o pacote do Windows e a troca é de arquivos ao lado do exe: no Mac, a atualização é baixar o zip novo.
    if (userAsked)
        showStatus ("No Mac, a atualização é manual: baixe o zip novo do app."_t, false);

    return;
   #endif

    if (updater == nullptr)
        updater = std::make_unique<update::Checker> (juce::File::getSpecialLocation (juce::File::currentExecutableFile).getParentDirectory(),
                                                     [] { return update::githubSource(); });

    if (updater->isBusy())
    {
        if (userAsked)
            showStatus ("A atualização já está sendo conferida ou baixada."_t, false);

        return;
    }

    if (userAsked)
        showStatus ("Procurando atualização..."_t, false);

    juce::Component::SafePointer<MainComponent> safe (this);
    updater->check ([safe, userAsked] (const update::Checker::Found& found)
    {
        if (safe == nullptr)
            return;

        if (found.available)
            safe->offerUpdate (found.plan);
        else if (userAsked)
            safe->showStatus (found.message, ! found.ok);
        // na partida, sem rede ou numa cópia de desenvolvimento, fica quieto
    });
}

void MainComponent::offerUpdate (const update::Plan& plan)
{
    juce::Component::SafePointer<MainComponent> safe (this);

    // um erro ou orientação no pé tem a vez: o aviso da versão nova espera um minuto
    if (statusBar.hasPill())
    {
        juce::Timer::callAfterDelay (60000, [safe, plan] { if (safe != nullptr) safe->offerUpdate (plan); });
        return;
    }

    // pasta sem permissão (Arquivos de Programas): avisa da versão nova e diz o caminho, sem um botão que falharia
    if (plan.blocked.isNotEmpty())
    {
        statusBar.showNote ("Versão nova da WHYNOT LAB: "_t + plan.remote.version + ". Não dá para atualizar sozinho: "_t + plan.blocked);
        return;
    }

    const auto megabytes = juce::String (juce::jmax (0.1, (double) plan.bytes / (1024.0 * 1024.0)), 1) + " MB";
    statusBar.showNote ("Versão nova da WHYNOT LAB: "_t + plan.remote.version + " (" + megabytes + " para baixar). Os seus projetos não mudam."_t,
                        "Atualizar", [safe, plan] { if (safe != nullptr) safe->downloadUpdate (plan); });
}

void MainComponent::downloadUpdate (update::Plan plan)
{
    if (updater == nullptr || updater->isBusy())
        return;

    juce::Component::SafePointer<MainComponent> safe (this);
    const auto version = plan.remote.version;
    statusBar.showNote ("Baixando a "_t + version + "... pode continuar produzindo.");

    updater->download (plan,
                       [safe, version] (float done)
                       {
                           if (safe != nullptr)
                               safe->statusBar.showNote ("Baixando a "_t + version + ": " + juce::String (juce::roundToInt (done * 100.0f))
                                                         + "%... pode continuar produzindo.");
                       },
                       [safe, plan] (juce::Result r)
                       {
                           if (safe == nullptr)
                               return;

                           if (r.failed())
                               safe->statusBar.showError ("A atualização não foi baixada ("_t + r.getErrorMessage() + "). A versão de agora continua."_t,
                                                          "Tentar de novo", [safe, plan] { if (safe != nullptr) safe->downloadUpdate (plan); });
                           else
                               safe->statusBar.showNote ("A "_t + plan.remote.version + " está baixada e conferida. Reabra o app quando quiser."_t,
                                                         "Reabrir e atualizar", [safe, plan] { if (safe != nullptr) safe->installUpdate (plan); });
                       });
}

void MainComponent::installUpdate (const update::Plan&)
{
    if (app.isExportingInBackground())
    {
        showStatus ("Espere a exportação terminar para reabrir o app."_t, true);
        return;
    }

    if (auto* w = findParentComponentOfClass<MainWindow>(); w != nullptr && ! w->confirmDiscardChanges())
        return;

    // a troca é na partida do próprio app (Main.cpp, --instalar-atualizacao), com este processo fechado
    if (updater == nullptr || ! updater->restartToInstall())
    {
        showStatus ("Não deu para reabrir o app para atualizar. Feche e abra de novo."_t, true);
        return;
    }

    juce::JUCEApplication::quit();
}

void MainComponent::askHeadphones()
{
    // O primeiro botão devolve 1 (Enter); o segundo e o Esc devolvem 0, e o Esc fica no lado seguro (nas caixas).
    juce::Component::SafePointer<MainComponent> safe (this);
    juce::AlertWindow::showAsync (juce::MessageBoxOptions()
                                      .withIconType (juce::MessageBoxIconType::QuestionIcon)
                                      .withTitle ("Está de fone?"_t)
                                      .withMessage ("A trilha armada toca a sua voz de volta, com os efeitos dela: de fone, isso ajuda a cantar "
                                                    "no tempo. Nas caixas do computador, a voz volta pelo alto-falante e vira microfonia, então "
                                                    "a escuta fica desligada. Dá para mudar no botão direito do armar da trilha."_t)
                                      .withButton ("Sim, estou de fone"_t)
                                      .withButton ("Não, estou nas caixas"_t)
                                      .withAssociatedComponent (this),
                                  [safe] (int result)
                                  {
                                      if (safe != nullptr)
                                          safe->app.run ("record.setHeadphones", args ({ { "answer", result == 1 ? "yes" : "no" } }));
                                  });
}

void MainComponent::saveNewVersion()
{
    // como o FL: projeto nunca salvo pergunta onde salvar; senão grava "Nome_2" ao lado
    if (app.getModel().file == juce::File())
    {
        saveProject (true);
        return;
    }

    const auto result = app.run ("project.saveNewVersion");
    showStatus (result.ok ? "Versão nova salva: "_t + juce::File (result.value["path"].toString()).getFileName() : result.error, ! result.ok);
}

void MainComponent::checkMix()
{
    // renderiza a música (a playlist no modo SONG, o padrão no PAT) e mostra o que está bom e o que fazer
    showStatus ("Checando a mix: renderizando a música..."_t, false);
    const auto result = app.run ("project.checkMix");

    if (! result.ok)
    {
        showStatus (result.error, true);
        return;
    }

    showStatus ("Mix checada."_t, false);
    juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, "Checar a mix"_t, result.value["report"].toString(), "Ok", this);
}

void MainComponent::cleanupProject()
{
    const auto preview = app.run ("project.cleanup", [] { auto o = new juce::DynamicObject(); o->setProperty ("dryRun", true); return juce::var (o); }());

    if (! preview.ok || (int) preview.value["total"] == 0)
    {
        showStatus (preview.ok ? "O projeto já está limpo: tudo é usado."_t : preview.error, ! preview.ok);
        return;
    }

    auto names = [&preview] (const char* key, const juce::String& title)
    {
        const auto* list = preview.value[key].getArray();

        if (list == nullptr || list->isEmpty())
            return juce::String();

        juce::StringArray n;

        for (auto& v : *list)
            n.add (v["name"].toString());

        return title + " (" + juce::String (list->size()) + "): " + n.joinIntoString (", ") + "\n";
    };

    const auto text = "Sai do projeto o que não toca nem é usado:\n\n"_t + names ("channels", "Canais")
                      + names ("patterns", "Padrões vazios"_t) + names ("mixerTracks", "Trilhas de mixer sem entrada"_t)
                      + "\nCtrl+Z volta tudo de uma vez."_t;
    juce::Component::SafePointer<MainComponent> safe (this);

    app.cancelOpening ("A abertura foi cancelada: abra de novo."_t);   // a resposta desta caixa vale para o projeto de agora
    juce::AlertWindow::showOkCancelBox (juce::MessageBoxIconType::NoIcon, "Limpar o projeto", text, "Limpar", "Cancelar", this,
                                        juce::ModalCallbackFunction::create ([safe] (int choice)
                                        {
                                            if (safe == nullptr)
                                                return;

                                            safe->grabKeyboardFocus();

                                            if (choice != 1)
                                                return;

                                            const auto result = safe->app.run ("project.cleanup");
                                            safe->showStatus (result.ok ? "Projeto limpo: "_t + juce::String ((int) result.value["total"]) + " itens saíram (Ctrl+Z volta)."_t
                                                                        : result.error, ! result.ok);
                                        }));
}

void MainComponent::showExport (ExportDialog::Format format)
{
    ExportDialog::show (app, format, this, [safe = juce::Component::SafePointer<MainComponent> (this)] (const juce::String& m, bool e)
    {
        if (safe != nullptr)
            safe->showStatus (m, e);
    });
}

void MainComponent::offerRecovery()
{
    const auto recovery = app.takeRecovery();

    // relatório de travamento novo (item 7): avisa primeiro, numa janela; nada é enviado, quem manda é a pessoa
    if (recovery.crashReport != juce::File())
    {
        auto later = recovery;
        later.crashReport = juce::File();   // a recuperação do autosave vem depois, com o mesmo Recovery
        juce::Component::SafePointer<MainComponent> safe (this);

        whynot::log ("Ao abrir, aviso de queda: sessão anterior "_t + recovery.crash);   // a prova de queda lê o que a pessoa viu
        juce::AlertWindow::showOkCancelBox (juce::MessageBoxIconType::WarningIcon, "A WHYNOT LAB fechou sozinha da última vez"_t,
                                            "A sessão anterior "_t + recovery.crash + ".\n\nFicou um relatório (um .txt e um .dmp) na pasta "_t
                                              + recovery.crashReport.getParentDirectory().getFullPathName()
                                              + ". Ele não é enviado para lugar nenhum: se quiser ajudar, mande os dois arquivos ao suporte."_t,
                                            "Abrir a pasta", "Fechar", this,
                                            juce::ModalCallbackFunction::create ([safe, later, report = recovery.crashReport] (int choice)
                                            {
                                                if (choice == 1)
                                                    report.revealToUser();

                                                if (safe != nullptr)
                                                {
                                                    safe->grabKeyboardFocus();
                                                    safe->offerAutosave (later);
                                                }
                                            }));
        return;
    }

    offerAutosave (recovery);
}

void MainComponent::offerAutosave (const Session::Recovery& recovery)
{
    if (recovery.empty())
        return;

    const auto when = [] (juce::Time t) { return t.formatted ("%d/%m %H:%M"); };
    const bool hasAutosave = recovery.autosave != juce::File();
    juce::StringArray parts;

    if (hasAutosave)
    {
        const auto name = recovery.original != juce::File() ? recovery.original.getFileNameWithoutExtension() : "Sem título"_t;
        parts.add ("A WHYNOT LAB fechou sem salvar na última vez. Há um autosave de \""_t + name + "\" de " + when (recovery.when) + ".");
    }
    else
    {
        parts.add ("A WHYNOT LAB fechou no meio de um salvar na última vez."_t);
    }

    // (25/12, a prova de queda) o salvar que a queda cortou: só aparece se for verdade (Session)
    if (const auto& f = recovery.unfinishedSave; f != juce::File())
        parts.add (recovery.unfinishedSaveExisted
                     ? "O último salvar de \""_t + f.getFileNameWithoutExtension() + "\" não terminou; o arquivo está como em "_t
                         + when (recovery.unfinishedSaveAsOf) + "."
                     : "O primeiro salvar de \""_t + f.getFileNameWithoutExtension() + "\" não terminou; o arquivo não chegou a ser criado ("_t
                         + f.getFullPathName() + ").");

    if (hasAutosave)
        parts.add ("Abrir o autosave agora? Se escolher \"Agora não\", ele continua guardado: abra depois em Arquivo > Abrir um autosave."_t);

    const auto text = parts.joinIntoString ("\n\n");
    juce::Component::SafePointer<MainComponent> safe (this);
    whynot::log ("Ao abrir, ofereci recuperar: "_t + recovery.autosave.getFullPathName() + " | "_t + text.replace ("\n", " "));

    // sem autosave, a mesma janela só avisa (nada a abrir)
    if (! hasAutosave)
    {
        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::NoIcon, "Recuperar projeto", text, "OK", this,
                                                juce::ModalCallbackFunction::create ([safe] (int)
                                                {
                                                    if (safe != nullptr)
                                                        safe->grabKeyboardFocus();
                                                }));
        return;
    }

    juce::AlertWindow::showOkCancelBox (juce::MessageBoxIconType::NoIcon, "Recuperar projeto", text,
                                        "Abrir o autosave", "Agora não"_t, this,
                                        juce::ModalCallbackFunction::create ([safe, recovery] (int choice)
                                        {
                                            if (safe == nullptr)
                                                return;

                                            safe->grabKeyboardFocus();   // o aviso fechou: os atalhos voltam para cá

                                            if (choice != 1)
                                                return;

                                            const auto result = safe->app.recoverProject (recovery);
                                            safe->showStatus (result.wasOk() ? "Autosave aberto. Salve (Ctrl+S) para ele voltar a ser o projeto."_t
                                                                             : result.getErrorMessage(),
                                                              result.failed());
                                        }));
}

void MainComponent::newProject()
{
    if (auto* w = findParentComponentOfClass<MainWindow>(); w != nullptr && ! w->confirmDiscardChanges())
        return;

    runCommand ("project.new");
    const auto chosen = templates::defaultName();
    showStatus (chosen.isEmpty() ? "Projeto novo com o kit WHYNOT"_t : "Projeto novo a partir do template \""_t + chosen + "\"", false);
}

juce::PopupMenu MainComponent::templateMenu()
{
    // os de fábrica primeiro, depois os seus (templates::list); o do "novo projeto" vem marcado
    juce::PopupMenu menu;
    bool userSection = false;

    for (auto& t : templates::list())
    {
        if (! t.factory && ! userSection)
        {
            menu.addSectionHeader ("Seus templates"_t);
            userSection = true;
        }

        juce::PopupMenu::Item item (t.name + (t.isDefault ? " (padrão)"_t : juce::String()));
        item.setAction ([this, name = t.name] { newFromTemplate (name); });
        menu.addItem (item);
    }

    return menu;
}

void MainComponent::showBeginnerTips()
{
    juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, "Dicas para começar"_t, tips::beginnerTipsText(), "Ok", this);
}

void MainComponent::startTourIfFirstRun()
{
    if (! settings->getBoolValue ("tourDone", false))
        startTour();
}

void MainComponent::startTour()
{
    // a área de cada passo, lida na hora (as telas mudam de lugar e de tamanho); escondida = cartão no meio
    auto areaOf = [this] (juce::Component& c)
    {
        return std::function<juce::Rectangle<int>()> ([this, &c]
        {
            return c.isShowing() ? getLocalArea (c.getParentComponent(), c.getBounds()) : juce::Rectangle<int>();
        });
    };

    tour.setBounds (getLocalBounds());
    tour.start ({
        { "Tocar e parar"_t, "Espaço toca e para. PAT toca só o padrão; SONG toca a playlist, o arranjo da música. O BPM e o tom ficam aqui em cima."_t, areaOf (transport) },
        { "As telas"_t, "O trilho troca de tela: playlist, channel rack, piano roll, mixer e as bibliotecas de sons e de plugins."_t, areaOf (rail) },
        { "A batida"_t, "No channel rack, cada quadradinho é uma batida: clique para ligar. Duplo clique no canal abre o piano roll."_t, areaOf (rackViewport) },
        { "O arranjo"_t, "Na playlist, os padrões viram blocos na linha do tempo. Arraste para montar a música e aperte SONG para ouvir."_t, areaOf (playlist) },
        { "Comece aqui"_t, "O cartão \"Comece aqui\" faz o primeiro beat em 3 passos. Ctrl+Z desfaz quase tudo. Ajuda > Tour rápido mostra isto de novo."_t,
          areaOf (welcome) } });
    tour.grabKeyboardFocus();
}

void MainComponent::showWelcomeCard()
{
    settings->setValue ("welcomeHidden", false);
    welcomeAsked = true;   // pedido no menu: fica mesmo com um projeto do disco aberto, até fechar no ×
    welcome.setCollapsed (false);
    welcome.setVisible (true);
    resized();
}

void MainComponent::openExample (const juce::String& id)
{
    if (auto* w = findParentComponentOfClass<MainWindow>(); w != nullptr && ! w->confirmDiscardChanges())
        return;

    const auto r = examples::open (app.getCommands(), app.getModel(), id);
    showStatus (r.wasOk() ? "Exemplo aberto: aperte espaço para tocar. Mexa à vontade, o Ctrl+Z volta."_t : r.getErrorMessage(), r.failed());
}

void MainComponent::newFromTemplate (const juce::String& name)
{
    if (auto* w = findParentComponentOfClass<MainWindow>(); w != nullptr && ! w->confirmDiscardChanges())
        return;

    const auto r = app.run ("template.new", args ({ { "name", name } }));
    showStatus (r.ok ? "Projeto novo a partir do template \""_t + name + "\"" : r.error, ! r.ok);
}

void MainComponent::saveTemplateDialog()
{
    app.cancelOpening ("A abertura foi cancelada: abra de novo."_t);   // a resposta desta caixa vale para o projeto de agora
    // O nome e o que vai junto: tudo (as notas, os blocos e a automação também, um esqueleto de arranjo) ou só a
    // estrutura (canais, mixer, BPM, tom e raias). O diálogo fica no membro até fechar.
    templateDialog = std::make_unique<juce::AlertWindow> ("Salvar como template"_t,
        "O template guarda o projeto aberto como ponto de partida: canais, samples, plugins, mixer, BPM e tom. "
        "\"Novo a partir de template\" abre uma cópia dele, sem mexer no template."_t,
        juce::MessageBoxIconType::NoIcon, this);
    templateDialog->addTextEditor ("name", app.getModel().get().name, "Nome do template"_t);
    templateDialog->addButton ("Salvar tudo"_t, 1, juce::KeyPress (juce::KeyPress::returnKey));
    templateDialog->addButton ("Só a estrutura"_t, 2);
    templateDialog->addButton ("Cancelar", 0, juce::KeyPress (juce::KeyPress::escapeKey));

    juce::Component::SafePointer<MainComponent> safe (this);
    templateDialog->enterModalState (true, juce::ModalCallbackFunction::create ([safe] (int choice)
    {
        if (safe == nullptr)
            return;

        const auto name = safe->templateDialog != nullptr ? safe->templateDialog->getTextEditorContents ("name").trim() : juce::String();
        juce::MessageManager::callAsync ([safe] { if (safe != nullptr) safe->templateDialog.reset(); });   // fora do aviso dele
        safe->grabKeyboardFocus();

        if (choice == 0)
            return;

        const auto r = safe->app.run ("template.save", args ({ { "name", name }, { "clearNotes", choice == 2 } }));
        safe->showStatus (r.ok ? "Template \""_t + r.value["name"].toString() + "\" salvo. Arquivo > Novo a partir de template abre uma cópia."_t
                               : r.error, ! r.ok);
    }), false);
}

void MainComponent::openProject()
{
    if (auto* w = findParentComponentOfClass<MainWindow>(); w != nullptr && ! w->confirmDiscardChanges())
        return;

    chooser = std::make_unique<juce::FileChooser> ("Abrir projeto", app.getDefaultProjectsFolder(), "*.wnl");
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                          [this] (const juce::FileChooser& fc)
                          {
                              const auto file = fc.getResult();

                              if (file == juce::File())
                                  return;

                              openInBackground (file, false);
                          });
}

void MainComponent::openInBackground (const juce::File& file, bool showWork)
{
    // (fluidez N5, 24/12) a leitura vai para a fila do disco e a tela segue viva; a troca chega no done
    showStatus ("Abrindo "_t + file.getFileName() + "...", false);
    juce::Component::SafePointer<MainComponent> safe (this);

    app.openProjectInBackground (file, [safe, file, showWork] (const juce::Result& r)
    {
        if (safe == nullptr)
            return;

        safe->showStatus (r.wasOk() ? "Aberto: " + file.getFileName() : r.getErrorMessage(), r.failed());

        // aberto para trabalhar: sai da lista para a música (ou o rack, se ainda não há arranjo)
        if (r.wasOk() && showWork)
            safe->showView (safe->app.getModel().get().playlistItems.empty() ? View::channelRack : View::playlist);
    });
}

void MainComponent::openAutosave()
{
    // a recuperação depois de uma queda só aparece uma vez; por aqui o autosave fica sempre à mão (revisão de iniciante, 22/10)
    if (auto* w = findParentComponentOfClass<MainWindow>(); w != nullptr && ! w->confirmDiscardChanges())
        return;

    chooser = std::make_unique<juce::FileChooser> ("Abrir um autosave", app.autosaveBrowseFolder(), "*.wnl");
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                          [this] (const juce::FileChooser& fc)
                          {
                              const auto file = fc.getResult();

                              if (file == juce::File())
                                  return;

                              const auto result = app.openAutosave (file);
                              showStatus (result.wasOk() ? "Autosave aberto. Salve (Ctrl+S) para guardar no projeto."_t : result.getErrorMessage(),
                                          result.failed());
                          });
}

void MainComponent::openProjectFile (const juce::File& file)
{
    if (auto* w = findParentComponentOfClass<MainWindow>(); w != nullptr && ! w->confirmDiscardChanges())
        return;

    openInBackground (file, true);
}

bool MainComponent::saveProject (bool asNew)
{
    app.capturePluginStates();   // o estado dos plugins abertos entra no projeto antes de salvar

    if (! asNew && app.getModel().file != juce::File())
    {
        // (avisos-tela) projeto de uma versão mais nova: pergunta antes do primeiro salvar por cima. Quem chamou
        // (o "salvar antes de fechar?") recebe false e não segue: a resposta desta caixa é que salva.
        if (const auto question = app.newerAppSaveQuestion(); question.isNotEmpty())
        {
            askNewerAppSave (question, {});
            return false;
        }

        // (fluidez N3, 23/12) a gravação vai para a fila fora da tela; o "Salvo" ou o erro chegam pelo notice
        const auto started = app.saveProjectInBackground();
        showStatus (started.wasOk() ? "Salvando..."_t : started.getErrorMessage(), started.failed());
        return started.wasOk();
    }

    // Cada projeto ganha uma pasta própria com o mesmo nome (samples e renders ficam juntos).
    const auto folder = app.getDefaultProjectsFolder();
    folder.createDirectory();

    // um abrir em andamento trocaria o projeto com o seletor aberto, e o nome escolhido para este receberia o outro
    app.cancelOpening ("A abertura foi cancelada: abra de novo."_t);
    chooser = std::make_unique<juce::FileChooser> ("Salvar projeto", folder.getChildFile ("Meu beat.wnl"), "*.wnl");
    chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles
                              | juce::FileBrowserComponent::warnAboutOverwriting,
                          [this] (const juce::FileChooser& fc)
                          {
                              auto file = fc.getResult();

                              if (file == juce::File())
                                  return;

                              // se a pasta escolhida não tem o nome do projeto, cria uma
                              if (file.getParentDirectory().getFileName() != file.getFileNameWithoutExtension())
                                  file = file.getParentDirectory().getChildFile (file.getFileNameWithoutExtension()).getChildFile (file.getFileName());

                              // (avisos-tela) "Salvar como" em cima do próprio arquivo da versão mais nova também pergunta
                              if (const auto question = app.newerAppSaveQuestion (file); question.isNotEmpty())
                              {
                                  askNewerAppSave (question, file);
                                  return;
                              }

                              const auto save = [this, file]
                              {
                                  const auto result = app.run ("project.save", args ({ { "path", file.withFileExtension ("wnl").getFullPathName() } }));
                                  showStatus (result.ok ? "Salvo em " + file.getParentDirectory().getFullPathName() : result.error, ! result.ok);
                              };

                              // A pasta do projeto mudou o caminho depois do aviso do seletor: um projeto com o mesmo nome
                              // já lá dentro seria sobrescrito sem pergunta.
                              if (file != fc.getResult() && file.withFileExtension ("wnl").existsAsFile())
                              {
                                  juce::Component::SafePointer<MainComponent> safe (this);
                                  juce::AlertWindow::showOkCancelBox (juce::MessageBoxIconType::NoIcon, "Projeto já existe"_t,
                                                                      "Já existe um projeto em "_t + file.withFileExtension ("wnl").getFullPathName()
                                                                          + ". Salvar por cima dele?",
                                                                      "Salvar por cima", "Cancelar", this,
                                                                      juce::ModalCallbackFunction::create ([safe, save] (int choice)
                                                                      {
                                                                          if (safe == nullptr)
                                                                              return;

                                                                          safe->grabKeyboardFocus();

                                                                          if (choice == 1)
                                                                              save();
                                                                          else
                                                                              safe->showStatus ("Não salvou."_t, false);
                                                                      }));
                                  return;
                              }

                              save();
                          });
    return false;
}

void MainComponent::offerRecoveredTake()
{
    // Um take por caixa; o próximo vem pelo timer quando esta fechar. O texto e a ação são da AppController
    // (o autoteste lê e chama os mesmos). O primeiro botão devolve 1; o segundo e o Esc, 0 (fica na pasta).
    const auto take = app.recoveredTakes.front();
    app.recoveredTakes.erase (app.recoveredTakes.begin());
    juce::Component::SafePointer<MainComponent> safe (this);

    juce::AlertWindow::showOkCancelBox (juce::MessageBoxIconType::NoIcon, "Gravação recuperada"_t, app.recoveredTakeQuestion (take),
                                        "Pôr na playlist"_t, "Deixar na pasta", this,
                                        juce::ModalCallbackFunction::create ([safe, take] (int choice)
                                        {
                                            if (safe == nullptr)
                                                return;

                                            safe->grabKeyboardFocus();   // o aviso fechou: os atalhos voltam para cá

                                            if (choice != 1)
                                            {
                                                safe->statusBar.showNote (safe->app.recoveredTakeLeftText (take), "Abrir a pasta"_t,
                                                                          [take] { take.file.revealToUser(); });
                                                return;
                                            }

                                            const auto result = safe->app.placeRecoveredTake (take);

                                            if (! result.ok)
                                            {
                                                safe->showStatus (result.error, true);
                                                return;
                                            }

                                            safe->showView (View::playlist);
                                            safe->showStatus (safe->app.recoveredTakePlacedText (take), false);
                                        }));
}

void MainComponent::askNewerAppSave (const juce::String& question, const juce::File& target)
{
    app.cancelOpening ("A abertura foi cancelada: abra de novo."_t);   // a resposta desta caixa vale para o projeto de agora
    // A mesma caixa da recuperação: o primeiro botão devolve 1; o segundo e o Esc, 0 (não salva).
    juce::Component::SafePointer<MainComponent> safe (this);

    juce::AlertWindow::showOkCancelBox (juce::MessageBoxIconType::NoIcon, "Projeto de uma versão mais nova"_t, question,
                                        "Salvar por cima", "Cancelar", this,
                                        juce::ModalCallbackFunction::create ([safe, target] (int choice)
                                        {
                                            if (safe == nullptr)
                                                return;

                                            safe->grabKeyboardFocus();   // o aviso fechou: os atalhos voltam para cá

                                            if (choice != 1)
                                            {
                                                safe->showStatus ("Não salvou. Para guardar sem mexer no original: Arquivo > Salvar nova versão."_t, false);
                                                return;
                                            }

                                            // o app guarda o original em history/ e conta onde (takeProjectNotices, no pé)
                                            const auto result = target == juce::File()
                                                                    ? safe->app.run ("project.save")
                                                                    : safe->app.run ("project.save", args ({ { "path", target.withFileExtension ("wnl").getFullPathName() } }));
                                            safe->showStatus (result.ok ? "Salvo" : result.error, ! result.ok);
                                        }));
}

void MainComponent::showAudioSettings()
{
    juce::Component::SafePointer<MainComponent> safe (this);
    DeviceSettings::show (app, this,
                          [safe] { return safe != nullptr && safe->typingKeyboard; },
                          [safe] (bool on) { if (safe != nullptr) safe->setTypingKeyboard (on); });
}

} // namespace whynot
