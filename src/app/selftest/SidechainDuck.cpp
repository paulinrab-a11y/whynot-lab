// Autoteste do sidechain em um clique (12/12): mixer.duck no 808 do kit põe o compressor com o preset de sidechain na
// trilha dele, disparado pela trilha do kick (achado pelo nome); rodar de novo troca a força sem pôr outro compressor;
// o desfazer volta; os erros (canal que não existe, o canal disparando a si mesmo) não mexem no projeto.

#include "SelfTestKit.h"

namespace whynot::selftest
{

void runSidechainDuckSelfTest (SelfTestContext& ctx)
{
    auto& rep = ctx.rep;
    auto& app = ctx.app;
    auto& model = ctx.model;

    rep.section ("Sidechain em um clique (12/12)"_t);
    app.run ("project.new");

    juce::String bass, kick;

    for (auto& c : model.get().channels)
    {
        if (c.name == "808") bass = c.id;
        if (c.name == "Kick") kick = c.id;
    }

    if (bass.isEmpty() || kick.isEmpty())
    {
        rep.check (false, "o kit tem Kick e 808"_t);
        return;
    }

    const auto ducks = [&]
    {
        std::vector<const Insert*> out;

        if (const auto* ch = model.get().findChannel (bass))
            if (const auto* m = model.get().findMixer (ch->output))
                for (auto& i : m->inserts)
                    if (i.type == "comp" && i.preset.startsWith ("sidechain-"))
                        out.push_back (&i);

        return out;
    };

    const auto kickTrack = model.get().findChannel (kick)->output;
    const auto r = app.run ("mixer.duck", args ({ { "channel", bass } }));
    auto found = ducks();
    rep.check (r.ok && found.size() == 1 && found[0]->preset == "sidechain-duck" && found[0]->sidechain == kickTrack
                   && r.value["source"].toString() == kickTrack,
               "no 808, sem dizer o disparo: compressor de sidechain forte, disparado pela trilha do kick"_t);

    app.run ("mixer.duck", args ({ { "channel", bass }, { "strength", "leve" } }));
    found = ducks();
    rep.check (found.size() == 1 && found[0]->preset == "sidechain-soft" && found[0]->sidechain == kickTrack,
               "de novo, leve: o mesmo compressor troca de força (não põe outro)"_t);

    app.run ("edit.undo");
    found = ducks();
    rep.check (found.size() == 1 && found[0]->preset == "sidechain-duck", "o desfazer volta para o forte"_t);

    const auto before = wnl::toJson (model.get());
    const auto self = app.run ("mixer.duck", args ({ { "channel", bass }, { "source", bass } }));
    const auto missing = app.run ("mixer.duck", args ({ { "channel", "nao-existe" } }));
    const auto badStrength = app.run ("mixer.duck", args ({ { "channel", bass }, { "strength", "muito" } }));
    rep.check (! self.ok && ! missing.ok && ! badStrength.ok && wnl::toJson (model.get()) == before,
               "o canal disparando a si mesmo, canal que não existe e força errada falham sem mexer no projeto: "_t + self.error);

    app.run ("project.new");
}

} // namespace whynot::selftest
