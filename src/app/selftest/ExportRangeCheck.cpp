// Autoteste (24/12, leva 24): um trecho de exportação incompleto (só o from, ou o to antes do from) é recusado.
// Antes ele exportava a música inteira, calado.

#include "SelfTestKit.h"
#include "ExportWait.h"

namespace whynot::selftest
{

void runExportRangeCheckSelfTest (SelfTestContext& ctx)
{
    auto& rep = ctx.rep;
    auto& app = ctx.app;

    rep.section ("Exportar um trecho: só o from, ou o to antes do from, é recusado (24/12)"_t);
    app.run ("project.new");
    app.run ("playlist.addItem", args ({ { "track", 1 }, { "start", 0 }, { "length", 4 }, { "unit", "bars" } }));
    const auto file = ctx.work.getChildFile ("trecho.wav");

    const auto tryRange = [&] (juce::var from, juce::var to)
    {
        auto a = args ({ { "path", file.getFullPathName() }, { "what", "song" }, { "background", true } });

        if (! from.isVoid()) a.getDynamicObject()->setProperty ("from", from);
        if (! to.isVoid())   a.getDynamicObject()->setProperty ("to", to);

        const auto r = app.run ("project.exportWav", a);

        if (r.ok)   // a versão antiga começava a exportar: espera acabar para não travar a próxima
        {
            app.run ("export.cancel");
            waitBackgroundExport (app, 60.0);
        }

        return r;
    };

    const auto onlyFrom = tryRange (3840, {});
    rep.check (! onlyFrom.ok && onlyFrom.error.contains ("from"), "só o from: recusado ("_t + onlyFrom.error + ")");

    const auto backwards = tryRange (3840, 1920);
    rep.check (! backwards.ok, "o to antes do from: recusado"_t);

    const auto good = app.run ("project.exportWav", args ({ { "path", file.getFullPathName() }, { "what", "song" }, { "background", true },
                                                            { "from", 0 }, { "to", 3840 } }));
    const auto done = waitBackgroundExport (app, 60.0);
    rep.check (good.ok && (bool) done["ok"], "um trecho certo (o compasso 1) continua exportando"_t);
    app.run ("project.new");
}

} // namespace whynot::selftest
