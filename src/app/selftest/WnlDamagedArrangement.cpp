// Autoteste (24/12, leva 24): .wnl estragado com o arranjo ativo fora da lista. O normalise puxava o número para
// dentro e apagava o arranjo guardado naquele lugar; agora o da raiz ganha um lugar novo e nenhum arranjo se perde.

#include "SelfTestKit.h"
#include "../../model/WnlFormat.h"

namespace whynot::selftest
{

void runWnlDamagedArrangementSelfTest (SelfTestContext& ctx)
{
    auto& rep = ctx.rep;
    auto& app = ctx.app;
    auto& model = ctx.model;

    rep.section ("Arquivo estragado: arranjo ativo fora da lista não apaga um arranjo (24/12)"_t);
    app.run ("project.new");
    app.run ("playlist.addItem", args ({ { "track", 1 }, { "start", 0 }, { "length", 4 }, { "unit", "bars" } }));
    app.run ("arrangement.add", args ({ { "name", "Estendida" }, { "clone", true } }));
    app.run ("playlist.addItem", args ({ { "track", 1 }, { "start", 4 }, { "length", 4 }, { "unit", "bars" } }));
    app.run ("arrangement.select", args ({ { "index", 0 } }));   // a Estendida (2 blocos) fica guardada na lista

    for (const int bad : { 7, -1 })
    {
        auto json = juce::JSON::parse (wnl::toJson (model.get()));
        json.getDynamicObject()->setProperty ("activeArrangement", bad);

        Project back;
        const auto read = wnl::fromJson (juce::JSON::toString (json), back);
        size_t most = back.playlistItems.size();

        for (auto& a : back.arrangements)
            most = std::max (most, a.playlistItems.size());

        rep.check (read.wasOk() && most == 2,
                   "activeArrangement "_t + juce::String (bad) + ": a Estendida, com os 2 blocos, continua no projeto ("
                       + (read.wasOk() ? juce::String ((int) most) + " blocos no maior arranjo" : read.getErrorMessage()) + ")");
    }

    app.run ("project.new");
}

} // namespace whynot::selftest
