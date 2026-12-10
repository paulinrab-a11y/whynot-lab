// Autoteste do encaixe na escala ao tocar (08/12; docs/fl-x-whynot-2026-12.md item 8):
// - em Lá menor, com o encaixe ligado, Dó# vira Dó, Ré# vira Ré (empate: a de baixo) e Lá fica Lá, no Capture MIDI;
// - a soltura vai para a nota que soou, mesmo se a escala mudou entre apertar e soltar (nenhuma nota pendurada);
// - desligado, a nota passa como veio; live.setScaleSnap sem "on" alterna;
// - na paleta, "escala ao tocar" acha o comando; captura em escala-ao-tocar.png.

#include "SelfTestKit.h"
#include "../../ui/CommandPalette.h"
#include "../../ui/Theme.h"

namespace whynot::selftest
{

void runScaleSnapSelfTest (SelfTestContext& ctx)
{
    auto& rep = ctx.rep;
    auto& app = ctx.app;
    auto& model = ctx.model;

    rep.section ("Encaixar na escala ao tocar (pesquisa FL x WHYNOT, 08/12)"_t);

    app.run ("project.new");
    app.run ("project.setKey", args ({ { "root", "A" }, { "scale", "minor" } }));
    const auto ch = app.run ("channel.addSynth").value["channel"].toString();

    auto capturedKeys = [&] (std::initializer_list<int> keys)
    {
        app.clearCapture();

        for (int key : keys)
        {
            app.liveNote (ch, key, 100, true);
            app.liveNote (ch, key, 0, false);
        }

        juce::StringArray out;
        app.run ("pattern.add");

        if (app.run ("record.captureMidi", args ({ { "channel", ch } })).ok)
            if (const auto* pat = model.get().currentPatternPtr())
                if (const auto* notes = pat->notesFor (ch))
                    for (auto& n : *notes)
                        out.add (juce::String (n.key));

        return out.joinIntoString (" ");
    };

    const auto on = app.run ("live.setScaleSnap", args ({ { "on", true } }));
    const auto snapped = capturedKeys ({ 61, 63, 69 });
    rep.check (ch.isNotEmpty() && on.ok && (bool) on.value["on"] && snapped == "60 62 69",
               "em Lá menor, Dó# (61), Ré# (63) e Lá (69) saem "_t + snapped + " (esperado 60 62 69: o empate cai para baixo)");

    // apertar em Lá menor, trocar para Dó# maior, soltar: a soltura vai para a nota que soou (Dó), não para a tecla
    app.clearCapture();
    app.liveNote (ch, 61, 100, true);
    app.run ("project.setKey", args ({ { "root", "C#" }, { "scale", "major" } }));
    app.liveNote (ch, 61, 0, false);
    app.run ("pattern.add");
    const auto held = app.run ("record.captureMidi", args ({ { "channel", ch } }));
    const auto* pat = model.get().currentPatternPtr();
    const auto* notes = pat != nullptr ? pat->notesFor (ch) : nullptr;
    rep.check (held.ok && notes != nullptr && notes->size() == 1 && (*notes)[0].key == 60 && (*notes)[0].length > 0,
               "a escala mudou com a tecla apertada: a nota que soou (Dó) é a que solta, sem ficar pendurada"_t);

    app.run ("project.setKey", args ({ { "root", "A" }, { "scale", "minor" } }));
    const auto toggled = app.run ("live.setScaleSnap");
    const auto plain = capturedKeys ({ 61, 63 });
    rep.check (toggled.ok && ! (bool) toggled.value["on"] && ! app.liveScaleSnap() && plain == "61 63",
               "sem \"on\", o comando alterna; desligado, as notas passam como vieram ("_t + plain + ")");

    // a tela: o comando na paleta (Ctrl+Shift+P), achado por "escala ao tocar"
    {
        theme::LookAndFeel laf;
        juce::Component stage;   // fora da área de trabalho: não rouba o foco de ninguém
        stage.setLookAndFeel (&laf);
        stage.setSize (1280, 420);
        CommandPalette palette (app);
        stage.addChildComponent (palette);
        palette.open();
        palette.setQuery ("escala ao tocar");
        bool found = false;

        for (int i = 0; i < palette.numResults(); ++i)
            found = found || palette.resultId (i) == "live.setScaleSnap";

        const auto png = ctx.work.getChildFile ("escala-ao-tocar.png");
        const auto image = juce::SoftwareImageType().convert (stage.createComponentSnapshot (stage.getLocalBounds(), true, 1.0f));
        png.deleteFile();
        bool saved = false;

        if (juce::FileOutputStream out (png); out.openedOk())
            saved = juce::PNGImageFormat().writeImageToStream (image, out);

        rep.check (found && saved, "na paleta, \"escala ao tocar\" acha o comando; captura em escala-ao-tocar.png"_t);
        stage.removeChildComponent (&palette);
        stage.setLookAndFeel (nullptr);
    }

    app.run ("project.new");
}

} // namespace whynot::selftest
