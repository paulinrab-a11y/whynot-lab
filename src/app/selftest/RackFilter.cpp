// Autoteste do filtro de canais no channel rack (11/12; docs/fl-x-whynot-2026-12.md, "Grupos/filtro de canais no rack"):
// - "hat" mostra só os canais com hat no nome (sem diferença de maiúscula), na ordem do projeto;
// - o projeto não muda;
// - um canal novo que bate entra na hora; texto sem canal mostra a linha vazia; limpar volta todos;
// - a captura do rack filtrado.

#include "SelfTestKit.h"
#include "../../model/WnlFormat.h"
#include "../../ui/ChannelRack.h"
#include "../../ui/Theme.h"

namespace whynot::selftest
{

void runRackFilterSelfTest (SelfTestContext& ctx)
{
    auto& rep = ctx.rep;
    auto& app = ctx.app;
    auto& model = ctx.model;

    rep.section ("Filtro de canais no channel rack (pesquisa FL x WHYNOT, 11/12)"_t);
    app.run ("project.new");

    const auto namesOf = [&] (const juce::StringArray& ids)
    {
        juce::StringArray names;

        for (auto& id : ids)
            if (const auto* c = model.get().findChannel (id))
                names.add (c->name);

        return names.joinIntoString (", ");
    };

    theme::LookAndFeel laf;
    juce::Component parent;   // fora da área de trabalho: não rouba o foco de ninguém
    parent.setLookAndFeel (&laf);
    {
        ChannelRack rack (app);
        parent.setSize (1180, 420);
        parent.addAndMakeVisible (rack);
        rack.setBounds (0, 0, 1180, 420);
        rack.refresh (model.get());

        const int all = rack.visibleChannels().size();
        rep.check (all == (int) model.get().channels.size() && all >= 3, "sem filtro: todos os "_t + juce::String (all) + " canais");

        const auto before = wnl::toJson (model.get());
        rack.setChannelFilter ("HAT");
        const auto hats = rack.visibleChannels();
        bool allMatch = ! hats.isEmpty();

        for (auto& id : hats)
            allMatch = allMatch && model.get().findChannel (id)->name.containsIgnoreCase ("hat");

        int expected = 0;

        for (auto& c : model.get().channels)
            expected += c.name.containsIgnoreCase ("hat") ? 1 : 0;

        rep.check (allMatch && hats.size() == expected && hats.size() < all, "\"HAT\" mostra só os hats: "_t + namesOf (hats));
        rep.check (wnl::toJson (model.get()) == before, "o filtro não muda o projeto"_t);

        // um canal novo que bate entra na hora; um que não bate fica de fora
        app.run ("channel.addSynth", args ({ { "name", "Hat aberto 2" } }));
        app.run ("channel.addSynth", args ({ { "name", "Baixo" } }));
        rack.refresh (model.get());
        rep.check (rack.visibleChannels().size() == expected + 1 && namesOf (rack.visibleChannels()).contains ("Hat aberto 2"),
                   "canal novo com hat no nome entra na hora; o Baixo fica de fora"_t);

        rack.refresh (model.get());
        const auto image = rack.createComponentSnapshot (rack.getLocalBounds(), true, 1.0f);
        const auto shot = ctx.work.getChildFile ("rack-filtro.png");
        shot.deleteFile();
        bool saved = false;

        if (juce::FileOutputStream out (shot); out.openedOk())
            saved = juce::PNGImageFormat().writeImageToStream (image, out);

        rep.check (saved, "captura do rack filtrado (rack-filtro.png)"_t);

        rack.setChannelFilter ("zzz");
        rep.check (rack.visibleChannels().isEmpty(), "texto sem canal: nenhuma linha"_t);
        rack.setChannelFilter ({});
        rep.check (rack.visibleChannels().size() == (int) model.get().channels.size(), "limpar o filtro volta todos os canais"_t);
        parent.removeChildComponent (&rack);
    }
    parent.setLookAndFeel (nullptr);
    app.run ("project.new");
}

} // namespace whynot::selftest
