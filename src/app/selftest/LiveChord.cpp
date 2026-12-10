// Autoteste do nome do acorde ao vivo (10/12; docs/pesquisa-comunidade-2026-12.md item 42): as teclas apertadas
// (teclado do computador, live.note, controlador MIDI) viram o nome do acorde no visor do transporte, no lugar da
// POSIÇÃO enquanto estão apertadas. Captura sem janela (acorde-ao-vivo.png).

#include "SelfTestKit.h"
#include "../../ideas/Analysis.h"
#include "../../ui/Theme.h"
#include "../../ui/TransportBar.h"

namespace whynot::selftest
{

void runLiveChordSelfTest (SelfTestContext& ctx)
{
    auto& rep = ctx.rep;
    auto& app = ctx.app;

    rep.section ("Nome do acorde ao vivo (pesquisa da comunidade, 10/12)"_t);

    // a conta pura
    rep.check (ideas::liveChordName ({ 60, 64, 67 }, false) == "C" && ideas::liveChordName ({ 57, 60, 64 }, false) == "Am"
                   && ideas::liveChordName ({ 60, 64 }, false).empty() && ideas::liveChordName ({ 60, 72, 64 }, false).empty(),
               "Dó-Mi-Sol = C, Lá-Dó-Mi = Am; duas notas (mesmo com oitava) não são acorde"_t);
    const auto seventh = juce::String (ideas::liveChordName ({ 60, 64, 67, 70 }, false));
    const auto inverted = juce::String (ideas::liveChordName ({ 52, 60, 67 }, false));
    rep.check (seventh == "C7" && inverted == "C/E", "com sétima e invertido: "_t + seventh + " e " + inverted);

    // pelo app: as notas ao vivo
    app.run ("project.new");
    auto press = [&app] (int key, bool on) { app.run ("live.note", args ({ { "key", key }, { "on", on } })); };

    for (int k : { 57, 60, 64 })
        press (k, true);

    const auto held = app.liveChordName();
    press (64, false);
    const auto twoLeft = app.liveChordName();
    press (57, false);
    press (60, false);
    rep.check (held == "Am" && twoLeft.isEmpty() && app.liveChordName().isEmpty(),
               "live.note Lá, Dó, Mi = Am; soltou uma, some ("_t + held + ")");

    // o visor
    theme::LookAndFeel laf;
    juce::Component host;   // fora da área de trabalho: não rouba o foco de ninguém
    host.setLookAndFeel (&laf);
    host.setSize (1400, 56);
    TransportBar bar (app);
    host.addAndMakeVisible (bar);
    bar.setBounds (host.getLocalBounds());
    bar.refresh (ctx.model.get());

    for (int k : { 53, 57, 60, 64 })
        press (k, true);

    bar.tick();
    const auto shown = bar.positionText();
    const auto png = ctx.work.getChildFile ("acorde-ao-vivo.png");
    const auto image = juce::SoftwareImageType().convert (host.createComponentSnapshot (host.getLocalBounds(), true, 1.0f));
    png.deleteFile();
    bool saved = false;

    if (juce::FileOutputStream out (png); out.openedOk())
        saved = juce::PNGImageFormat().writeImageToStream (image, out);

    for (int k : { 53, 57, 60, 64 })
        press (k, false);

    bar.tick();
    rep.check (shown == "Fmaj7" && bar.positionText() == "1.1.1",
               "o visor mostra o acorde ("_t + shown + ") e volta para a posição ao soltar ("_t + bar.positionText() + ")");
    rep.check (saved, "captura do visor com o acorde (acorde-ao-vivo.png)"_t);
    host.removeChildComponent (&bar);
    host.setLookAndFeel (nullptr);
}

} // namespace whynot::selftest
