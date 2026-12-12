// Autoteste dos nomes de nota (12/12; docs/fl-x-whynot-2026-12.md, seção 3, "Nome de nota personalizável"):
// - channel.setNoteName dá nome a uma tecla do canal ("Kick" na 36); nome vazio volta ao nome da nota; tecla fora de
//   0..127 e canal que não existe falham;
// - o .wnl guarda os nomes como campo opcional: sem nomes não aparece; com nomes, toJson e toJsonReference iguais e
//   voltam iguais; nome comprido é cortado em 32 letras e tecla inválida no arquivo some na leitura;
// - Ctrl+Z desfaz o nome.

#include "SelfTestKit.h"
#include "../../model/WnlFormat.h"

namespace whynot::selftest
{

void runNoteNamesSelfTest (SelfTestContext& ctx)
{
    auto& rep = ctx.rep;
    auto& app = ctx.app;
    auto& model = ctx.model;
    rep.section ("Nomes de nota por canal (12/12)"_t);

    app.run ("project.new");
    const auto added = app.run ("channel.addSynth");
    const auto id = added.value["channel"].toString();
    const bool plain = ! wnl::toJson (model.get()).contains ("\"noteNames\"");

    const auto kick = app.run ("channel.setNoteName", args ({ { "channel", id }, { "key", 36 }, { "name", "  Kick  " } }));
    const auto snare = app.run ("channel.setNoteName", args ({ { "channel", id }, { "key", 38 }, { "name", "Caixa" } }));
    const auto badKey = app.run ("channel.setNoteName", args ({ { "channel", id }, { "key", 128 }, { "name", "X" } }));
    const auto badChannel = app.run ("channel.setNoteName", args ({ { "channel", "nao-existe" }, { "key", 40 }, { "name", "X" } }));

    const auto namesOf = [&] (const Project& p) {
        const auto* ch = p.findChannel (id);
        return ch != nullptr ? ch->noteNames : std::map<int, juce::String> {};
    };

    auto names = namesOf (model.get());
    rep.check (added.ok && kick.ok && snare.ok && ! badKey.ok && ! badChannel.ok && names.size() == 2 && names[36] == "Kick" && names[38] == "Caixa",
               "channel.setNoteName: \"Kick\" na 36 (espaços cortados) e \"Caixa\" na 38; tecla 128 e canal que não existe falham"_t);

    // .wnl
    {
        const auto json = wnl::toJson (model.get());
        Project back;
        const bool read = wnl::fromJson (json, back).wasOk();
        rep.check (plain && json.contains ("\"noteNames\"") && json == wnl::toJsonReference (model.get()) && read && namesOf (back) == namesOf (model.get()),
                   "no .wnl: sem nomes o campo não aparece; com nomes, toJson e toJsonReference iguais, e voltam iguais"_t);

        // arquivo editado à mão: nome comprido, nome vazio e tecla fora da faixa
        auto edited = json.replace ("\"38\": \"Caixa\"", "\"38\": \"" + juce::String::repeatedString ("a", 40) + "\", \"200\": \"Fora\", \"39\": \"  \"");
        Project hand;
        const bool readHand = edited != json && wnl::fromJson (edited, hand).wasOk();
        const auto handNames = namesOf (hand);
        rep.check (readHand && handNames.size() == 2 && handNames.count (36) == 1 && handNames.count (38) == 1 && handNames.at (38).length() == 32,
                   "arquivo editado à mão: o nome comprido fica com 32 letras, e a tecla 200 e o nome vazio somem ("_t
                       + juce::String ((int) handNames.size()) + " nomes)");
    }

    // vazio apaga; Ctrl+Z volta
    const auto cleared = app.run ("channel.setNoteName", args ({ { "channel", id }, { "key", 38 }, { "name", "" } }));
    const bool gone = namesOf (model.get()).count (38) == 0 && namesOf (model.get()).count (36) == 1;
    app.run ("edit.undo");
    names = namesOf (model.get());
    rep.check (cleared.ok && gone && names.count (38) == 1 && names[38] == "Caixa",
               "nome vazio volta ao nome da nota; Ctrl+Z traz a \"Caixa\" de volta"_t);
}

} // namespace whynot::selftest
