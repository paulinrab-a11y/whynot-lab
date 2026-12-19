// Autoteste (31/12, leva 36): projeto com VST3 que falta nesta máquina, no canal e num insert do mixer. Abrir avisa
// quais plugins não abriram (o do insert não aparecia em lugar nenhum; o do canal só no pé, como "sem sample"), e
// salvar guarda o preset deles como veio, para quando o plugin voltar.

#include "SelfTestKit.h"

#include <regex>

namespace whynot::selftest
{

void runPluginMissingNoticeSelfTest (SelfTestContext& ctx)
{
    auto& rep = ctx.rep;
    auto& app = ctx.app;

    rep.section ("Projeto com VST3 que falta: o aviso e o preset guardado (31/12)"_t);

    const auto testPlugins = juce::File::getSpecialLocation (juce::File::currentApplicationFile)
                                 .getParentDirectory().getParentDirectory().getParentDirectory().getChildFile ("test_plugins");

    if (! testPlugins.isDirectory())
    {
        rep.check (false, "plugins de teste em "_t + testPlugins.getFullPathName() + " (compile o alvo whynot_test_plugins)");
        return;
    }

    app.run ("plugins.setFolders", args ({ { "folders", juce::Array<juce::var> { testPlugins.getFullPathName() } } }));
    app.run ("plugins.scan", args ({ { "wait", true }, { "timeoutSeconds", 6 } }));
    app.run ("project.new");

    // o synth no canal (Volume 0,25) e o ganho num insert da trilha dele
    const auto added = app.run ("channel.addPlugin", args ({ { "plugin", "WHYNOT Teste Synth" } }));
    const auto ch = added.value["channel"].toString(), mx = added.value["mixerTrack"].toString();
    app.run ("plugin.setParameter", args ({ { "channel", ch }, { "parameter", "Volume" }, { "value", 0.25 } }));
    const auto insert = app.run ("mixer.addPluginInsert", args ({ { "track", mx }, { "plugin", "WHYNOT Teste Ganho" } }));

    const auto dir = ctx.work.getChildFile ("plugin-que-falta");
    dir.deleteRecursively();
    dir.createDirectory();
    const auto here = dir.getChildFile ("Com plugins.wnl");
    app.run ("project.save", args ({ { "path", here.getFullPathName() } }));

    // outra máquina: nem o nome, nem o id, nem a pasta dos plugins existem
    const auto folder = testPlugins.getFullPathName().replaceCharacter ('\\', '/');
    const auto renamed = here.loadFileAsString().replace ("WHYNOT Teste Synth", "Synth Que Falta").replace ("WHYNOT Teste Ganho", "Ganho Que Falta")
                             .replace (folder, folder + "-em-outra-maquina");
    const auto text = juce::String (std::regex_replace (renamed.toStdString(), std::regex ("\"uid\": \"[0-9a-fA-F]*\""),
                                                        std::string ("\"uid\": \"1234abcd\"")));
    const auto elsewhere = dir.getChildFile ("Sem plugins.wnl");
    elsewhere.replaceWithText (text);

    auto states = [] (const juce::File& f)
    {
        juce::StringArray out;
        const auto json = juce::JSON::parse (f);

        if (auto* channels = json["channels"].getArray())
            for (auto& c : *channels)
                if (c["plugin"].isObject())
                    out.add (c["plugin"]["name"].toString() + "=" + c["plugin"]["state"].toString());

        if (auto* mixer = json["mixer"]["tracks"].getArray())
            for (auto& m : *mixer)
                if (auto* inserts = m["inserts"].getArray())
                    for (auto& i : *inserts)
                        if (i["plugin"].isObject())
                            out.add (i["plugin"]["name"].toString() + "=" + i["plugin"]["state"].toString());

        return out;
    };

    app.takeProjectNotices();
    const auto opened = app.run ("project.open", args ({ { "path", elsewhere.getFullPathName() } }));
    juce::String notice;

    for (auto& n : app.takeProjectNotices())
        if (n.text.contains ("plugin"))
            notice = n.text;

    rep.check (added.ok && insert.ok && opened.ok && notice.contains ("Synth Que Falta") && notice.contains ("Ganho Que Falta"),
               "abrir avisa os plugins que não abriram, o do canal e o do insert: \""_t + notice + "\"");

    // salvar com eles faltando: o preset de cada um sai como veio
    const auto resaved = dir.getChildFile ("Salvo sem plugins.wnl");
    app.run ("project.save", args ({ { "path", resaved.getFullPathName() } }));
    const auto before = states (elsewhere), after = states (resaved);
    bool allStates = before.size() >= 2;

    for (auto& s : before)
        allStates = allStates && s.fromFirstOccurrenceOf ("=", false, false).length() > 8;

    rep.check (allStates && before == after, "salvar com os plugins faltando guarda o preset deles como veio ("_t
                                                 + juce::String (after.size()) + " plugins)");
    app.run ("project.new");
}

} // namespace whynot::selftest
