// Autoteste (25/12, leva 25): um controle destruído no meio do arraste (o mixer refaz as faixas quando a lista de
// trilhas muda) fecha o gesto de desfazer. O Slider destruído não chama o onDragEnd: antes o gesto ficava aberto para
// sempre, nada mais entrava no desfazer, e o autosave e a IA esperavam por ele.

#include "SelfTestKit.h"
#include "../../ui/ChannelRack.h"
#include "../../ui/MixerView.h"
#include "../../ui/fx/InsertPanel.h"

namespace whynot::selftest
{

namespace
{
    /** Começa o arraste de todos os sliders do componente (e dos filhos); devolve quantos. */
    int startAllDrags (juce::Component& c)
    {
        int n = 0;

        for (auto* child : c.getChildren())
        {
            if (auto* s = dynamic_cast<juce::Slider*> (child); s != nullptr && s->onDragStart)
            {
                s->onDragStart();
                ++n;
            }

            n += startAllDrags (*child);
        }

        return n;
    }
}

void runGestureOnDestroySelfTest (SelfTestContext& ctx)
{
    auto& rep = ctx.rep;
    auto& app = ctx.app;
    auto& reg = app.getCommands();

    rep.section ("Controle destruído no meio do arraste fecha o gesto (25/12)"_t);
    app.run ("project.new");
    const auto bus = app.run ("mixer.addTrack", args ({ { "name", "Reverb" } })).value["track"].toString();
    const auto voz = app.run ("mixer.addTrack", args ({ { "name", "Voz" } })).value["track"].toString();
    app.run ("mixer.setSend", args ({ { "track", voz }, { "to", bus }, { "db", -12.0 } }));

    auto check = [&] (const juce::String& what, std::function<std::unique_ptr<juce::Component>()> make)
    {
        auto c = make();
        const int drags = startAllDrags (*c);
        const int open = reg.gestureLevels();
        c.reset();
        const int left = reg.gestureLevels();

        while (reg.isInGesture())   // falhou: fecha aqui para não estragar as seções seguintes
            reg.endGesture();

        rep.check (drags > 0 && open > 0 && left == 0, what + ": " + juce::String (drags) + " arrastes abertos, "
                                                           + juce::String (left) + " gestos sobraram (esperado 0)");
    };

    check ("a faixa do mixer (fader e pan)"_t, [&] { return std::make_unique<MixerStrip> (app, voz); });
    check ("o rack de canais (swing)"_t, [&] { return std::make_unique<ChannelRack> (app); });
    check ("o painel de efeitos (envio e macros)"_t, [&]
    {
        auto panel = std::make_unique<InsertPanel> (app);
        panel->setTrack (voz);
        panel->refresh (ctx.model.get());
        return std::unique_ptr<juce::Component> (std::move (panel));
    });

    rep.check (app.run ("transport.setBpm", args ({ { "bpm", 97.0 } })).ok && reg.canUndo(), "depois, uma edição entra no desfazer"_t);
    app.run ("project.new");
}

} // namespace whynot::selftest
