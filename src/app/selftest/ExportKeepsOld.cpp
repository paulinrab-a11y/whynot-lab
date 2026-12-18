// Autoteste (24/12, leva 24): exportar WAV por cima de um arquivo que já existe. O render grava num ".parcial.wav" ao
// lado e só troca o arquivo no fim; antes ele apagava o antigo logo de cara, e Parar (ou um erro) perdia os dois.

#include "SelfTestKit.h"
#include "ExportWait.h"

namespace whynot::selftest
{

void runExportKeepsOldSelfTest (SelfTestContext& ctx)
{
    auto& rep = ctx.rep;
    auto& app = ctx.app;

    rep.section ("Exportar por cima: Parar não apaga o WAV que já estava lá (24/12)"_t);
    app.run ("project.new");
    const auto target = ctx.work.getChildFile ("por-cima.wav");
    const auto partial = ctx.work.getChildFile ("por-cima.parcial.wav");
    target.replaceWithText ("o WAV antigo");

    const auto started = app.run ("project.exportWav", args ({ { "path", target.getFullPathName() }, { "what", "pattern" },
                                                               { "loops", 64 }, { "background", true } }));
    app.run ("export.cancel");
    const auto cancelled = waitBackgroundExport (app, 60.0);
    rep.check (started.ok && (bool) cancelled["finished"] && target.loadFileAsString() == "o WAV antigo" && ! partial.exists(),
               "cancelado no meio: o arquivo antigo fica igual e o parcial some ("_t
                   + (target.existsAsFile() ? juce::String (target.getSize()) + " bytes" : juce::String ("o antigo sumiu")) + ")");

    app.run ("project.exportWav", args ({ { "path", target.getFullPathName() }, { "what", "pattern" }, { "loops", 1 }, { "background", true } }));
    const auto done = waitBackgroundExport (app, 60.0);
    rep.check ((bool) done["ok"] && readWav (target).valid && ! partial.exists(),
               "até o fim: o WAV novo toma o lugar do antigo e o parcial não fica"_t
                   + ((bool) done["ok"] ? juce::String() : ": " + done["message"].toString()));
    app.run ("project.new");
}

} // namespace whynot::selftest
