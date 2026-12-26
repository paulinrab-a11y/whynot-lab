#include "MainWindow.h"
#include "MainComponent.h"
#include "fx/FxEditor.h"
#include "synth/SynthEditor.h"
#include "../app/AppController.h"

namespace whynot
{

MainWindow::MainWindow (AppController& a)
    : juce::DocumentWindow ("WHYNOT LAB", juce::Colours::black, juce::DocumentWindow::allButtons),
      app (a)
{
    setUsingNativeTitleBar (true);
    setIcon (theme::iconImage (256));
    content = new MainComponent (app);
    setContentOwned (content, true);
    setResizable (true, true);
    setResizeLimits (960, 600, 10000, 10000);

    // Cabe na área útil do monitor (notebook 1366x768 ou monitor grande de estúdio).
    const auto* display = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay();
    const auto area = display != nullptr ? display->userBounds.toNearestInt() : juce::Rectangle<int> (0, 0, 1440, 900);
    centreWithSize (juce::jmin (1600, area.getWidth() - 40), juce::jmin (1000, area.getHeight() - 40));

    if (area.getWidth() < 1500 || area.getHeight() < 900)
        setFullScreen (true);   // em tela pequena, maximiza (o Windows mantém a barra de título)

    setVisible (true);
    content->startTourIfFirstRun();   // (22/12) só com a janela na tela: a captura sem janela não mostra o tour
}

MainWindow::~MainWindow() = default;

void MainWindow::closeButtonPressed()
{
    juce::JUCEApplication::getInstance()->systemRequestedQuit();
}

/** (fluidez N3, 23/12) Espera o salvar que está na fila (pendrive ou nuvem lenta). Passados alguns segundos pergunta se
    continua esperando; "Não fechar" devolve false. Nunca segue sem a gravação ter terminado. */
static bool waitForSavesOrAsk (AppController& app, MainComponent& content, juce::Component* parent)
{
    // roda também antes de abrir, novo e template: a espera abaixo não troca o projeto
    app.cancelOpening ("A abertura foi cancelada: abra de novo."_t);

    if (app.isSaving())   // a pausa tem motivo na tela; sem nada na fila, fechar segue na hora
    {
        app.notice (app.isOnlyOpening() ? "Cancelando a abertura..."_t : "Salvando..."_t);   // o onNotice da tela mostra no pé

        if (auto* peer = content.getPeer())
            peer->performAnyPendingRepaintsNow();
    }

    for (;;)
    {
        const auto deadline = juce::Time::getMillisecondCounter() + 3000;

        while (app.isSaving() && juce::Time::getMillisecondCounter() < deadline)
            juce::Thread::sleep (20);

        if (! app.isSaving())
        {
            app.waitForSaves();   // aplica as voltas aqui mesmo: o asterisco e o erro já valem na volta
            return true;
        }

        const bool onlyReading = app.isOnlyOpening();   // só a leitura do projeto cancelado: nada está sendo gravado

        if (! juce::NativeMessageBox::showOkCancelBox (juce::MessageBoxIconType::WarningIcon,
                                                       onlyReading ? "Ainda lendo"_t : "Ainda salvando"_t,
                                                       onlyReading ? "O projeto cancelado ainda está sendo lido do disco (pendrive ou pasta na nuvem lenta?). OK continua esperando; Cancelar volta sem mexer em nada."_t
                                                                   : "O projeto ainda está sendo gravado no disco (pendrive ou pasta na nuvem lenta?). OK continua esperando; Cancelar volta sem mexer em nada."_t,
                                                       parent, nullptr))
            return false;   // "Não fechar": nada é descartado
    }
}

bool MainWindow::confirmDiscardChanges()
{
    if (! waitForSavesOrAsk (app, *content, this))   // um Ctrl+S de logo antes termina aqui: o asterisco já sai
        return false;

    const bool unsaved = app.hasUnsavedWork();   // um arraste ainda na mão e mexer num plugin também contam

    // (revisão da #253) trocar de projeto ou fechar descarta o consolidar de fundo: a pergunta diz isso
    const auto consolidating = app.isRenderingRange() ? juce::String (" O consolidar em andamento será descartado."_t) : juce::String();

    if (! unsaved)
        return consolidating.isEmpty()
            || juce::NativeMessageBox::showOkCancelBox (juce::MessageBoxIconType::WarningIcon, "Consolidar em andamento"_t,
                                                        consolidating.trimStart(), this, nullptr);

    const int choice = juce::NativeMessageBox::showYesNoCancelBox (juce::MessageBoxIconType::QuestionIcon,
                                                                   "Salvar alterações?"_t,
                                                                   "O projeto tem alterações que ainda não foram salvas."_t + consolidating,
                                                                   this, nullptr);
    if (choice == 0)   // cancelar
        return false;

    if (choice == 1)   // sim: espera gravar; com erro, não fecha (o aviso diz o motivo)
    {
        if (! content->saveProject (false))
            return false;

        return waitForSavesOrAsk (app, *content, this) && ! app.getModel().dirty;
    }

    return true;       // não: descarta
}

bool MainWindow::saveFxScreenshot (const juce::File& file, const juce::String& trackName, int slot)
{
    for (auto& m : app.getModel().get().mixer)
    {
        if (m.name != trackName || slot < 0 || slot >= (int) m.inserts.size())
            continue;

        auto* fx = app.getProjector().fxFor (m.id, m.inserts[(size_t) slot].id);

        if (fx == nullptr)
            return false;

        FxEditor editor (app, *fx);
        auto image = editor.createComponentSnapshot (editor.getLocalBounds(), true, 1.0f);
        file.deleteFile();
        juce::FileOutputStream out (file);
        juce::PNGImageFormat png;
        return out.openedOk() && png.writeImageToStream (image, out);
    }

    return false;
}

bool MainWindow::saveSynthScreenshot (const juce::File& file, const juce::String& channelName, int page, int layer)
{
    for (auto& c : app.getModel().get().channels)
    {
        if (c.name != channelName || ! c.isSynth())
            continue;

        auto* synthPlugin = app.getProjector().synthFor (c.id);

        if (synthPlugin == nullptr)
            return false;

        SynthEditor editor (app, *synthPlugin);
        editor.showPage (page, layer);
        auto image = editor.createComponentSnapshot (editor.getLocalBounds(), true, 1.0f);
        file.deleteFile();
        juce::FileOutputStream out (file);
        juce::PNGImageFormat png;
        return out.openedOk() && png.writeImageToStream (image, out);
    }

    return false;
}

void MainWindow::showView (const juce::String& panel)
{
    if (panel == "playlist")         content->showView (View::playlist);
    else if (panel == "pianoRoll")   content->showView (View::pianoRoll);
    else if (panel == "projects")    content->showView (View::projects);
    else if (panel == "plugins")     { content->showView (View::channelRack); content->setPluginsVisible (true); }
    else if (panel == "sounds")      { content->showView (View::channelRack); content->setSoundsVisible (true); }
    else if (panel.startsWith ("ideias:"))
    {
        // "ideias:<canal>[+plugins|+sons][@LxA]": piano roll do canal com o painel do Ideias, um navegador
        // aberto e a janela num tamanho fixo (ex.: @1366x768, a tela pequena onde a barra precisa caber)
        auto rest = panel.fromFirstOccurrenceOf (":", false, false);

        if (rest.contains ("@"))
        {
            const auto size = rest.fromLastOccurrenceOf ("@", false, false);
            rest = rest.upToLastOccurrenceOf ("@", false, false);
            const int w = size.upToFirstOccurrenceOf ("x", false, true).getIntValue();
            const int h = size.fromFirstOccurrenceOf ("x", false, true).getIntValue();

            if (w >= 640 && h >= 480)
            {
                setResizeLimits (640, 480, 10000, 10000);
                setSize (w, h);
            }
        }

        const bool withPlugins = rest.endsWith ("+plugins"), withSounds = rest.endsWith ("+sons");
        content->showIdeas (withPlugins ? rest.dropLastCharacters (8) : withSounds ? rest.dropLastCharacters (5) : rest);

        if (withPlugins)
            content->setPluginsVisible (true);

        if (withSounds)
            content->setSoundsVisible (true);
    }
    else if (panel.startsWith ("mixer:"))
    {
        // "mixer:<id ou nome da trilha>": channel rack em cima e o mixer com a trilha escolhida no painel de efeitos
        content->showView (View::channelRack);
        content->selectMixerTrack (panel.fromFirstOccurrenceOf (":", false, false));
    }
    else                             content->showView (View::channelRack);
}

bool MainWindow::saveScreenshot (const juce::File& file)
{
    auto image = content->createComponentSnapshot (content->getLocalBounds(), true, 1.0f);
    file.deleteFile();
    juce::FileOutputStream out (file);
    juce::PNGImageFormat png;
    return out.openedOk() && png.writeImageToStream (image, out);
}

} // namespace whynot
