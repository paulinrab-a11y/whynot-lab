#include "PluginWindow.h"
#include "Theme.h"
#include "../common/SettingsFolder.h"

namespace whynot
{

namespace
{
    juce::Array<PluginWindow*> openWindows;   // as abertas, para o plugin.setOnTop ligar em todas

    std::unique_ptr<juce::PropertiesFile> settingsFile()
    {
        // o mesmo arquivo do MainComponent (Theme.cpp lê o "theme" dele assim)
        juce::PropertiesFile::Options options;
        options.applicationName = "WHYNOT LAB";
        options.filenameSuffix = ".settings";
        options.folderName = settingsFolderName();
        options.osxLibrarySubFolder = "Application Support";
        return std::make_unique<juce::PropertiesFile> (options);
    }
}

PluginFrame::PluginFrame (juce::Component& e) : editor (e)
{
    onTop.setTooltip ("Fixar na frente: a janela do plugin fica por cima do app enquanto você mexe nele. "
                      "A escolha vale para as próximas janelas."_t);
    onTop.setClickingTogglesState (true);
    onTop.setNeutralWhenOn (true);
    onTop.setWantsKeyboardFocus (false);
    onTop.onClick = [this] { if (onOnTopChanged) onOnTopChanged (onTop.getToggleState()); };
    addAndMakeVisible (onTop);
    addAndMakeVisible (editor);
    setSize (juce::jmax (editor.getWidth(), 160), editor.getHeight() + barHeight);
}

void PluginFrame::paint (juce::Graphics& g)
{
    g.fillAll (theme::colour::panel);
    g.setColour (theme::colour::line);
    g.fillRect (0, barHeight - 1, getWidth(), 1);
}

void PluginFrame::resized()
{
    const int h = theme::metric::control - 6;
    onTop.setBounds (getWidth() - 6 - onTop.getIdealWidth (h), (barHeight - h) / 2, onTop.getIdealWidth (h), h);
    editor.setTopLeftPosition (0, barHeight);
}

void PluginFrame::childBoundsChanged (juce::Component* child)
{
    if (child == &editor)   // o editor mudou de tamanho: a janela vai junto
        setSize (juce::jmax (editor.getWidth(), 160), editor.getHeight() + barHeight);
}

bool PluginWindow::onTopByDefault()
{
    return settingsFile()->getBoolValue ("pluginOnTop", false);
}

void PluginWindow::setOnTopByDefault (bool on)
{
    auto file = settingsFile();
    file->setValue ("pluginOnTop", on);
    file->saveIfNeeded();
}

int PluginWindow::setOnTopForAll (bool on)
{
    setOnTopByDefault (on);

    for (auto* w : openWindows)
        w->applyOnTop (on);

    return openWindows.size();
}

void PluginWindow::applyOnTop (bool on)
{
    setAlwaysOnTop (on);

    if (frame != nullptr)
        frame->getOnTopButton().setToggleState (on, juce::dontSendNotification);
}

PluginWindow::PluginWindow (te::Plugin& p)
    : juce::DocumentWindow (p.getName(), theme::colour::background, juce::DocumentWindow::closeButton, true),
      plugin (p)
{
    setUsingNativeTitleBar (true);

    if (auto* ext = dynamic_cast<te::ExternalPlugin*> (&plugin))
    {
        if (auto* pi = ext->getAudioPluginInstance())
        {
            editor.reset (pi->createEditorAndMakeActive());

            if (editor == nullptr)   // plugin sem interface: os parâmetros num editor genérico
                editor = std::make_unique<juce::GenericAudioProcessorEditor> (*pi);
        }
    }
    else if (nativeEditorFactory)
    {
        editor = nativeEditorFactory (plugin);
    }

    if (editor != nullptr)
    {
        frame = std::make_unique<PluginFrame> (*editor);
        frame->onOnTopChanged = [this] (bool on) { applyOnTop (on); setOnTopByDefault (on); };
        setContentNonOwned (frame.get(), true);   // a janela acompanha o tamanho do editor (mais a faixa do "Na frente")
        applyOnTop (onTopByDefault());
    }

    openWindows.add (this);

    setResizable (false, false);
    getConstrainer()->setMinimumOnscreenAmounts (0x10000, 50, 30, 50);
    setTopLeftPosition (plugin.windowState->choosePositionForPluginWindow());
    storeBounds = true;
}

PluginWindow::~PluginWindow()
{
    storeBounds = false;
    openWindows.removeFirstMatchingValue (this);
    plugin.edit.flushPluginStateIfNeeded (plugin);

    if (onClosed)
        onClosed (plugin);

    clearContentComponent();
    frame = nullptr;
    editor = nullptr;
}

std::unique_ptr<juce::Component> PluginWindow::create (te::Plugin& plugin)
{
    if (auto* ext = dynamic_cast<te::ExternalPlugin*> (&plugin); ext != nullptr && ext->getAudioPluginInstance() == nullptr)
        return {};

    auto w = std::make_unique<PluginWindow> (plugin);

    if (w->editor == nullptr)
        return {};

    w->setVisible (true);
    w->toFront (true);
    return w;
}

void PluginWindow::closeButtonPressed()
{
    plugin.windowState->closeWindowExplicitly();
}

void PluginWindow::moved()
{
    if (storeBounds)
        plugin.windowState->lastWindowBounds = getBounds();
}

} // namespace whynot
