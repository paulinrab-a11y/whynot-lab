// Autoteste do ajuste na janela de plugin aberta durante o salvar (fluido-janela, 24/12, revisão da #239).
// O salvar zera o pluginsTouched; a janela continua aberta e aceitando ajuste; ao fechar, a janela já não conta
// como aberta. Antes, a leitura do fechar mudava o estado sem marcar o asterisco e sair do app não perguntava.

#include "SelfTestKit.h"

namespace whynot::selftest
{

void runPluginWindowSaveSelfTest (SelfTestContext& ctx)
{
    auto& rep = ctx.rep;
    auto& app = ctx.app;
    auto& model = ctx.model;

    rep.section ("Janela de plugin aberta no salvar: ajuste e fechar marcam o asterisco"_t);

    juce::String synthId;
    const auto listed = app.run ("plugins.list");   // guardar: o ponteiro abaixo aponta para dentro dele

    if (auto* list = listed.value["plugins"].getArray())
        for (auto& d : *list)
            if (d["name"].toString() == "WHYNOT Teste Synth")
                synthId = d["id"];

    if (synthId.isEmpty())
    {
        rep.check (false, "plugins de teste no catálogo (compile o alvo whynot_test_plugins)"_t);
        return;
    }

    app.run ("project.new");
    app.setPluginWindowFactory ([] (te::Plugin&) { return std::unique_ptr<juce::Component>(); });   // nada aparece na tela

    const auto added = app.run ("channel.addPlugin", args ({ { "plugin", synthId } }));
    const auto channel = added.value["channel"].toString();
    auto* plugin = app.getProjector().instrumentFor (channel);
    auto* instance = app.channelPlugin (channel);

    if (! added.ok || plugin == nullptr || instance == nullptr)
    {
        rep.check (false, "canal com o plugin de teste"_t);
        app.setPluginWindowFactory (nullptr);
        return;
    }

    const auto folder = ctx.work.getChildFile ("janela-plugin");
    folder.createDirectory();
    const auto file = folder.getChildFile ("Janela.wnl");

    app.getEngine().getUIBehaviour().createPluginWindow (*plugin->windowState);   // a janela abre antes do salvar
    rep.check (app.run ("project.save", args ({ { "path", file.getFullPathName() } })).ok && ! model.dirty,
               "salvo com a janela do plugin aberta: sem asterisco"_t);

    // um ajuste na janela (não passa por comando nenhum) e a janela fecha
    for (auto* p : instance->getParameters())
        p->setValueNotifyingHost (p->getValue() < 0.5f ? 0.8f : 0.2f);

    app.pluginWindowClosed();   // o que o PluginWindow::onClosed da tela chama
    rep.check (model.dirty, "ajuste na janela depois do salvar, e a janela fechou: o asterisco aparece (sair pergunta)"_t);

    // fechar sem ajuste nenhum depois do salvar não inventa asterisco
    app.run ("project.save");
    app.pluginWindowClosed();
    rep.check (! model.dirty, "fechar a janela sem ajuste depois do salvar: sem asterisco"_t);

    app.setPluginWindowFactory (nullptr);
    app.run ("project.new");
}

} // namespace whynot::selftest
