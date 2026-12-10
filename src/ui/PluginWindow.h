#pragma once

#include <JuceHeader.h>
#include "Controls.h"

namespace whynot
{

namespace te = tracktion;

/** O conteúdo da janela de plugin (09/12): uma faixa fina com o "Na frente" em cima do editor. Acompanha o
    tamanho do editor (plugins que mudam de tamanho sozinhos). */
class PluginFrame : public juce::Component
{
public:
    static constexpr int barHeight = 30;

    explicit PluginFrame (juce::Component& editor);

    IconButton& getOnTopButton() noexcept   { return onTop; }
    std::function<void (bool)> onOnTopChanged;

    void paint (juce::Graphics&) override;
    void resized() override;
    void childBoundsChanged (juce::Component*) override;

private:
    juce::Component& editor;
    IconButton onTop { "Na frente", Icon::check, "Na frente" };
};

/** Janela com a interface de um plugin. Aberta pelo Tracktion (UIBehaviour::createPluginWindow),
    que também a fecha quando o plugin sai do projeto.

    Plugins VST3 mostram o editor deles (ou um editor genérico com os parâmetros, se não tiverem);
    os plugins nativos da WHYNOT registram o próprio editor em nativeEditorFactory.
*/
class PluginWindow : public juce::DocumentWindow
{
public:
    explicit PluginWindow (te::Plugin&);
    ~PluginWindow() override;

    static std::unique_ptr<juce::Component> create (te::Plugin&);

    /** Editor dos plugins nativos (não VST3); devolve nullptr para os que não conhece. */
    static inline std::function<std::unique_ptr<juce::Component> (te::Plugin&)> nativeEditorFactory;

    /** Chamado quando qualquer janela de plugin fecha (o app guarda o estado do plugin). */
    static inline std::function<void (te::Plugin&)> onClosed;

    /** Fixar na frente (09/12, pesquisa da comunidade item 37): a janela fica por cima do app enquanto você mexe
        na playlist ou no piano roll. A última escolha vale para as próximas janelas (preferência "pluginOnTop"). */
    static bool onTopByDefault();
    static void setOnTopByDefault (bool);
    /** Liga ou desliga em todas as janelas abertas e guarda como padrão. Devolve quantas estavam abertas. */
    static int setOnTopForAll (bool);

private:
    void closeButtonPressed() override;
    void moved() override;
    float getDesktopScaleFactor() const override   { return 1.0f; }

    void applyOnTop (bool);

    te::Plugin& plugin;
    std::unique_ptr<juce::Component> editor;
    std::unique_ptr<PluginFrame> frame;
    bool storeBounds = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PluginWindow)
};

} // namespace whynot
