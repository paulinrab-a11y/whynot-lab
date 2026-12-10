// Autoteste do backup que espera o play parar (09/12; docs/pesquisa-comunidade-2026-12.md item 38): o autosave que
// vence tocando não lê os plugins no meio do play (engasga); espera, e grava no primeiro tick depois do stop.

#include "SelfTestKit.h"

namespace whynot::selftest
{

void runAutosavePlaySelfTest (SelfTestContext& ctx)
{
    auto& rep = ctx.rep;
    auto& app = ctx.app;
    auto& model = ctx.model;

    rep.section ("Autosave: espera o play parar (pesquisa da comunidade, 09/12)"_t);

    app.run ("project.new");
    const auto channel = model.get().channels.empty() ? juce::String() : model.get().channels.front().id;
    app.run ("steps.set", args ({ { "channel", channel }, { "index", 4 }, { "on", true } }));
    app.autosaveSeesPlaying = true;   // sem placa o transporte não anda: o autosave "vê" o play como a tela veria
    app.makeAutosaveDue();

    int saved = 0;

    for (int i = 0; i < AppController::autosaveMaxDeferrals * AppController::autosaveRetrySeconds * 10 + 50; ++i)
        if (app.serviceAutosave() != juce::File())
            ++saved;

    rep.check (saved == 0 && app.autosaveDeferrals() == 0,
               "tocando: o autosave vencido espera, mesmo passado o teto de 30 s do gesto"_t);

    app.autosaveSeesPlaying = false;   // parou
    const auto after = app.serviceAutosave();
    rep.check (after.existsAsFile(), "parou: grava no tick seguinte ("_t + after.getFileName() + ")");

    app.run ("project.new");
}

} // namespace whynot::selftest
