// Autoteste (24/12, leva 24): o plugin bloqueado no scan vai para o disco na hora. Antes o catálogo só era salvo no fim
// do scan, na thread de mensagem; fechar o app (ou cair) no meio esquecia o bloqueio, e o projeto que usa o plugin o
// abria de novo dentro do app, sem prazo.

#include "SelfTestKit.h"
#include "../../plugins/PluginCatalog.h"

namespace whynot::selftest
{

void runScanBlockSavedSelfTest (SelfTestContext& ctx)
{
    auto& rep = ctx.rep;
    rep.section ("Scan de plugins: o bloqueio fica no disco mesmo sem o fim do scan (24/12)"_t);

    const auto testPlugins = juce::File::getSpecialLocation (juce::File::currentApplicationFile)
                                 .getParentDirectory().getParentDirectory().getParentDirectory().getChildFile ("test_plugins");

    if (! testPlugins.isDirectory())
    {
        rep.check (false, "plugins de teste em "_t + testPlugins.getFullPathName());
        return;
    }

    const auto cache = ctx.work.getChildFile ("catalogo-scan-24.xml");
    cache.deleteFile();

    {
        PluginCatalog scanning (cache);
        scanning.setFolders ({ testPlugins.getFullPathName() });
        scanning.scan (3000);   // sem o save() do fim, como no app fechado no meio do scan
    }

    PluginCatalog reopened (cache);
    reopened.load();
    juce::StringArray blocked;

    for (auto& b : reopened.getBlocked())
        blocked.add (juce::File (b.file).getFileNameWithoutExtension());

    rep.check (blocked.contains ("WHYNOT Teste Trava") && blocked.contains ("WHYNOT Teste Crash"),
               "relido do disco: o que trava e o que quebra continuam bloqueados ("_t + blocked.joinIntoString (", ") + ")");
}

} // namespace whynot::selftest
