// Autoteste da gravação passo a passo (07/12; docs/fl-x-whynot-2026-12.md):
// - desligada, tocar não põe nota; pianoroll.stepRecord liga no canal, com o cursor e o passo;
// - cada nota tocada ao vivo (live.note: o mesmo caminho do controlador e do teclado-piano) entra no cursor e ele anda
//   um passo; teclas apertadas juntas viram acorde no mesmo passo; a força vem do teclado; Ctrl+Z tira a última;
// - pedidos errados recusados; o item do menu Editar marcado e a captura do piano roll com o cursor laranja.

#include "SelfTestKit.h"
#include "../../ui/PianoRoll.h"
#include "../../ui/Theme.h"

namespace whynot::selftest
{

namespace
{
    std::vector<Note> notesIn (const Project& p, const juce::String& channel)
    {
        const auto* pat = p.currentPatternPtr();
        const auto* list = pat != nullptr ? pat->notesFor (channel) : nullptr;
        auto notes = list != nullptr ? *list : std::vector<Note>();
        std::stable_sort (notes.begin(), notes.end(), [] (const Note& a, const Note& b) { return a.start != b.start ? a.start < b.start : a.key < b.key; });
        return notes;
    }

    juce::String describe (const std::vector<Note>& notes)
    {
        juce::StringArray s;

        for (auto& n : notes)
            s.add (juce::String (n.start) + ":" + juce::String (n.key));

        return s.joinIntoString (" ");
    }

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

void runStepRecordSelfTest (SelfTestContext& ctx)
{
    auto& rep = ctx.rep;
    auto& app = ctx.app;
    auto& model = ctx.model;

    rep.section ("Gravação passo a passo (pesquisa FL x WHYNOT, 07/12)"_t);

    app.run ("project.new");
    const auto ch = app.run ("channel.addSynth", args ({ { "name", "Teclas" } })).value["channel"].toString();
    rep.check (ch.isNotEmpty(), "um canal de instrumento"_t);

    if (ch.isEmpty())
        return;

    const auto play = [&app] (int key, bool on, int velocity = 100)
    {
        app.run ("live.note", args ({ { "key", key }, { "on", on }, { "velocity", velocity } }));
    };

    // desligada: tocar não põe nota
    app.run ("midi.setLiveChannel", args ({ { "channel", ch } }));
    play (60, true);
    play (60, false);
    rep.check (notesIn (model.get(), ch).empty() && ! app.stepRecord().on, "desligada: tocar não põe nota no piano roll"_t);

    auto res = app.run ("pianoroll.stepRecord", args ({ { "on", true }, { "channel", ch }, { "at", 0 }, { "length", 240 } }));
    rep.check (res.ok && (bool) res.value["on"] && (int) res.value["at"] == 0 && (int) res.value["length"] == 240
                   && res.value["channel"].toString() == ch,
               "ligada no canal, cursor no 0 e passo de 1/16"_t + (res.ok ? juce::String() : ": " + res.error));

    // uma nota, um acorde (64 e 67 juntos) e uma nota fraca
    play (60, true);
    play (60, false);
    play (64, true);
    play (67, true);
    play (64, false);
    play (67, false);
    play (62, true, 70);
    play (62, false);

    auto notes = notesIn (model.get(), ch);
    bool lengths = notes.size() == 4;

    for (auto& n : notes)
        lengths = lengths && n.length == 240;

    rep.check (describe (notes) == "0:60 240:64 240:67 480:62" && lengths && app.stepRecord().at == 720,
               "nota, acorde e nota: "_t + describe (notes) + ", o cursor em " + juce::String (app.stepRecord().at));
    rep.check (notes.size() == 4 && notes[3].velocity == 70 && notes[0].velocity == 100, "a força vem do teclado (100 e 70)"_t);

    app.run ("edit.undo");
    rep.check (describe (notesIn (model.get(), ch)) == "0:60 240:64 240:67", "Ctrl+Z tira só a última nota"_t);

    // pedidos errados: nada muda
    const auto before = app.stepRecord();
    const bool refused = ! app.run ("pianoroll.stepRecord", args ({ { "length", 0 } })).ok
                      && ! app.run ("pianoroll.stepRecord", args ({ { "channel", "ch_nao" } })).ok;
    rep.check (refused && app.stepRecord().at == before.at && app.stepRecord().length == before.length && app.stepRecord().on,
               "passo zero e canal errado: recusados sem mexer"_t);

    // a tela: o item marcado no menu Editar e o cursor laranja
    theme::LookAndFeel laf;
    juce::Component host;   // fora da área de trabalho: não rouba o foco de ninguém
    host.setLookAndFeel (&laf);
    host.setSize (1400, 700);
    {
        PianoRoll roll (app);
        host.addAndMakeVisible (roll);
        roll.setBounds (host.getLocalBounds());
        roll.setChannel (ch);
        roll.refresh (model.get());

        bool ticked = false;
        const auto menu = roll.makeEditMenu();

        for (juce::PopupMenu::MenuItemIterator it (menu); it.next();)
            ticked = ticked || (it.getItem().itemID == 15 && it.getItem().isTicked);

        rep.check (ticked, "o item \"Gravar passo a passo\" do menu Editar aparece marcado"_t);
        rep.check (savePng (roll, ctx.work.getChildFile ("passo-a-passo.png")), "captura do piano roll com o cursor laranja (passo-a-passo.png)"_t);

        // desligar pela tela; tocar não põe mais nota
        roll.toggleStepRecord (false);
        play (65, true);
        play (65, false);
        rep.check (! app.stepRecord().on && notesIn (model.get(), ch).size() == 3, "desligada pelo menu: tocar não põe mais nota"_t);
        host.removeChildComponent (&roll);
    }
    host.setLookAndFeel (nullptr);
    app.run ("project.new");
}

} // namespace whynot::selftest
