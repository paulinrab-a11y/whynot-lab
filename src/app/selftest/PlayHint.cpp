// Autoteste do aviso do play que não toca nada (12/12):
// - silentPlayHint: padrão vazio, padrão com batida (nada a dizer), canal no mudo, SONG com a playlist vazia (com e sem
//   padrão para tocar) e SONG com um bloco na playlist (nada a dizer).

#include "SelfTestKit.h"
#include "../../ui/PlayHint.h"

namespace whynot::selftest
{

void runPlayHintSelfTest (SelfTestContext& ctx)
{
    auto& rep = ctx.rep;
    auto& app = ctx.app;
    auto& model = ctx.model;

    rep.section ("O play que não toca nada (12/12)"_t);
    app.run ("project.new");
    app.run ("transport.setSongMode", args ({ { "on", false } }));
    app.run ("steps.clear");
    const auto hint = [&] { return silentPlayHint (model.get()); };
    const auto ch = app.run ("channel.addSynth", args ({ { "name", "Pad" } })).value["channel"].toString();
    rep.check (ch.isNotEmpty() && hint().contains ("padrão está vazio"), "padrão vazio: diz para clicar nos passos ou abrir um exemplo"_t);

    if (ch.isEmpty())
        return;

    app.run ("steps.set", args ({ { "channel", ch }, { "index", 0 }, { "on", true } }));
    rep.check (hint().isEmpty(), "com uma batida: nada a dizer"_t);

    app.run ("channel.setMute", args ({ { "channel", ch }, { "on", true } }));
    rep.check (hint().contains ("mudo"), "o único canal no mudo: diz para tirar o mudo"_t);
    app.run ("channel.setMute", args ({ { "channel", ch }, { "on", false } }));

    app.run ("transport.setSongMode", args ({ { "on", true } }));
    const bool emptyPlaylist = model.get().playlistItems.empty();
    rep.check (! emptyPlaylist || hint().contains ("Aperte PAT"), "SONG com a playlist vazia e o padrão tocando: diz para apertar PAT"_t);

    app.run ("playlist.addItem", args ({ { "track", 1 }, { "start", 0 } }));
    rep.check (hint().isEmpty(), "SONG com o padrão na playlist: nada a dizer ("_t + hint() + ")");

    app.run ("project.new");
    app.run ("transport.setSongMode", args ({ { "on", true } }));
    app.run ("steps.clear");   // o projeto novo de fábrica traz o kit: o padrão fica vazio

    rep.check (hint().contains ("projeto está vazio") || hint().contains ("Aperte PAT"), "SONG sem nada: diz o que fazer ("_t + hint() + ")");
    app.run ("transport.setSongMode", args ({ { "on", false } }));
    app.run ("project.new");
}

} // namespace whynot::selftest
