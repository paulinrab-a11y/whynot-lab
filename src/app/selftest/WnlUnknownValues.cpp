// Autoteste (28/12, leva 28): um .wnl com valores que este app não conhece (um tipo de canal novo, uma escala nova).
// A leitura trocava pelo padrão calada: o canal virava sampler e, salvo por cima, perdia o que era.

#include "SelfTestKit.h"

namespace whynot::selftest
{

void runWnlUnknownValuesSelfTest (SelfTestContext& ctx)
{
    auto& rep = ctx.rep;
    auto& app = ctx.app;

    rep.section ("Abrir um .wnl com valores desconhecidos (28/12)"_t);

    const auto folder = ctx.work.getChildFile ("valores-desconhecidos");
    folder.deleteRecursively();
    folder.createDirectory();
    const auto file = folder.getChildFile ("novo.wnl");

    app.run ("project.new");
    app.run ("channel.addSynth");
    const bool saved = app.run ("project.save", args ({ { "path", file.getFullPathName() } })).ok;

    // um app mais novo: o canal é "granular" e a escala, "hirajoshi"
    auto root = juce::JSON::parse (file.loadFileAsString());
    bool edited = false;

    if (auto* channels = root["channels"].getArray(); channels != nullptr && ! channels->isEmpty())
        if (auto* c = channels->getReference (channels->size() - 1).getDynamicObject())
        {
            c->setProperty ("kind", "granular");
            edited = true;
        }

    if (auto* key = root["project"]["key"].getDynamicObject())
        key->setProperty ("scale", "hirajoshi");

    file.replaceWithText (juce::JSON::toString (root));
    app.takeProjectNotices();

    const bool opened = app.openProject (file).wasOk();
    juce::String all;

    for (auto& n : app.takeProjectNotices())
        all << n.text << " | ";

    rep.check (saved && edited && opened && all.contains ("granular") && all.contains ("hirajoshi"),
               "abrir avisa dos valores que esta versão não conhece: "_t + (all.isEmpty() ? juce::String ("nenhum aviso") : all));

    app.run ("project.new");
}

} // namespace whynot::selftest
