// Autoteste de embaralhar as teclas (12/12; as fatias do beat trocam de ordem, o flip do sample):
// - pianoroll.transform shuffle: as notas trocam de tecla entre si sem sair do lugar no tempo; as teclas são as mesmas
//   (só a ordem muda), a força e a duração ficam com a nota; nunca devolve a mesma ordem;
// - a mesma seed repete; só as notas escolhidas trocam; o desfazer volta.

#include "SelfTestKit.h"

namespace whynot::selftest
{

void runNoteShuffleSelfTest (SelfTestContext& ctx)
{
    auto& rep = ctx.rep;
    auto& app = ctx.app;
    auto& model = ctx.model;

    rep.section ("Embaralhar as teclas no piano roll (12/12)"_t);
    app.run ("project.new");
    const auto ch = app.run ("channel.addSynth", args ({ { "name", "Fatias" } })).value["channel"].toString();
    rep.check (ch.isNotEmpty(), "canal do WHYNOT Synth"_t);

    if (ch.isEmpty())
        return;

    // oito "fatias" em colcheia, nas teclas 60 a 67 (como o fatiador põe), cada uma com uma força e uma duração
    juce::Array<juce::var> notes;

    for (int i = 0; i < 8; ++i)
    {
        auto n = noteVar (i * 0.5, 0.25 + 0.01 * i, 60 + i, false);
        n.getDynamicObject()->setProperty ("vel", 60 + 5 * i);
        notes.add (n);
    }

    app.run ("pianoroll.addNotes", args ({ { "channel", ch }, { "unit", "beats" }, { "notes", notes } }));

    struct Snap { int start, length, key, velocity, id; };
    const auto snap = [&]
    {
        std::vector<Snap> s;

        for (auto& n : *model.get().currentPatternPtr()->notesFor (ch))
            s.push_back ({ n.start, n.length, n.key, n.velocity, n.id });

        std::sort (s.begin(), s.end(), [] (auto& x, auto& y) { return x.start < y.start; });
        return s;
    };
    const auto keys = [] (const std::vector<Snap>& s)
    {
        juce::StringArray k;

        for (auto& n : s)
            k.add (juce::String (n.key));

        return k.joinIntoString (" ");
    };
    const auto before = snap();
    const auto shuffle = [&] (int seed, juce::Array<juce::var> ids = {})
    {
        auto o = args ({ { "channel", ch }, { "op", "shuffle" }, { "seed", seed } });

        if (! ids.isEmpty())
            o.getDynamicObject()->setProperty ("ids", ids);

        return app.run ("pianoroll.transform", o);
    };

    const auto res = shuffle (5);
    const auto after = snap();
    std::multiset<int> keysBefore, keysAfter;
    bool sameTiming = after.size() == before.size(), velocityFollows = true;

    for (size_t i = 0; i < after.size() && sameTiming; ++i)
    {
        sameTiming = after[i].start == before[i].start;
        keysBefore.insert (before[i].key);
        keysAfter.insert (after[i].key);

        // a força e a duração seguem a tecla (a fatia toda muda de lugar no tempo, só que pela tecla)
        for (auto& b : before)
            if (b.id == after[i].id)
                velocityFollows = velocityFollows && b.velocity == after[i].velocity && b.length == after[i].length;
    }

    rep.check (res.ok && sameTiming && keysBefore == keysAfter && keys (after) != keys (before),
               "as mesmas teclas em outra ordem, nos mesmos tempos ("_t + keys (after) + ")");
    rep.check (velocityFollows, "a força e a duração ficam com a nota"_t);

    app.run ("edit.undo");
    rep.check (keys (snap()) == keys (before), "desfazer volta a ordem"_t);

    shuffle (5);
    const auto again = keys (snap());
    app.run ("edit.undo");
    rep.check (again == keys (after), "a mesma seed repete"_t);

    // só as duas primeiras escolhidas: trocam entre si e as outras ficam
    shuffle (9, { before[0].id, before[1].id });
    const auto partial = snap();
    bool restKept = true;

    for (size_t i = 2; i < partial.size(); ++i)
        restKept = restKept && partial[i].key == before[i].key;

    rep.check (partial[0].key == 61 && partial[1].key == 60 && restKept, "só as escolhidas trocam ("_t + keys (partial) + ")");
    app.run ("project.new");
}

} // namespace whynot::selftest
