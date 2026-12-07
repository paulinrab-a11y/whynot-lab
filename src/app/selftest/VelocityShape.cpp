// Autoteste da forma da força no piano roll (07/12; docs/fl-x-whynot-2026-12.md):
// - pianoroll.transform op=velocity: up (crescendo), down, wave (onda no período) e random, a partir da nota mais forte;
//   feita de novo não muda nada; só a seleção; forma e período errados recusados sem mexer; desfazer num passo;
// - o caminho do menu Editar (runTransform) e a captura da raia de força com a onda no hi-hat.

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
        std::stable_sort (notes.begin(), notes.end(), [] (const Note& a, const Note& b) { return a.start < b.start; });
        return notes;
    }

    juce::String forces (const std::vector<Note>& notes)
    {
        juce::StringArray s;

        for (auto& n : notes)
            s.add (juce::String (n.velocity));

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

void runVelocityShapeSelfTest (SelfTestContext& ctx)
{
    auto& rep = ctx.rep;
    auto& app = ctx.app;
    auto& model = ctx.model;

    rep.section ("Forma da força no piano roll (pesquisa FL x WHYNOT, 07/12)"_t);

    app.run ("project.new");
    const auto ch = app.run ("channel.addSynth", args ({ { "name", "Hat" } })).value["channel"].toString();
    rep.check (ch.isNotEmpty(), "um canal de instrumento"_t);

    if (ch.isEmpty())
        return;

    const auto shapeOf = [&] (const char* shape, double amount, const char* rate = "1/4", juce::var ids = {})
    {
        auto a = args ({ { "channel", ch }, { "op", "velocity" }, { "shape", shape }, { "amount", amount }, { "rate", rate }, { "seed", 7 } });

        if (! ids.isVoid())
            a.getDynamicObject()->setProperty ("ids", ids);

        return app.run ("pianoroll.transform", a);
    };

    // 8 colcheias de força 110 (o noteVar do kit) (0, 480, ... 3360)
    {
        juce::Array<juce::var> list;

        for (int i = 0; i < 8; ++i)
            list.add (noteVar (i * 0.5, 0.25, 42, false));

        addNotes (app, ch, list);
    }

    auto res = shapeOf ("up", 0.6);
    auto notes = notesIn (model.get(), ch);
    bool rising = notes.size() == 8;

    for (size_t i = 1; i < notes.size(); ++i)
        rising = rising && notes[i].velocity > notes[i - 1].velocity;

    rep.check (res.ok && rising && notes.front().velocity == 44 && notes.back().velocity == 110,
               "subindo: de 44 a 110 ("_t + forces (notes) + ")" + (res.ok ? juce::String() : ": " + res.error));

    res = shapeOf ("up", 0.6);
    rep.check (res.ok && (int) res.value["changed"] == 0, "feita de novo, a mesma forma não muda nada"_t);

    app.run ("edit.undo");
    rep.check (forces (notesIn (model.get(), ch)) == "110 110 110 110 110 110 110 110", "desfazer volta as forças num passo"_t);

    shapeOf ("down", 0.6);
    notes = notesIn (model.get(), ch);
    rep.check (notes.front().velocity == 110 && notes.back().velocity == 44, "descendo: de 110 a 44"_t);

    // onda de 1 tempo (960): forte em cada tempo, fraca no contratempo
    app.run ("edit.undo");
    shapeOf ("wave", 0.5);
    rep.check (forces (notesIn (model.get(), ch)) == "110 55 110 55 110 55 110 55", "onda de um tempo: forte no tempo, metade no contratempo"_t);

    // ao acaso com semente: dentro da faixa, variado, e a mesma semente dá o mesmo resultado
    app.run ("edit.undo");
    shapeOf ("random", 0.4);
    notes = notesIn (model.get(), ch);
    const auto firstRandom = forces (notes);
    bool inRange = notes.size() == 8;
    std::set<int> distinct;

    for (auto& n : notes)
    {
        inRange = inRange && n.velocity >= 66 && n.velocity <= 110;
        distinct.insert (n.velocity);
    }

    app.run ("edit.undo");
    shapeOf ("random", 0.4);
    rep.check (inRange && distinct.size() > 3 && forces (notesIn (model.get(), ch)) == firstRandom,
               "ao acaso: entre 66 e 110, variado, e a mesma semente repete ("_t + firstRandom + ")");

    // só a seleção
    app.run ("edit.undo");
    notes = notesIn (model.get(), ch);
    shapeOf ("up", 0.5, "1/4", juce::Array<juce::var> { notes[0].id, notes[1].id });
    rep.check (forces (notesIn (model.get(), ch)) == "55 110 110 110 110 110 110 110", "só as notas selecionadas mudam"_t);

    // pedidos errados: nada muda
    const auto before = forces (notesIn (model.get(), ch));
    rep.check (! shapeOf ("zigzag", 0.5).ok && ! shapeOf ("wave", 0.5, "1/5").ok && forces (notesIn (model.get(), ch)) == before,
               "forma e período desconhecidos: recusados sem mexer"_t);

    // a tela: o menu (runTransform) num rolo de hi-hat de 1/16, onda de meio tempo, com a raia de força na captura
    theme::LookAndFeel laf;
    juce::Component host;   // fora da área de trabalho: não rouba o foco de ninguém
    host.setLookAndFeel (&laf);
    host.setSize (1400, 700);
    {
        app.run ("pianoroll.clear", args ({ { "channel", ch } }));
        juce::Array<juce::var> list;

        for (int i = 0; i < 32; ++i)
            list.add (noteVar (i * 0.25, 0.25, 42, false));

        addNotes (app, ch, list);

        PianoRoll roll (app);
        host.addAndMakeVisible (roll);
        roll.setBounds (host.getLocalBounds());
        roll.setChannel (ch);
        roll.refresh (model.get());

        juce::String status;
        roll.getGrid().onStatus = [&status] (const juce::String& s, bool) { status = s; };
        roll.getGrid().runTransform ("velocity", 0.5, args ({ { "shape", "wave" }, { "rate", "1/8" } }));
        roll.refresh (model.get());
        notes = notesIn (model.get(), ch);
        rep.check (notes.size() == 32 && notes[0].velocity == 110 && notes[1].velocity == 55 && notes[2].velocity == 110
                       && status.contains ("força"),
                   "pela tela: onda de meio tempo no hi-hat ("_t + status + ")");
        rep.check (savePng (roll, ctx.work.getChildFile ("forma-forca.png")), "captura da raia de força com a onda (forma-forca.png)"_t);
        host.removeChildComponent (&roll);
    }
    host.setLookAndFeel (nullptr);
    app.run ("project.new");
}

} // namespace whynot::selftest
