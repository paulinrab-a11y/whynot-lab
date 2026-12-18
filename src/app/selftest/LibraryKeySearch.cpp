// Autoteste (29/12, leva 31): a busca da biblioteca por tom escrito com bemol ou com "maj". O nome guardado é com
// sustenido e "m" ("A#m"), e a busca comparava o texto: tom:Bbm e tom:Cmaj não achavam nada.

#include "SelfTestKit.h"
#include "../../library/ProjectLibrary.h"

namespace whynot::selftest
{

void runLibraryKeySearchSelfTest (SelfTestContext& ctx)
{
    auto& rep = ctx.rep;
    auto& app = ctx.app;

    rep.section ("Busca de projetos por tom com bemol e maj (29/12)"_t);

    auto* lib = app.library();

    if (lib == nullptr)
    {
        rep.check (false, "a biblioteca de projetos existe"_t);
        return;
    }

    const auto root = ctx.work.getChildFile ("busca-tom");
    root.deleteRecursively();
    const auto savedRoots = lib->getRoots();

    auto save = [&] (const juce::String& name, const char* key, const char* scale)
    {
        app.run ("project.new");
        app.run ("project.setKey", args ({ { "root", key }, { "scale", scale } }));
        return app.saveProject (root.getChildFile (name).getChildFile (name + ".wnl")).wasOk();
    };

    const bool saved = save ("Tom Bbm", "A#", "minor") && save ("Tom C", "C", "major");
    lib->setRoots ({ root });
    lib->refresh();

    for (const auto until = juce::Time::getMillisecondCounter() + 15000; lib->isScanning() && juce::Time::getMillisecondCounter() < until;)
        juce::MessageManager::getInstance()->runDispatchLoopUntil (20);

    auto names = [&app] (const juce::String& query)
    {
        juce::StringArray out;
        const auto r = app.run ("library.search", args ({ { "query", query } }));   // guardado: o rows aponta para dentro dele

        if (auto* rows = r.value["rows"].getArray())
            for (auto& row : *rows)
                out.add (row["name"].toString());

        return out;
    };

    const auto flat = names ("tom:Bbm"), major = names ("tom:Cmaj"), sharp = names ("tom:A#m"), plain = names ("tom:C");

    rep.check (saved && flat == juce::StringArray ("Tom Bbm") && major == juce::StringArray ("Tom C")
                   && sharp == juce::StringArray ("Tom Bbm") && plain == juce::StringArray ("Tom C"),
               "tom:Bbm acha o Lá# menor e tom:Cmaj o Dó maior (e tom:A#m e tom:C seguem achando): "_t
                   + flat.joinIntoString (",") + " / " + major.joinIntoString (","));

    lib->setRoots (savedRoots);
    lib->refresh();
    app.run ("project.new");
}

} // namespace whynot::selftest
