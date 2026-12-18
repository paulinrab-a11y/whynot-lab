// Autoteste (29/12, leva 30): a estrela (e a cor, as tags, o status) de um projeto com o caminho escrito em outra
// caixa. As marcas ficavam presas ao texto exato do caminho: no Windows o mesmo arquivo com outra caixa ia para uma
// entrada órfã no biblioteca.json, e a busca por favoritos não achava o projeto.

#include "SelfTestKit.h"
#include "../../library/ProjectLibrary.h"

namespace whynot::selftest
{

void runLibraryMetaCaseSelfTest (SelfTestContext& ctx)
{
    auto& rep = ctx.rep;
    auto& app = ctx.app;

    rep.section ("Marcas do projeto com o caminho em outra caixa (29/12)"_t);

    auto* lib = app.library();
    const auto file = ctx.work.getChildFile ("Caixa Alta").getChildFile ("Beat Y.wnl");
    file.getParentDirectory().createDirectory();
    file.replaceWithText ("{}");

    if (lib == nullptr || juce::File::areFileNamesCaseSensitive())
    {
        rep.check (lib != nullptr, "a biblioteca de projetos existe (sistema com caixa no nome: o caso não se aplica)"_t);
        return;
    }

    lib->setFavorite (juce::File (file.getFullPathName().toUpperCase()), true);
    const bool found = lib->metaOf (file).favorite;
    lib->setFavorite (file, false);
    const bool cleared = ! lib->metaOf (juce::File (file.getFullPathName().toUpperCase())).favorite;

    rep.check (found && cleared, "a estrela posta pelo caminho em maiúsculas vale para o arquivo (e sai pelo outro jeito de escrever): "_t
                                     + (found ? juce::String ("achou") : juce::String ("não achou")));
}

} // namespace whynot::selftest
