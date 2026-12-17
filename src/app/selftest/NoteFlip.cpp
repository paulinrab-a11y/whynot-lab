// Autoteste de espelhar e limitar a uma faixa (08/12; docs/fl-x-whynot-2026-12.md item 9):
// - pianoroll.transform op=flip: axis keys (a grave vira a aguda, em torno do meio) e time (de trás para frente);
// - op=limit: as notas fora de low..high mudam de oitava até caber; faixa menor que uma oitava é recusada;
// - só as notas escolhidas (ids) mudam; desfazer volta num passo;
// - o menu Editar ganha os itens e a tela espelha pelo runTransform, com captura sem janela (espelhar-piano.png).

#include "SelfTestKit.h"
#include "../../ui/PianoRoll.h"
#include "../../ui/Theme.h"

namespace whynot::selftest
{

namespace
{
    std::vector<Note> sortedNotes (const Project& p, const juce::String& channel)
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
            s.add (juce::String (n.key) + "@" + juce::String (n.start));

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
            return juce::PNGImageFormat().writeImageToStream (image, out);

        return false;
    }
}

void runNoteFlipSelfTest (SelfTestContext& ctx)
{
    auto& rep = ctx.rep;
    auto& app = ctx.app;
    auto& model = ctx.model;

    rep.section ("Espelhar e limitar a uma faixa (pesquisa FL x WHYNOT, 08/12)"_t);

    app.run ("project.new");
    const auto ch = app.run ("channel.addSynth").value["channel"].toString();
    rep.check (ch.isNotEmpty(), "um canal de instrumento para espelhar"_t);

    if (ch.isEmpty())
        return;

    auto transform = [&] (std::initializer_list<std::pair<const char*, juce::var>> extra)
    {
        auto a = args ({ { "channel", ch } });

        for (auto& [k, v] : extra)
            a.getDynamicObject()->setProperty (k, v);

        return app.run ("pianoroll.transform", a);
    };

    addNotes (app, ch, { noteVar (0.0, 1.0, 60, false), noteVar (1.0, 1.0, 64, false), noteVar (2.0, 2.0, 67, false) });
    const auto original = describe (sortedNotes (model.get(), ch));

    auto r = transform ({ { "op", "flip" } });
    auto now = describe (sortedNotes (model.get(), ch));
    rep.check (r.ok && (int) r.value["changed"] == 3 && now == "67@0 63@960 60@1920",
               "espelhar as teclas: 60 64 67 viram 67 63 60, em torno do meio ("_t + now + ")");

    app.run ("edit.undo");
    rep.check (describe (sortedNotes (model.get(), ch)) == original, "desfazer volta as teclas num passo"_t);

    r = transform ({ { "op", "flip" }, { "axis", "time" } });
    now = describe (sortedNotes (model.get(), ch));
    rep.check (r.ok && now == "67@0 64@1920 60@2880",
               "espelhar no tempo: a frase toca de trás para frente no mesmo trecho ("_t + now + ")");
    app.run ("edit.undo");

    // só as escolhidas: as duas primeiras espelham entre si, a terceira fica
    {
        const auto notes = sortedNotes (model.get(), ch);
        juce::Array<juce::var> ids { notes[0].id, notes[1].id };
        r = transform ({ { "op", "flip" }, { "ids", ids } });
        now = describe (sortedNotes (model.get(), ch));
        rep.check (r.ok && now == "64@0 60@960 67@1920", "com seleção, só as notas escolhidas espelham ("_t + now + ")");
        app.run ("edit.undo");
    }

    addNotes (app, ch, { noteVar (4.0, 1.0, 36, false), noteVar (5.0, 1.0, 85, false) });
    r = transform ({ { "op", "limit" }, { "low", 60 }, { "high", 71 } });
    now = describe (sortedNotes (model.get(), ch));
    rep.check (r.ok && (int) r.value["changed"] == 2 && now == "60@0 64@960 67@1920 60@3840 61@4800",
               "limitar a Dó4..Si4: o 36 sobe duas oitavas, o 85 desce duas, o resto fica ("_t + now + ")");

    const auto before = describe (sortedNotes (model.get(), ch));
    const bool narrow = ! transform ({ { "op", "limit" }, { "low", 60 }, { "high", 65 } }).ok;
    const bool badAxis = ! transform ({ { "op", "flip" }, { "axis", "diagonal" } }).ok;
    rep.check (narrow && badAxis && describe (sortedNotes (model.get(), ch)) == before,
               "faixa menor que uma oitava e eixo desconhecido são recusados sem mexer em nada"_t);

    // a tela: o menu Editar com os itens novos e o espelhar pelo caminho da tela
    {
        theme::LookAndFeel laf;
        juce::Component host;   // fora da área de trabalho: não rouba o foco de ninguém
        host.setLookAndFeel (&laf);
        host.setSize (1400, 700);
        PianoRoll roll (app);
        host.addAndMakeVisible (roll);
        roll.setBounds (host.getLocalBounds());
        roll.setChannel (ch);
        roll.refresh (model.get());

        roll.getGrid().runTransform ("flip", 0.5, args ({ { "axis", "keys" } }));
        roll.refresh (model.get());
        now = describe (sortedNotes (model.get(), ch));
        rep.check (now == "67@0 63@960 60@1920 67@3840 66@4800" && roll.makeEditMenu().getNumItems() == 29,   // 17 + o Passo a passo (#15), a Forma da força (#16), o Quantizar com força (10/12) meia velocidade, dobro, duração igual, rarear, embaralhar, cortar sobreposições, Note repeat e Release da nota (12/12), Virar acorde (23/12)
                   "pela tela: Editar > Espelhar (sem seleção, todas entre 60 e 67) e o menu com os 3 itens novos ("_t + now + ")");
        rep.check (savePng (roll, ctx.work.getChildFile ("espelhar-piano.png")), "captura do piano roll espelhado (espelhar-piano.png)"_t);
        host.removeChildComponent (&roll);
        host.setLookAndFeel (nullptr);
    }

    app.run ("project.new");
}

} // namespace whynot::selftest
