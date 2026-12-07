// Autoteste do limpar projeto (07/12; docs/pesquisa-comunidade-2026-12.md, "limpar projeto"):
// - project.cleanup tira canal sem passo/nota/bloco/curva, padrão vazio fora da playlist (o atual fica) e trilha de
//   mixer sem nada entrando (em cadeia: a que só recebia de outra que saiu também sai); o que é usado fica;
// - a prévia (dryRun) lista sem mexer; tudo sai num passo de desfazer; projeto limpo dá total 0.

#include "SelfTestKit.h"

namespace whynot::selftest
{

namespace
{
    bool listed (const juce::var& list, const juce::String& id)
    {
        if (const auto* a = list.getArray())
            for (auto& v : *a)
                if (v["id"].toString() == id)
                    return true;

        return false;
    }
}

void runCleanupSelfTest (SelfTestContext& ctx)
{
    auto& rep = ctx.rep;
    auto& app = ctx.app;
    auto& model = ctx.model;
    auto P = [&model]() -> const Project& { return model.get(); };

    rep.section ("Limpar o projeto (pesquisa da comunidade, 07/12)"_t);

    app.run ("project.new");
    const auto firstPattern = P().currentPattern;

    // A com passos, B com notas, C sem nada (sai, com a trilha automática dele)
    auto addSynth = [&app] (const char* name) { return app.run ("channel.addSynth", args ({ { "name", name } })).value; };
    const auto a = addSynth ("Usa passos"), b = addSynth ("Usa notas"), c = addSynth ("Sobrou");
    const auto chA = a["channel"].toString(), chB = b["channel"].toString(), chC = c["channel"].toString();
    const auto mixC = c["mixerTrack"].toString();
    app.run ("steps.setGrid", args ({ { "channel", chA }, { "grid", "x...x..." } }));
    app.run ("pianoroll.addNotes", args ({ { "channel", chB }, { "notes", juce::Array<juce::var> { args ({ { "t", 0 }, { "len", 240 }, { "key", 60 } }) } } }));

    // um padrão vazio que não está na playlist (sai); o atual volta a ser o primeiro
    const auto emptyPattern = app.run ("pattern.add", args ({ { "name", "Vazio" } })).value["pattern"].toString();
    app.run ("pattern.select", args ({ { "pattern", firstPattern } }));

    // trilhas: "Bus" recebe o A (fica); "Cadeia" só recebe da "Sobra" sem entrada (as duas saem)
    const auto bus = app.run ("mixer.addTrack", args ({ { "name", "Bus" } })).value["track"].toString();
    const auto chain = app.run ("mixer.addTrack", args ({ { "name", "Cadeia" } })).value["track"].toString();
    const auto spare = app.run ("mixer.addTrack", args ({ { "name", "Sobra" } })).value["track"].toString();
    app.run ("channel.setOutput", args ({ { "channel", chA }, { "track", bus } }));
    app.run ("mixer.setOutput", args ({ { "track", spare }, { "output", chain } }));
    rep.check (chA.isNotEmpty() && chB.isNotEmpty() && chC.isNotEmpty() && emptyPattern.isNotEmpty() && bus.isNotEmpty() && spare.isNotEmpty()
                   && P().findMixer (spare) != nullptr && P().findMixer (spare)->output == chain && P().findChannel (chA)->output == bus,
               "cenário: 3 canais, um padrão vazio e 3 trilhas a mais (Sobra → Cadeia, A → Bus)"_t);

    // a prévia lista e não mexe
    const Project before = P();
    const auto preview = app.run ("project.cleanup", args ({ { "dryRun", true } }));
    const auto v = preview.value;
    rep.check (preview.ok && P() == before && listed (v["channels"], chC) && ! listed (v["channels"], chA) && ! listed (v["channels"], chB)
                   && listed (v["patterns"], emptyPattern) && ! listed (v["patterns"], firstPattern)
                   && listed (v["mixerTracks"], spare) && listed (v["mixerTracks"], chain) && listed (v["mixerTracks"], mixC)
                   && ! listed (v["mixerTracks"], bus),
               "prévia: lista o canal sem nada, o padrão vazio e as trilhas sem entrada, sem mexer no projeto ("_t
                   + juce::String ((int) v["total"]) + " itens)");

    // limpa de verdade
    const auto res = app.run ("project.cleanup");
    const bool goneC = P().findChannel (chC) == nullptr && P().findChannel (chA) != nullptr && P().findChannel (chB) != nullptr;
    const bool goneMix = P().findMixer (spare) == nullptr && P().findMixer (chain) == nullptr && P().findMixer (bus) != nullptr
                      && P().findMixer (mixC) == nullptr;
    const bool gonePattern = P().findPattern (emptyPattern) == nullptr && P().findPattern (firstPattern) != nullptr && P().currentPattern == firstPattern;
    rep.check (res.ok && goneC && goneMix && gonePattern && (int) res.value["total"] == (int) v["total"],
               "limpar: o canal sem nada, o padrão vazio e as trilhas sem entrada saíram; o que toca ficou"_t);

    const auto* pat = P().findPattern (firstPattern);
    rep.check (pat != nullptr && pat->steps.count (chC) == 0 && pat->notesFor (chB) != nullptr && P().findMixer (masterTrackId) != nullptr,
               "os passos do canal que saiu somem do padrão; as notas do B e o master ficam"_t);

    // de novo: nada a tirar
    const auto again = app.run ("project.cleanup");
    rep.check (again.ok && (int) again.value["total"] == 0, "projeto limpo: a segunda vez não acha nada"_t);

    // desfazer: a segunda limpeza não criou passo; um Ctrl+Z volta tudo
    app.run ("edit.undo");
    rep.check (P().findChannel (chC) != nullptr && P().findPattern (emptyPattern) != nullptr && P().findMixer (spare) != nullptr
                   && P().findMixer (chain) != nullptr && P().findMixer (mixC) != nullptr,
               "Ctrl+Z volta o canal, o padrão e as trilhas de uma vez"_t);
}

} // namespace whynot::selftest
