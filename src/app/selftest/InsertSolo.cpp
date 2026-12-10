// Autoteste do solo de um insert (10/12; docs/pesquisa-comunidade-2026-12.md item 31): mixer.soloInsert deixa os
// outros efeitos da trilha em bypass só no motor (o projeto não muda), alterna, desliga quando o insert some, e o
// painel de inserts marca o solo. Captura sem janela (solo-insert.png).

#include "SelfTestKit.h"
#include "../../engine/WhynotFx.h"
#include "../../ui/Theme.h"
#include "../../ui/fx/InsertPanel.h"

namespace whynot::selftest
{

void runInsertSoloSelfTest (SelfTestContext& ctx)
{
    auto& rep = ctx.rep;
    auto& app = ctx.app;
    auto& model = ctx.model;

    rep.section ("Solo de um insert (pesquisa da comunidade, 10/12)"_t);

    app.run ("project.new");
    const auto mx = masterTrackId;
    const auto eq = app.run ("mixer.addInsert", args ({ { "track", mx }, { "type", "eq" } })).value["insert"].toString();
    const auto stereo = app.run ("mixer.addInsert", args ({ { "track", mx }, { "type", "stereo" } })).value["insert"].toString();
    const auto third = app.run ("mixer.addInsert", args ({ { "track", mx }, { "type", "eq" } })).value["insert"].toString();

    auto engineBypassed = [&app, &mx] (const juce::String& ins)
    {
        auto* fx = app.getProjector().fxFor (mx, ins);
        return fx != nullptr && fx->getHost().isBypassed();
    };

    const auto before = model.get();
    const auto on = app.run ("mixer.soloInsert", args ({ { "track", mx }, { "insert", stereo } }));
    rep.check (on.ok && (bool) on.value["on"] && app.soloedInsert() == stereo,
               "mixer.soloInsert liga o solo do Estéreo (sem \"on\": alterna)"_t + (on.ok ? juce::String() : ": " + on.error));
    rep.check (engineBypassed (eq) && engineBypassed (third) && ! engineBypassed (stereo),
               "no motor: os outros dois efeitos da trilha calam, o do solo toca"_t);
    rep.check (model.get() == before && ! model.get().findMixer (mx)->findInsert (eq)->bypass,
               "o projeto não muda: o bypass dos outros é só do motor (não entra no desfazer)"_t);

    // a tela
    theme::LookAndFeel laf;
    juce::Component host;   // fora da área de trabalho: não rouba o foco de ninguém
    host.setLookAndFeel (&laf);
    InsertPanel panel (app);
    host.addAndMakeVisible (panel);
    panel.setTrack (mx);
    panel.refresh (model.get());
    panel.setSize (InsertPanel::idealWidth, panel.getIdealHeight());
    host.setSize (panel.getWidth(), panel.getHeight());
    const auto png = ctx.work.getChildFile ("solo-insert.png");
    const auto image = juce::SoftwareImageType().convert (host.createComponentSnapshot (host.getLocalBounds(), true, 1.0f));
    png.deleteFile();
    bool saved = false;

    if (juce::FileOutputStream out (png); out.openedOk())
        saved = juce::PNGImageFormat().writeImageToStream (image, out);

    rep.check (saved, "captura do painel com o solo marcado (solo-insert.png)"_t);
    host.removeChildComponent (&panel);
    host.setLookAndFeel (nullptr);

    const auto off = app.run ("mixer.soloInsert", args ({ { "track", mx }, { "insert", stereo } }));
    rep.check (off.ok && ! (bool) off.value["on"] && app.soloedInsert().isEmpty() && ! engineBypassed (eq) && ! engineBypassed (third),
               "de novo: tira o solo e os três voltam a tocar"_t);

    app.run ("mixer.soloInsert", args ({ { "track", mx }, { "insert", eq }, { "on", true } }));
    app.run ("mixer.removeInsert", args ({ { "track", mx }, { "insert", eq } }));
    rep.check (app.soloedInsert().isEmpty() && ! engineBypassed (stereo), "removeu o efeito do solo: o solo some e os outros voltam"_t);

    rep.check (! app.run ("mixer.soloInsert", args ({ { "track", mx }, { "insert", "fx_nao_existe" } })).ok, "efeito que não existe é recusado"_t);
    app.run ("project.new");
}

} // namespace whynot::selftest
