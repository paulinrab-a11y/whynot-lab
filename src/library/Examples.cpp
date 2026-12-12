#include "Examples.h"

#include "../commands/CommandRegistry.h"
#include "../common/Text.h"

namespace whynot::examples
{

namespace
{
    juce::var argsOf (std::initializer_list<std::pair<const char*, juce::var>> kv)
    {
        auto* o = new juce::DynamicObject();

        for (auto& [key, value] : kv)
            o->setProperty (key, value);

        return juce::var (o);
    }

    juce::String channelNamed (const Project& p, const char* name)
    {
        for (auto& c : p.channels)
            if (c.name.equalsIgnoreCase (name))
                return c.id;

        return {};
    }
}

const std::vector<Example>& all()
{
    static const std::vector<Example> list {
        { "trap", "Trap (140 BPM, 808 com glide)", "Trap", "trap", 1401 },
        { "funk", "Funk (130 BPM)", "Funk", "funk", 1301 },
    };

    return list;
}

juce::Result open (CommandRegistry& registry, const ProjectModel& model, const juce::String& id)
{
    const auto it = std::find_if (all().begin(), all().end(), [&] (const Example& e) { return id.equalsIgnoreCase (e.id); });

    if (it == all().end())
        return juce::Result::fail ("Exemplo desconhecido: "_t + id + ". Use trap ou funk."_t);

    auto run = [&registry] (const char* command, const juce::var& params)
    {
        const auto r = registry.run (command, params);
        return r.ok ? juce::Result::ok() : juce::Result::fail (juce::String (command) + ": " + r.error);
    };

    if (auto r = run ("template.new", argsOf ({ { "name", it->templateName } })); r.failed())
        return r;

    // 4 compassos de bateria, 808 e melodia da mesma ideia (a mesma semente amarra a progressão e a batida)
    const auto bass = channelNamed (model.get(), "808");
    const auto lead = channelNamed (model.get(), "Bell");

    if (bass.isEmpty() || lead.isEmpty())
        return juce::Result::fail ("O template "_t + it->templateName + " veio sem o 808 ou o Bell."_t);

    const auto common = [&] (const char* part, const juce::String& channel)
    {
        auto a = argsOf ({ { "part", part }, { "genre", it->genre }, { "bars", 4 }, { "seed", it->seed } });

        if (channel.isNotEmpty())
            a.getDynamicObject()->setProperty ("channel", channel);

        return a;
    };

    for (auto [part, channel] : { std::pair<const char*, juce::String> { "drums", {} }, { "808", bass }, { "melody", lead } })
        if (auto r = run ("ideas.generate", common (part, channel)); r.failed())
            return r;

    return run ("project.rename", argsOf ({ { "name", "Exemplo de "_t + it->id } }));
}

} // namespace whynot::examples
