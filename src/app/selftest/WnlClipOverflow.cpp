// Autoteste (24/12, leva 24): .wnl estragado com a cópia de um clip de automação perto do maior int. A conta
// s + length estourava, dava negativo, a cópia passava na conferência e ficava no arquivo a cada salvar.

#include "SelfTestKit.h"
#include "../../model/WnlFormat.h"

namespace whynot::selftest
{

void runWnlClipOverflowSelfTest (SelfTestContext& ctx)
{
    auto& rep = ctx.rep;
    auto& app = ctx.app;
    auto& model = ctx.model;

    rep.section ("Arquivo estragado: cópia de clip de automação no fim do int sai (24/12)"_t);
    app.run ("project.new");
    const auto track = model.get().mixer.empty() ? juce::String() : model.get().mixer.front().id;
    const auto lane = app.run ("automation.addLane", args ({ { "target", args ({ { "kind", "mixer" }, { "track", track }, { "param", "volume" } }) } }))
                          .value["lane"].toString();
    juce::Array<juce::var> points { args ({ { "t", 0 }, { "v", 0.2 } }), args ({ { "t", 900 }, { "v", 0.8 } }) };
    app.run ("automation.setPoints", args ({ { "lane", lane }, { "points", points } }));
    app.run ("automation.repeat", args ({ { "lane", lane }, { "from", 0 }, { "to", 1 }, { "times", 1 }, { "unit", "bars" } }));

    auto json = juce::JSON::parse (wnl::toJson (model.get()));
    bool planted = false;

    if (auto* lanes = json["automation"].getArray(); lanes != nullptr && ! lanes->isEmpty())
        if (auto* clips = lanes->getReference (0)["clips"].getArray(); clips != nullptr && ! clips->isEmpty())
            if (auto* o = clips->getReference (0).getDynamicObject())
            {
                o->setProperty ("copies", juce::Array<juce::var> { 2147483000 });
                planted = true;
            }

    Project back;
    const auto read = wnl::fromJson (juce::JSON::toString (json), back);
    const auto* l = back.automation.empty() ? nullptr : &back.automation.front();
    rep.check (planted && read.wasOk() && l != nullptr && l->clips.empty(),
               "a cópia em 2147483000 sai na leitura ("_t
                   + (l != nullptr ? juce::String ((int) l->clips.size()) + " clips ficaram" : juce::String ("sem a curva")) + ")");
    app.run ("project.new");
}

} // namespace whynot::selftest
