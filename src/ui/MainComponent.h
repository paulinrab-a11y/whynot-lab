#pragma once

#include <JuceHeader.h>

#include "AiBridgeUi.h"
#include "../app/Session.h"
#include "../common/Text.h"
#include "BeatKeyNotice.h"
#include "ChannelRack.h"
#include "CommandPalette.h"
#include "ExportDialogs.h"
#include "Fluid.h"
#include "MixerView.h"
#include "PianoRoll.h"
#include "PluginBrowser.h"
#include "Playlist.h"
#include "RefreshPlan.h"
#include "SampleBrowser.h"
#include "Theme.h"
#include "TransportBar.h"
#include "StatusBar.h"
#include "WelcomeCard.h"
#include "GuidedTour.h"
#include "ViewRail.h"
#include "../app/Updater.h"
#include "../engine/BeatKey.h"
#include "../library/ProjectsView.h"
#include "../model/ProjectModel.h"

namespace whynot
{

class AppController;

/** A tela principal: trilho das telas à esquerda, transporte em cima e, como cartões sobre o fundo
    preto, o navegador de sons (Alt+F8) ou o de plugins (F8), uma tela por vez (playlist, channel rack,
    piano roll ou projetos) e o mixer; barra de status no pé. É o DragAndDropContainer do que vem dos navegadores.
    Também dispara os atalhos de teclado (KeyMap: preset estilo FL ou WHYNOT, configurável), toca o
    teclado do computador como piano (Ctrl+T) e cuida dos diálogos de arquivo e de exportar.
*/
class MainComponent : public juce::Component,
                      public juce::DragAndDropContainer,
                      private ProjectModel::Listener,
                      private juce::ChangeListener,
                      private juce::Timer
{
public:
    explicit MainComponent (AppController&);
    ~MainComponent() override;

    void paint (juce::Graphics&) override;
    void paintOverChildren (juce::Graphics&) override;
    void resized() override;
    bool keyPressed (const juce::KeyPress&) override;
    bool keyStateChanged (bool isKeyDown) override;
    void mouseDown (const juce::MouseEvent&) override;   // também dos filhos: devolve o foco dos atalhos

    /** Salva no arquivo atual; asNew ou projeto nunca salvo = pergunta onde. Devolve true se salvou. */
    bool saveProject (bool asNew);

    /** Mostra uma das telas de cima (usado também pelo --screenshot). */
    void showView (View);

    /** Escolhe, pelo id ou pelo nome, a trilha cujos efeitos aparecem no painel do mixer. */
    void selectMixerTrack (const juce::String& idOrName);

    /** Piano roll do canal (id ou nome) com o painel do Ideias aberto. */
    void showIdeas (const juce::String& channelIdOrName);

    /** Mostra ou esconde o cartão do navegador de plugins (F8; também pelo --screenshot). */
    void setPluginsVisible (bool);

    /** Mostra ou esconde o cartão do navegador de sons (Alt+F8; também pelo --screenshot). */
    void setSoundsVisible (bool);

    /** Liga ou desliga o teclado do computador como piano (Ctrl+T). */
    void setTypingKeyboard (bool);

    /** A ponte da IA (Fase 4, fatia 4.5), quando o app abriu com --control: o Main.cpp liga o aviso do pé
        ("IA conectada" e "Desligar a IA") e a pergunta da IA nesta tela. Sem isto, o aviso nunca aparece. */
    struct AiHooks
    {
        std::function<bool()> connected, enabled, awaiting;
        std::function<void (bool)> setEnabled;
    };

    void setAiHooks (AiHooks);

    /** Atualização automática (05/12): confere em segundo plano, uns segundos depois de abrir, se há beta nova nas
        Releases do GitHub; achando, deixa um aviso no pé com o botão "Atualizar". Só o Main.cpp chama, com janela. */
    void startUpdateCheck();

    /** Mostra a pergunta da IA (seção 5.5) no alto da tela; `answer` é chamado uma vez (true = Permitir). */
    void askAi (const juce::String& title, const juce::String& commandId, const juce::String& reason,
                const juce::String& details, int seconds, std::function<void (bool)> answer);

    /** Fecha a pergunta sem resposta: passou o tempo, a IA desistiu ou foi desligada. */
    void cancelAiQuestion();

    /** A captura para a IA (fatia 4.6): mostra a tela pedida ("playlist", "channelRack", "pianoRoll", "projects";
        vazio = a atual), grava a tela inteira em PNG com até `maxWidth` de largura e devolve o tamanho da imagem.
        Vazio = não deu (o motivo em `error`). `channel` escolhe antes o canal do piano roll (vazio = o escolhido;
        sem `view`, mostra o piano roll) e volta com o canal que o piano roll mostra. */
    juce::Rectangle<int> capturePng (const juce::String& screenName, juce::String& channel, int maxWidth, const juce::File& png, juce::String& error);

    /** Sem janela (--headless): monta a tela fora da área de trabalho, no tamanho de uma janela comum, só para a
        captura, e desmonta. Não rouba o foco nem aparece na tela. */
    static juce::Rectangle<int> captureOffscreen (AppController&, const juce::String& view, juce::String& channel, int maxWidth,
                                                  const juce::File& png, juce::String& error);

    /** "ASIO / Focusrite USB, 48000 Hz, buffer de 256 amostras" (ou "nenhum aparelho aberto"): log e registro de queda. */
    static juce::String describeAudioDevice (juce::AudioDeviceManager&);

    /** Tela escondida (aba de trás, mixer recolhido) não é atualizada a cada mudança do projeto: fica pendente e
        se atualiza ao aparecer. Isto atualiza já todas as pendentes, à vista ou não: para a captura e para o
        autoteste que for ler o estado de uma tela escondida. Sem pendência, não faz nada. */
    void flushPendingRefresh();

    void updateAiNotice();

    /** Tour da primeira abertura (22/12): 5 cartões, um por parte da tela. A janela chama ao aparecer; só roda se
        ainda não foi visto (ou pulado). Ajuda > Tour rápido roda de novo. */
    void startTourIfFirstRun();
    void startTour();

    /** Os botões da janela "Recuperar projeto" (o número que a AlertWindow devolve; -1 = não tem). */
    struct RecoveryButtons { int open = -1, show = -1; };
    static RecoveryButtons recoveryButtons (const Session::Recovery&);

    /** O que um botão da recuperação faz: "Mostrar na pasta" abre a pasta do parcial (nada é apagado). Devolve true se a
        escolha é abrir o autosave. É a função que a janela chama; o autoteste chama direto, com revealForTest no lugar
        do Explorer. */
    static bool answerRecovery (const Session::Recovery&, int choice);
    static inline std::function<void (const juce::File&)> revealForTest;

private:

    void projectChanged (const ProjectModel&) override;
    void projectChangedMasked (const ProjectModel&, change::Mask) override;
    void changeListenerCallback (juce::ChangeBroadcaster*) override;   // a placa de som mudou, saiu ou voltou
    void timerCallback() override;

    /** Um quadro da tela: agulha (suavizada entre os blocos de áudio), medidores e o visor do transporte. */
    void animateFrame (double dt);

    void refreshAll (change::Mask what = change::all);
    refreshplan::Screens shownScreens() const noexcept;   // as telas à vista agora (pelo estado, não pela janela)
    void refreshScreens (refreshplan::Screens allowed);   // atualiza as pendentes que estão em `allowed`
    void watchAudioDevice();                              // guarda a saída aberta agora como a vigiada
    void updateSplit();
    void updateTitle();
    void showStatus (const juce::String&, bool isError);
    void runCommand (const juce::String& id, const juce::var& params = {});
    void stepPattern (int delta);   // + e - do teclado numérico, como no FL
    void addMarkerAtNeedle();       // Alt+T: marcador na régua da playlist (bloco 1, 22/10)
    void goToEmptyPattern();        // F4: o próximo padrão vazio, ou um novo
    void selectChannel (const juce::String&);
    juce::Component& upperComponent();

    void showFileMenu();
    void showAbout();
    void checkForUpdate (bool userAsked);
    void offerUpdate (const update::Plan&);
    void downloadUpdate (update::Plan);
    void installUpdate (const update::Plan&);
    void askHeadphones();          // "Está de fone?": a escuta "Quando armada" só vale de fone
    void newProject();
    juce::PopupMenu templateMenu();                    // templates (16/11): "Novo a partir de template"
    void newFromTemplate (const juce::String& name);
    void openExample (const juce::String& id);
    void showBeginnerTips();   // Ajuda > Dicas para começar (12/12)
    void showWelcomeCard();    // Ajuda > Mostrar o "Comece aqui": volta o cartão e esquece o "Não mostrar de novo"   // Arquivo > Abrir exemplo: um beat de trap ou de funk que já toca (12/12)
    void saveTemplateDialog();
    void openProject();
    void openAutosave();
    void importMidi();             // Arquivo > Importar MIDI: no piano roll do canal escolhido
    void openProjectFile (const juce::File&);   // da tela Projetos: pergunta se salva o atual
    void openInBackground (const juce::File&, bool showWork);   // abrir fora da tela (N5): "Abrindo..." e a troca no fim
    void saveNewVersion();
    void checkMix();               // Arquivo > Checar a mix: volume contra -14 LUFS e mono, em palavras (12/12)
    void cleanupProject();         // Arquivo > Limpar o projeto: mostra o que sai e pede ok (07/12)
    void showExport (ExportDialog::Format);
    void showAudioSettings();
    void togglePanel (const juce::String&);
    void setUiScale (float);
    void buildActions();
    void offerRecovery();
    void offerAutosave (const Session::Recovery&);
    void askNewerAppSave (const juce::String& question, const juce::File& target);   // (avisos-tela) File() = o arquivo atual
    void offerRecoveredTake();     // (avisos-tela) o próximo take que uma queda deixou sem guardar: "Pôr na playlist"?
    void releaseTypedNotes();
    juce::String typingRangeText() const;

    // tom do beat (21/10, noite): o aviso no pé quando o tom do beat é outro que o do projeto
    const BeatKeyAnalyzer::Result* mainBeatKey (std::shared_ptr<const BeatKeyAnalyzer::Result>& keep) const;
    void updateBeatNotice();
    void beatKeyAnalysed();
    void useBeatKey();
    void layoutBeatNotice();

    AppController& app;
    theme::LookAndFeel lookAndFeel;
    /** As dicas com o atalho do sistema ("Cmd+Z" no Mac). */
    struct Tooltips : juce::TooltipWindow
    {
        using juce::TooltipWindow::TooltipWindow;
        juce::String getTipFor (juce::Component& c) override   { return keysForThisSystem (juce::TooltipWindow::getTipFor (c)); }
    };

    Tooltips tooltips { this, 600 };

    TransportBar transport;
    ViewRail rail;
    PluginBrowser browser;
    SampleBrowser sounds;
    Playlist playlist;
    ChannelRack rack;
    juce::Viewport rackViewport;
    PianoRoll pianoRoll;
    ProjectsView projects;
    MixerView mixer;
    juce::StretchableLayoutManager layout;
    juce::StretchableLayoutResizerBar divider { &layout, 1, false };

    View view = View::channelRack;
    bool showUpper = true, showMixer = true, showBrowser = false, showSounds = false;
    bool firstPaintDone = false;   // (fluidez, 25/12) a primeira fecha a medida do tempo de abrir
    bool mixerAutoHidden = false;   // escondido para dar espaço ao piano roll/playlist em tela baixa
    int lastRackHeight = -1;
    juce::String selectedChannel;
    StatusBar statusBar;           // o pé: mensagem, erro que fica até fechar, teclado-piano e escala (Design)
    WelcomeCard welcome;           // "Comece aqui": só num projeto novo, até fechar (Design)
    GuidedTour tour;               // (22/12) por cima de tudo, só quando roda
    bool welcomeAsked = false;     // aberto pelo Ajuda: não some ao abrir um projeto do disco (12/12)
    CommandPalette palette { app }; // a busca de ações (ação view.commandPalette do KeyMap), por cima das telas
    bool wasPlaying = false;       // para avisar "sem saída de som" quando o play começa
    refreshplan::Screens pendingScreens = 0;   // telas escondidas que esperam o refresh (ui-atualizacao, 10/11)

    // a placa de som vigiada: a última saída que esteve aberta. Se ela some, o pé avisa na hora; se volta, reabre nela
    juce::String watchedDeviceType, watchedOutput;
    juce::AudioDeviceManager::AudioDeviceSetup watchedSetup;
    bool deviceLost = false;
    int recordMessageSerial = 0;   // a última mensagem da gravação que já foi para o pé
    juce::String stemsProgress;    // separação de stems (06/12): o texto de progresso que está no pé
    int headphoneQuestionSeen = 0; // a última vez que a escuta perguntou "Está de fone?" (fatia 8)
    std::vector<std::pair<juce::String, bool>> pendingNotices;   // (avisos-tela) avisos do .wnl à espera do pé (texto, é aviso)
    bool startupOffersDone = false;   // (avisos-tela) as caixas da partida (autosave, queda) já foram mostradas
    float uiScale = 1.0f;

    std::map<juce::String, std::function<void()>> actions;   // id do KeyMap → o que a tecla faz
    bool typingKeyboard = false;
    bool focusedOnce = false;                                 // a janela recebe o foco dos atalhos ao aparecer
    std::map<int, int> typedNotes;                            // tecla apertada → nota tocando
    int typingOctave = 0;                                     // -3 a +3 oitavas sobre o mapa (Z = C3, Q = C4)
    int typingVelocity = 100;                                 // força das notas do teclado-piano
    std::unique_ptr<juce::FileChooser> chooser;
    std::unique_ptr<juce::AlertWindow> templateDialog;   // "Salvar como template", aberto até fechar
    std::unique_ptr<juce::PropertiesFile> settings;
    std::unique_ptr<update::Checker> updater;   // (atualização) conferir e baixar em segundo plano
    BeatKeyNotice beatNotice;
    juce::String beatNoticeId, dismissedBeatKey;   // arquivo, versão e tom do aviso; o "Agora não" vale para ele

    // a IA (Fase 4): o aviso no pé e a pergunta que espera o seu ok
    AiHooks aiHooks;
    AiStatusNotice aiNotice;
    std::unique_ptr<AiConfirmCard> aiCard, retiredAiCard;   // o fechado sai no próximo (pode fechar dentro do clique dele)

    // Fluidez (21/10): a agulha e os medidores andam no VBlank da tela, não no Timer de 30 Hz. O relógio
    // é o último membro: sai primeiro, antes das telas que ele anima.
    fluid::PlayheadSmoother playheadSmoother;
    fluid::HeardClock heardClock;   // a agulha na posição que se ouve (leva 46)
    fluid::FrameClock frames { *this, [this] (double, double dt) { animateFrame (dt); } };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MainComponent)
};

} // namespace whynot
