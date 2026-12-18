// Autoteste (27/12, leva 27): antes de gravar por cima de um .wnl de esquema antigo, o original vai para history/.
// Se a cópia falhava (aqui, um arquivo chamado "history" no lugar da pasta), o save seguia e apagava o original.
// Agora o save desiste e diz por quê.

#include "SelfTestKit.h"

namespace whynot::selftest
{

void runWnlHistoryFailSelfTest (SelfTestContext& ctx)
{
    auto& rep = ctx.rep;
    auto& app = ctx.app;

    rep.section ("Salvar por cima de um .wnl antigo sem conseguir guardar o original (27/12)"_t);

    const auto folder = ctx.work.getChildFile ("history-arquivo");
    folder.deleteRecursively();
    folder.createDirectory();
    folder.getChildFile ("history").replaceWithText ("um arquivo, não a pasta");
    const auto file = folder.getChildFile ("velho.wnl");
    const juce::String original = "{\n  \"format\": \"whynot-lab-project\",\n  \"schemaVersion\": 3\n}\n";
    file.replaceWithText (original);
    const auto written = file.loadFileAsString();   // replaceWithText troca \n por \r\n

    app.run ("project.new");
    const auto saved = app.run ("project.save", args ({ { "path", file.getFullPathName() } }));
    rep.check (! saved.ok && file.loadFileAsString() == written,
               "sem a cópia em history/, o save desiste e o original fica: "_t + (saved.ok ? juce::String ("salvou por cima") : saved.error));

    app.run ("project.new");
}

} // namespace whynot::selftest
