// Autoteste (leva 46): a tecla do piano roll acende enquanto a nota soa. Queixa de um usuário real (vídeo do Paulo):
// tocando um VSTi pelo teclado do computador no piano roll, nada aparecia no teclado de piano à esquerda; só o clique
// na tecla acendia. Agora acendem as teclas tocadas ao vivo no canal (teclado-piano e teclado MIDI passam pelo mesmo
// liveNote) e as notas do padrão que a agulha está tocando.

#include "SelfTestKit.h"
#include "../../ui/PianoRoll.h"
#include "../../ui/Theme.h"

namespace whynot::selftest
{

void runPianoKeysLitSelfTest (SelfTestContext& ctx)
{
    auto& rep = ctx.rep;
    auto& app = ctx.app;
    auto& model = ctx.model;

    rep.section ("Piano roll: a tecla acende enquanto a nota soa (leva 46)"_t);

    app.run ("project.new");
    const auto synth = app.run ("channel.addSynth").value["channel"].toString();
    addNotes (app, synth, { noteVar (0.0, 1.0, 67, false) });   // um Sol de 1 tempo no começo do padrão
    app.setLiveChannel (synth);

    juce::Component host;
    host.setSize (1200, 640);
    PianoRoll roll (app);
    host.addAndMakeVisible (roll);
    roll.setBounds (host.getLocalBounds());
    roll.setChannel (synth);
    roll.refresh (model.get());

    PianoRollGrid* grid = nullptr;

    for (auto* c : roll.getChildren())
        if (auto* g = dynamic_cast<PianoRollGrid*> (c))
            grid = g;

    if (grid == nullptr)
    {
        rep.check (false, "o piano roll tem a grade"_t);
        return;
    }

    // a cor no meio da linha da tecla, na ponta esquerda do teclado (longe do nome da tecla)
    auto isLit = [&] (int key)
    {
        const auto image = grid->createComponentSnapshot (grid->getLocalBounds(), true, 1.0f);
        const int y = juce::roundToInt (grid->pointAt (0.0, key).y);
        return juce::isPositiveAndBelow (y, image.getHeight()) && image.getPixelAt (3, y).getARGB() == theme::colour::signal.getARGB();
    };
    auto inView = [&] (int key) { const float y = grid->pointAt (0.0, key).y; return y > 40.0f && y < (float) grid->getHeight() - 140.0f; };

    // uma tecla branca que esteja na vista: um Dó
    int live = -1;

    for (int key = 48; key <= 84 && live < 0; key += 12)
        if (inView (key))
            live = key;

    const bool before = live >= 0 && ! isLit (live);
    app.liveNote ({}, live, 100, true);   // o teclado-piano e o teclado MIDI chegam aqui
    grid->refreshLitKeys();
    const bool held = live >= 0 && isLit (live);
    app.liveNote ({}, live, 0, false);
    grid->refreshLitKeys();
    const bool released = live >= 0 && ! isLit (live);
    rep.check (before && held && released, "tocar ao vivo no canal do piano roll acende a tecla e soltar apaga (tecla "_t + juce::String (live)
                                               + (held ? ": acesa" : ": não acendeu") + (released ? ", apagou)" : ", ficou acesa)"));

    // o play do padrão: o Sol acende enquanto a agulha está dentro da nota, e apaga depois dela
    const bool visible = inView (67);
    grid->setPlayhead (ticksPerBeat / 2.0);
    grid->refreshLitKeys();
    const bool playing = isLit (67);
    grid->setPlayhead (2.0 * ticksPerBeat);
    grid->refreshLitKeys();
    const bool after = ! isLit (67);
    grid->setPlayhead (-1.0);
    rep.check (visible && playing && after, "tocando o padrão, a tecla da nota acende enquanto a agulha passa nela e apaga depois"_t
                                               + (playing ? juce::String() : juce::String (" (não acendeu)")) + (after ? juce::String() : juce::String (" (ficou acesa)")));

    host.removeChildComponent (&roll);
    app.run ("project.new");
}

} // namespace whynot::selftest
