// Autoteste da voz pronta (12/12): o botão Gravar voz, quando cria a trilha "Voz", já põe nela a cadeia de voz principal do
// estilo de mixagem do projeto (o que o master tem aplicado; sem nenhum, a de trap). Com chain false, a trilha nasce crua.
// Uma trilha que já existe não é tocada.

#include "SelfTestKit.h"
#include "../../dsp/FxCatalog.h"

namespace whynot::selftest
{

namespace
{
    juce::String chainText (const MixerTrack* m)
    {
        juce::StringArray parts;

        if (m != nullptr)
            for (auto& i : m->inserts)
                parts.add (i.type + ":" + i.preset);

        return parts.joinIntoString (" ");
    }

    juce::String recipeText (const char* style)
    {
        juce::StringArray parts;

        if (const auto* s = dsp::findStyle (style))
            if (const auto* r = s->recipeFor ("vocal"))
                for (auto& item : r->chain)
                    parts.add (juce::String (item.type) + ":" + (item.preset != nullptr ? item.preset : ""));

        return parts.joinIntoString (" ");
    }
}

void runVoiceChainSelfTest (SelfTestContext& ctx)
{
    auto& rep = ctx.rep;
    auto& app = ctx.app;
    auto& model = ctx.model;

    rep.section ("Voz pronta: a trilha da gravação já com a cadeia de voz (12/12)"_t);

    if (app.recorder() == nullptr)
    {
        rep.check (false, "gravador disponível no autoteste"_t);
        return;
    }

    const auto recordVoice = [&] (const juce::var& params)
    {
        const auto r = app.run ("record.voice", params);
        app.run ("transport.record", args ({ { "on", false } }));
        return r;
    };

    {
        app.run ("project.new");
        const auto r = recordVoice (juce::var());
        const auto chain = chainText (model.get().findMixer (r.value["track"].toString()));
        rep.check (r.ok && (bool) r.value["created"] && r.value["chain"].toString() == "trap" && chain.isNotEmpty() && chain == recipeText ("trap"),
                   "projeto sem estilo: a trilha Voz nasce com a cadeia de voz do trap ("_t + chain + ")");

        const auto again = recordVoice (juce::var());
        rep.check (again.ok && ! (bool) again.value["created"] && again.value["chain"].toString().isEmpty()
                       && chainText (model.get().findMixer (again.value["track"].toString())) == chain,
                   "de novo: a mesma trilha, a cadeia fica como está"_t);
    }

    {
        app.run ("project.new");
        app.run ("mixer.applyStyle", args ({ { "style", "funk" } }));
        const auto r = recordVoice (juce::var());
        const auto chain = chainText (model.get().findMixer (r.value["track"].toString()));
        rep.check (r.ok && r.value["chain"].toString() == "funk" && chain == recipeText ("funk") && chain != recipeText ("trap"),
                   "com a mixagem de funk aplicada: a voz sai com a cadeia de funk ("_t + chain + ")");
    }

    {
        app.run ("project.new");
        const auto r = recordVoice (args ({ { "chain", false } }));
        const auto* m = model.get().findMixer (r.value["track"].toString());
        rep.check (r.ok && m != nullptr && m->inserts.empty() && r.value["chain"].toString().isEmpty(),
                   "chain false: a trilha Voz nasce crua"_t);
    }

    app.run ("project.new");
}

} // namespace whynot::selftest
