// Autoteste da cor do canal (07/12; docs/pesquisa-comunidade-2026-12.md, "cor nos canais"):
// - channel.setColour: #RRGGBB (guarda em maiúsculas) ou "auto" (a paleta pela posição); a trilha automática acompanha
//   enquanto tinha a cor do canal; cor errada e canal errado recusados sem mexer; Ctrl+Z volta;
// - o submenu "Cor" do menu do canal (8 cores + automática, a atual marcada) e a captura do rack colorido.

#include "SelfTestKit.h"
#include "../../ui/ChannelRack.h"
#include "../../ui/Theme.h"

namespace whynot::selftest
{

namespace
{
    bool savePng (juce::Component& c, const juce::File& file)
    {
        juce::Image image (juce::Image::ARGB, juce::jmax (1, c.getWidth()), juce::jmax (1, c.getHeight()), true);
        {
            juce::Graphics g (image);
            g.fillAll (theme::colour::panel);
            g.drawImageAt (c.createComponentSnapshot (c.getLocalBounds(), true, 1.0f), 0, 0);
        }
        file.deleteFile();

        if (juce::FileOutputStream out (file); out.openedOk())
        {
            juce::PNGImageFormat png;
            return png.writeImageToStream (image, out) && image.getWidth() > 0;
        }

        return false;
    }
}

void runChannelColourSelfTest (SelfTestContext& ctx)
{
    auto& rep = ctx.rep;
    auto& app = ctx.app;
    auto& model = ctx.model;
    auto P = [&model]() -> const Project& { return model.get(); };

    rep.section ("Cor do canal (pesquisa da comunidade, 07/12)"_t);

    app.run ("project.new");
    const auto added = app.run ("channel.addSynth", args ({ { "name", "Lead" } })).value;
    const auto ch = added["channel"].toString(), mx = added["mixerTrack"].toString();
    const int index = (int) P().channels.size() - 1;
    rep.check (P().findChannel (ch) != nullptr && P().findMixer (mx) != nullptr && P().findMixer (mx)->colour == P().findChannel (ch)->colour,
               "um canal novo com a trilha automática na mesma cor"_t);

    if (P().findChannel (ch) == nullptr || P().findMixer (mx) == nullptr)
        return;

    // cor escolhida: maiúsculas, e a trilha automática acompanha
    auto res = app.run ("channel.setColour", args ({ { "channel", ch }, { "colour", "#ff3b30" } }));
    rep.check (res.ok && P().findChannel (ch)->colour == "#FF3B30" && P().findMixer (mx)->colour == "#FF3B30",
               "cor #ff3b30: o canal guarda #FF3B30 e a trilha dele acompanha"_t);

    // automática: volta à paleta pela posição
    res = app.run ("channel.setColour", args ({ { "channel", ch }, { "colour", "auto" } }));
    rep.check (res.ok && P().findChannel (ch)->colour == channelColourForIndex (index) && P().findMixer (mx)->colour == channelColourForIndex (index),
               "automática: a cor da paleta pela posição do canal ("_t + P().findChannel (ch)->colour + ")");

    // trilha com cor própria não acompanha
    const auto mixPalette = P().findMixer (mx)->colour;
    model.data().findMixer (mx)->colour = "#123456";   // como se a pessoa tivesse pintado a trilha
    app.run ("channel.setColour", args ({ { "channel", ch }, { "colour", "#FFFFFF" } }));
    rep.check (P().findChannel (ch)->colour == "#FFFFFF" && P().findMixer (mx)->colour == "#123456", "trilha com cor própria fica com a dela"_t);
    model.data().findMixer (mx)->colour = mixPalette;

    // pedidos errados: nada muda
    const auto before = P().findChannel (ch)->colour;
    const bool refused = ! app.run ("channel.setColour", args ({ { "channel", ch }, { "colour", "vermelho" } })).ok
                      && ! app.run ("channel.setColour", args ({ { "channel", ch }, { "colour", "#12345" } })).ok
                      && ! app.run ("channel.setColour", args ({ { "channel", ch }, { "colour", "#GG0000" } })).ok
                      && ! app.run ("channel.setColour", args ({ { "channel", "ch_nao" }, { "colour", "#FF0000" } })).ok;
    rep.check (refused && P().findChannel (ch)->colour == before, "cor errada e canal errado: recusados sem mexer"_t);

    app.run ("channel.setColour", args ({ { "channel", ch }, { "colour", "#FF751F" } }));
    app.run ("edit.undo");
    rep.check (P().findChannel (ch)->colour == before, "Ctrl+Z volta a cor de antes"_t);

    // o submenu: 8 cores + a automática, a atual marcada, cada item na própria cor
    {
        const auto menu = ChannelRack::makeColourMenu (theme::fromHex (channelColourForIndex (2)));
        int items = 0, ticked = 0, coloured = 0;

        for (juce::PopupMenu::MenuItemIterator it (menu); it.next();)
        {
            const auto& item = it.getItem();

            if (item.isSeparator)
                continue;

            ++items;
            ticked += item.isTicked ? item.itemID : 0;
            coloured += item.itemID < ChannelRack::colourMenuBase + ChannelRack::colourMenuCount
                     && item.colour == theme::fromHex (channelColourForIndex (item.itemID - ChannelRack::colourMenuBase)) ? 1 : 0;
        }

        rep.check (items == 9 && ticked == ChannelRack::colourMenuBase + 2 && coloured == 8,
                   "submenu Cor: 8 cores na própria cor, a atual marcada, e a automática"_t);
    }

    // a tela: o rack com cores diferentes
    {
        const juce::String colours[] = { "#FF751F", "#FFFFFF", "#C25712", "#6E6E6E", "#FFC299" };
        size_t i = 0;
        juce::StringArray ids;

        for (auto& c : P().channels)
            ids.add (c.id);

        for (auto& id : ids)
            if (i < std::size (colours))
                app.run ("channel.setColour", args ({ { "channel", id }, { "colour", colours[i++] } }));

        theme::LookAndFeel laf;
        juce::Component parent;   // fora da área de trabalho: não rouba o foco de ninguém
        parent.setLookAndFeel (&laf);
        ChannelRack rack (app);
        parent.setSize (1180, 420);
        parent.addAndMakeVisible (rack);
        rack.setBounds (0, 0, 1180, 420);
        rack.refresh (P());
        rep.check (savePng (rack, ctx.work.getChildFile ("cor-canais.png")), "captura do rack com as cores (cor-canais.png)"_t);
        parent.removeChildComponent (&rack);
        parent.setLookAndFeel (nullptr);
    }

    app.run ("project.new");
}

} // namespace whynot::selftest
