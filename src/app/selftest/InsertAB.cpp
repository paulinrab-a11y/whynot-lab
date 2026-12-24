// Autoteste do A/B de ajustes de um efeito (23/12, leva 51; docs/pesquisa-daws-plugins-2026-12.md, "A/B de ajustes do
// device"): mixer.insertAB guarda dois ajustes do mesmo efeito nativo e alterna entre eles; o motor toca o lado da vez,
// o .wnl guarda os dois, o Ctrl+Z volta a troca, copy e off fazem o que dizem.

#include "SelfTestKit.h"
#include "../../engine/WhynotFx.h"
#include "../../model/WnlFormat.h"
#include "../../ui/fx/FxEditor.h"

namespace whynot::selftest
{

void runInsertABSelfTest (SelfTestContext& ctx)
{
    auto& rep = ctx.rep;
    auto& app = ctx.app;
    auto& model = ctx.model;

    rep.section ("A/B de ajustes do efeito (pesquisa DAWs, 23/12, leva 51)"_t);

    app.run ("project.new");
    const auto mx = masterTrackId;
    const auto comp = app.run ("mixer.addInsert", args ({ { "track", mx }, { "type", "comp" } })).value["insert"].toString();
    auto setThreshold = [&] (double db)
    {
        return app.run ("mixer.setInsertParam", args ({ { "track", mx }, { "insert", comp }, { "param", "threshold" }, { "value", db } })).ok;
    };
    auto modelThreshold = [&]
    {
        const auto* ins = model.get().findMixer (mx)->findInsert (comp);

        if (ins == nullptr)
            return 999.0f;

        const auto it = ins->params.find ("threshold");
        return it != ins->params.end() ? it->second : 999.0f;
    };
    auto engineThreshold = [&]
    {
        auto* fx = app.getProjector().fxFor (mx, comp);
        const auto* info = dsp::findEffect ("comp");
        return fx != nullptr && info != nullptr ? fx->getHost().getParam (info->indexOf ("threshold")) : 999.0f;
    };
    auto ab = [&] (const char* action)
    {
        return app.run ("mixer.insertAB", args ({ { "track", mx }, { "insert", comp }, { "action", action } }));
    };

    setThreshold (-10.0);
    const auto first = ab ("toggle");
    rep.check (first.ok && first.value["side"].toString() == "B" && modelThreshold() == -10.0f,
               "primeiro A/B: vai para o B, que nasce igual ao A (-10 dB)"_t + (first.ok ? juce::String() : ": " + first.error));

    setThreshold (-30.0);
    rep.check (engineThreshold() == -30.0f, "no B o limiar muda para -30 dB e o motor toca -30 ("_t + juce::String (engineThreshold()) + ")");

    const auto back = ab ("toggle");
    rep.check (back.ok && back.value["side"].toString() == "A" && modelThreshold() == -10.0f && engineThreshold() == -10.0f,
               "volta para o A: o limiar é de novo -10 dB, no projeto e no motor ("_t + juce::String (modelThreshold()) + ", "
                   + juce::String (engineThreshold()) + ")");

    ab ("toggle");
    rep.check (modelThreshold() == -30.0f && engineThreshold() == -30.0f, "e o B guardou os -30 dB"_t);

    {
        const auto json = wnl::toJson (model.get());
        Project loaded;
        const bool read = wnl::fromJson (json, loaded).wasOk();
        const auto* a = model.get().findMixer (mx)->findInsert (comp);
        const auto* b = loaded.findMixer (mx) != nullptr ? loaded.findMixer (mx)->findInsert (comp) : nullptr;
        rep.check (read && json == wnl::toJsonReference (model.get()) && json.contains ("\"ab\"") && b != nullptr && a != nullptr
                       && b->onB && b->other == a->other && b->params == a->params,
                   "o .wnl guarda os dois lados e qual está tocando (toJson e toJsonReference iguais)"_t);
    }

    rep.check (app.run ("edit.undo").ok && modelThreshold() == -10.0f && ! model.get().findMixer (mx)->findInsert (comp)->onB,
               "Ctrl+Z desfaz a troca: volta o A, com -10 dB"_t);
    app.run ("edit.redo");

    rep.check (ab ("copy").ok && model.get().findMixer (mx)->findInsert (comp)->other == model.get().findMixer (mx)->findInsert (comp)->params,
               "copy: o outro lado fica igual a este"_t);
    ab ("toggle");
    rep.check (modelThreshold() == -30.0f, "depois do copy, trocar de lado não muda o som (-30 dB nos dois)"_t);

    const auto off = ab ("off");
    rep.check (off.ok && off.value["side"].toString().isEmpty() && ! model.get().findMixer (mx)->findInsert (comp)->other && modelThreshold() == -30.0f
                   && ! wnl::toJson (model.get()).contains ("\"ab\""),
               "off: fica o lado de agora, o A/B sai e o .wnl não ganha campo"_t);

    // cada lado com o seu preset: o nome no editor e a marca do menu seguem os valores (revisão da PR #228)
    {
        auto load = [&] (const char* preset)
        {
            return app.run ("mixer.loadInsertPreset", args ({ { "track", mx }, { "insert", comp }, { "preset", preset } })).ok;
        };
        auto here = [&] { return *model.get().findMixer (mx)->findInsert (comp); };
        const bool loadedA = load ("sidechain-duck");
        const auto a = here();
        ab ("toggle");
        const bool born = here().preset == a.preset;
        const bool loadedB = load ("sidechain-soft");
        const auto b = here();
        ab ("toggle");
        rep.check (loadedA && loadedB && born && a.params != b.params && here().preset == "sidechain-duck" && here().params == a.params,
                   "A e B com presets diferentes: de volta ao A, o preset é o do A ("_t + here().preset + ")");

        Project loaded;
        const auto json = wnl::toJson (model.get());
        const bool read = wnl::fromJson (json, loaded).wasOk() && json == wnl::toJsonReference (model.get());
        const auto* kept = loaded.findMixer (mx) != nullptr ? loaded.findMixer (mx)->findInsert (comp) : nullptr;
        rep.check (read && kept != nullptr && kept->preset == "sidechain-duck" && kept->otherPreset == "sidechain-soft",
                   "salvar e abrir guarda o preset dos dois lados"_t);

        ab ("toggle");
        rep.check (here().preset == "sidechain-soft" && here().params == b.params, "e de novo no B, o preset é o do B ("_t + here().preset + ")");
        ab ("copy");
        rep.check (here().otherPreset == "sidechain-soft", "copy: o preset vai junto"_t);
        ab ("off");
        rep.check (here().preset == "sidechain-soft" && here().otherPreset.isEmpty(), "off: fica o preset deste lado, o outro sai"_t);
    }

    if (auto* fx = app.getProjector().fxFor (mx, comp))
    {
        FxEditor editor (app, *fx);
        editor.setSize (760, 460);
        juce::Component* button = nullptr;

        for (auto* child : editor.getChildren())
            if (auto* b = dynamic_cast<juce::TextButton*> (child); b != nullptr && b->getButtonText() == "A/B")
                button = b;

        // a ordem do JUCE no Windows: ao soltar, currentModifiers perde o botão antes do mouseUp
        auto click = [&] (juce::ModifierKeys mods)
        {
            const auto before = juce::ModifierKeys::currentModifiers;
            const juce::Point<float> p (5.0f, 5.0f);
            const auto now = juce::Time::getCurrentTime();
            const juce::MouseEvent e (juce::Desktop::getInstance().getMainMouseSource(), p, mods, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f,
                                      button, button, now, p, now, 1, false);
            juce::ModifierKeys::currentModifiers = mods;
            button->mouseDown (e);
            juce::ModifierKeys::currentModifiers = {};
            button->mouseUp (e);
            juce::PopupMenu::dismissAllActiveMenus();
            juce::ModifierKeys::currentModifiers = before;
        };
        auto hasAB = [&] { return model.get().findMixer (mx)->findInsert (comp)->other.has_value(); };

        rep.check (button != nullptr, "o editor do efeito mostra o botão A/B"_t);

        if (button != nullptr)
        {
            click (juce::ModifierKeys (juce::ModifierKeys::rightButtonModifier));
            rep.check (! hasAB(), "clique direito no A/B abre o menu, sem trocar de lado"_t);
            click (juce::ModifierKeys (juce::ModifierKeys::leftButtonModifier));
            rep.check (hasAB(), "clique esquerdo no A/B troca de lado"_t);
        }
    }

    rep.check (! ab ("misturar").ok, "action desconhecida é recusada"_t);
}

} // namespace whynot::selftest
