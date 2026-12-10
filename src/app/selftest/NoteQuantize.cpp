// Autoteste de quantizar com força no piano roll (10/12; docs/fl-x-whynot-2026-12.md 2.2):
// - pianoroll.transform op=quantize: metade do caminho (50 %), encaixe de vez (100 %), de novo não muda nada,
//   o fim junto (ends), só a seleção, grade errada recusada sem mexer, desfazer num passo;
// - o caminho do menu Editar (runTransform) e a captura do piano roll.

#include "SelfTestKit.h"
#include "../../model/NoteTools.h"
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
        std::stable_sort (notes.begin(), notes.end(), [] (const Note& a, const Note& b) { return a.start < b.start; });
        return notes;
    }

    // "início+duração" de cada nota, em ticks
    juce::String times (const std::vector<Note>& notes)
    {
        juce::StringArray s;

        for (auto& n : notes)
            s.add (juce::String (n.start) + "+" + juce::String (n.length));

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

void runNoteQuantizeSelfTest (SelfTestContext& ctx)
{
    auto& rep = ctx.rep;
    auto& app = ctx.app;
    auto& model = ctx.model;

    rep.section ("Quantizar com força no piano roll (pesquisa FL x WHYNOT, 10/12)"_t);

    // a função pura: 100 ticks numa grade de 240 vai para 0 com força 1 e para 50 com força 0,5
    {
        std::vector<Note> list (1);
        list[0].start = 100;
        list[0].length = 100;
        rep.check (notetools::quantize (list, {}, 240, 0.5f, false) == 1 && list[0].start == 50 && list[0].length == 100,
                   "quantize: metade do caminho, a duração fica"_t);
        rep.check (notetools::quantize (list, {}, 240, 1.0f, true) == 1 && list[0].start == 0 && list[0].length == 240,
                   "quantize com o fim: 0+240"_t);
        list[0].length = 20;   // fim em 20 vai para 0: a nota fica com 1/4 da grade, não some
        rep.check (notetools::quantize (list, {}, 240, 1.0f, true) == 1 && list[0].length == 60, "nota curta não some: fica com 1/4 da grade"_t);
    }

    app.run ("project.new");
    const auto ch = app.run ("channel.addSynth", args ({ { "name", "Keys" } })).value["channel"].toString();
    rep.check (ch.isNotEmpty(), "um canal de instrumento"_t);

    if (ch.isEmpty())
        return;

    const auto quant = [&] (double strength, const char* rate = "1/16", bool ends = false, juce::var ids = {})
    {
        auto a = args ({ { "channel", ch }, { "op", "quantize" }, { "amount", strength }, { "rate", rate }, { "ends", ends } });

        if (! ids.isVoid())
            a.getDynamicObject()->setProperty ("ids", ids);

        return app.run ("pianoroll.transform", a);
    };

    // duas notas tocadas fora da grade: 48+192 e 1056+288 (em ticks, 960 por tempo)
    addNotes (app, ch, { noteVar (0.05, 0.2, 60, false), noteVar (1.1, 0.3, 64, false) });
    const auto original = times (notesIn (model.get(), ch));
    rep.check (original == "48+192 1056+288", "as notas tocadas fora da grade ("_t + original + ")");

    auto res = quant (0.5);
    rep.check (res.ok && (int) res.value["changed"] == 2 && times (notesIn (model.get(), ch)) == "24+192 1008+288",
               "50 %: metade do caminho, a duração fica ("_t + times (notesIn (model.get(), ch)) + ")");

    app.run ("edit.undo");
    rep.check (times (notesIn (model.get(), ch)) == original, "desfazer volta as notas num passo"_t);

    res = quant (1.0);
    rep.check (res.ok && times (notesIn (model.get(), ch)) == "0+192 960+288", "100 %: encaixa de vez ("_t + times (notesIn (model.get(), ch)) + ")");
    res = quant (1.0);
    rep.check (res.ok && (int) res.value["changed"] == 0, "de novo: nada muda (as notas já estão na grade)"_t);

    const auto reset = [&]
    {
        app.run ("pianoroll.clear", args ({ { "channel", ch } }));
        addNotes (app, ch, { noteVar (0.05, 0.2, 60, false), noteVar (1.1, 0.3, 64, false) });
    };

    reset();
    res = quant (1.0, "1/16", true);
    rep.check (res.ok && times (notesIn (model.get(), ch)) == "0+240 960+480", "início e fim na grade ("_t + times (notesIn (model.get(), ch)) + ")");

    reset();
    res = quant (1.0, "1/4", false, juce::Array<juce::var> { notesIn (model.get(), ch)[1].id });
    rep.check (res.ok && times (notesIn (model.get(), ch)) == "48+192 960+288", "só a nota selecionada, na grade de 1/4"_t);

    // pedidos errados: nada muda
    const auto before = times (notesIn (model.get(), ch));
    rep.check (! quant (1.0, "1/5").ok && times (notesIn (model.get(), ch)) == before, "grade desconhecida: recusada sem mexer"_t);

    // a tela: o caminho do menu Editar
    theme::LookAndFeel laf;
    juce::Component host;   // fora da área de trabalho: não rouba o foco de ninguém
    host.setLookAndFeel (&laf);
    host.setSize (1400, 700);
    {
        app.run ("edit.undo");
        PianoRoll roll (app);
        host.addAndMakeVisible (roll);
        roll.setBounds (host.getLocalBounds());
        roll.setChannel (ch);
        roll.refresh (model.get());

        juce::String status;
        roll.getGrid().onStatus = [&status] (const juce::String& s, bool) { status = s; };
        roll.getGrid().runTransform ("quantize", 0.75, args ({ { "rate", "1/16" }, { "ends", false } }));
        roll.refresh (model.get());
        rep.check (times (notesIn (model.get(), ch)) == "12+192 984+288" && status.contains ("puxadas"),
                   "pela tela, 75 %: "_t + times (notesIn (model.get(), ch)) + " (" + status + ")");
        rep.check (savePng (roll, ctx.work.getChildFile ("quantizar-forca.png")), "captura do piano roll (quantizar-forca.png)"_t);
        host.removeChildComponent (&roll);
    }
    host.setLookAndFeel (nullptr);
    app.run ("project.new");
}

} // namespace whynot::selftest
