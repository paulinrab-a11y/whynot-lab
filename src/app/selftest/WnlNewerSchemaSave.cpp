// Autoteste (27/12, leva 27): "Salvar como" por cima de um .wnl de esquema mais novo que o deste app. O app recusa
// abrir esse arquivo, mas gravar por cima dele apagava o original sem cópia em history/ e sem aviso.

#include "SelfTestKit.h"

namespace whynot::selftest
{

void runWnlNewerSchemaSaveSelfTest (SelfTestContext& ctx)
{
    auto& rep = ctx.rep;
    auto& app = ctx.app;

    rep.section ("Salvar por cima de um .wnl de esquema mais novo (27/12)"_t);

    const auto folder = ctx.work.getChildFile ("esquema-mais-novo");
    folder.deleteRecursively();
    folder.createDirectory();
    const auto file = folder.getChildFile ("beat.wnl");
    const juce::String original = "{\n  \"format\": \"whynot-lab-project\",\n  \"schemaVersion\": " + juce::String (wnl::currentSchemaVersion + 1)
                                  + ",\n  \"futuro\": { \"pistas\": 3 }\n}\n";
    file.replaceWithText (original);
    const auto written = file.loadFileAsString();   // replaceWithText troca \n por \r\n

    app.run ("project.new");
    const auto saved = app.run ("project.save", args ({ { "path", file.getFullPathName() } }));
    const auto kept = folder.getChildFile ("history").findChildFiles (juce::File::findFiles, false, "*.wnl");
    rep.check (saved.ok && kept.size() == 1 && kept[0].loadFileAsString() == written,
               "o original de esquema "_t + juce::String (wnl::currentSchemaVersion + 1) + " fica em history/ ("
                   + (kept.isEmpty() ? juce::String ("nenhuma cópia"_t) : kept[0].getFileName()) + ")"
                   + (saved.ok ? juce::String() : ": " + saved.error));

    app.run ("project.new");
}

} // namespace whynot::selftest
