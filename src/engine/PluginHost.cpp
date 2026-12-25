#include "PluginHost.h"
#include "../plugins/PluginCatalog.h"
#include "../plugins/IsolatedPlugin.h"

#include <utility>

namespace whynot::plugin_host
{

PluginRef refFrom (const juce::PluginDescription& d)
{
    PluginRef r;
    r.name = d.name;
    r.manufacturer = d.manufacturerName;
    r.format = d.pluginFormatName;
    r.file = d.fileOrIdentifier.replaceCharacter ('\\', '/');
    r.uid = juce::String::toHexString (d.uniqueId);
    r.instrument = d.isInstrument;
    return r;
}

juce::PluginDescription descriptionOf (const PluginRef& r)
{
    juce::PluginDescription d;
    d.name = r.name;
    d.manufacturerName = r.manufacturer;
    d.pluginFormatName = r.format;
    d.fileOrIdentifier = juce::File::isAbsolutePath (r.file) ? juce::File (r.file).getFullPathName() : r.file;
    d.uniqueId = (int) r.uid.getHexValue64();
    d.isInstrument = r.instrument;
    return d;
}

te::Plugin::Ptr create (te::Edit& edit, const PluginRef& ref)
{
    auto state = te::ExternalPlugin::create (edit.engine, descriptionOf (ref));

    // O Tracktion restaura o estado a partir desta propriedade quando a instância é criada.
    if (ref.state.isNotEmpty())
        state.setProperty (te::IDs::state, ref.state, nullptr);

    auto plugin = edit.getPluginCache().createNewPlugin (state);
    finishOpening();   // o estado já entrou (o Tracktion aplica no construtor): daqui em diante a queda não é da abertura
    return plugin;
}

namespace
{
    // um por thread: o plugin abre e recebe o estado na mesma thread, e a abertura de outra thread não apaga este
    thread_local juce::File openingMarker;
}

void noteOpeningMarker (const juce::File& marker)
{
    openingMarker = marker;
}

void finishOpening()
{
    if (openingMarker != juce::File())
        std::exchange (openingMarker, juce::File()).deleteFile();
}

juce::AudioPluginInstance* instanceOf (te::Plugin* plugin)
{
    if (auto* ext = dynamic_cast<te::ExternalPlugin*> (plugin))
        return ext->getAudioPluginInstance();

    return nullptr;
}

bool isOpen (te::Plugin* plugin)
{
    auto* instance = instanceOf (plugin);
    auto* isolated = dynamic_cast<IsolatedPluginInstance*> (instance);
    return instance != nullptr && (isolated == nullptr || ! isolated->failedToOpen());
}

namespace
{
    template <typename Fn>
    void forEachPlugin (te::Edit& edit, Fn&& fn)
    {
        for (auto* track : te::getAudioTracks (edit))
            for (auto* plugin : track->pluginList)
                fn (plugin);

        for (auto* plugin : edit.getMasterPluginList())
            fn (plugin);
    }

    /** (25/12) Só o que soa neste Edit: a trilha muda, ou fora do solo (o stem), não entra no arquivo.
        (25/12) Menos a muda que o Tracktion processa mesmo assim (fonte de sidechain): ela muda o ducking do arquivo. */
    template <typename Fn>
    void forEachAudiblePlugin (te::Edit& edit, Fn&& fn)
    {
        const bool anySolo = edit.areAnyTracksSolo();

        for (auto* track : te::getAudioTracks (edit))
            if ((! track->isMuted (true) || track->processAudioNodesWhileMuted())
                && ! (anySolo && ! track->isSolo (true) && ! track->isSoloIsolate (true)))   // o isTrackAudible, que é protegido
                for (auto* plugin : track->pluginList)
                    fn (plugin);

        for (auto* plugin : edit.getMasterPluginList())
            fn (plugin);
    }
}

bool anyOpening (te::Edit& edit)
{
    bool opening = false;
    forEachPlugin (edit, [&] (te::Plugin* p)
    {
        if (auto* iso = dynamic_cast<IsolatedPluginInstance*> (instanceOf (p)))
            opening = opening || iso->health() == IsolatedPluginInstance::Health::loading;
    });
    return opening;
}

juce::String isolatedNotOpen (te::Edit& edit, const PluginCatalog* catalog)
{
   #if ! JUCE_WINDOWS
    // (25/12) fora do Windows a marca "Rodar isolado" fica guardada e o plugin abre no próprio app (IsolatedPlugin.h)
    juce::ignoreUnused (edit, catalog);
    return {};
   #else
    juce::String message;
    forEachAudiblePlugin (edit, [&] (te::Plugin* p)
    {
        auto* ext = dynamic_cast<te::ExternalPlugin*> (p);

        if (message.isNotEmpty() || ext == nullptr || catalog == nullptr || ! p->isEnabled())
            return;   // em bypass ele não toca: não há o que cancelar

        const auto file = ext->desc.fileOrIdentifier;

        if (! catalog->isIsolated (file) || catalog->blockReason (file).isNotEmpty())
            return;   // bloqueado: o aviso é outro

        bool known = false;

        for (auto& d : catalog->getTypes())
            known = known || d.fileOrIdentifier == file;

        auto* iso = dynamic_cast<IsolatedPluginInstance*> (instanceOf (p));

        if (known && (iso == nullptr || iso->health() != IsolatedPluginInstance::Health::running))
            message = "O plugin "_t + ext->desc.name + " não abriu no processo isolado: o export foi cancelado."_t;
    });
    return message;
   #endif
}

juce::String stoppedIsolated (te::Edit& edit)
{
    juce::String name;
    forEachAudiblePlugin (edit, [&] (te::Plugin* p)
    {
        if (auto* iso = dynamic_cast<IsolatedPluginInstance*> (instanceOf (p)); iso != nullptr && name.isEmpty() && p->isEnabled()
            && (iso->health() != IsolatedPluginInstance::Health::running || iso->stopped()))
            name = iso->getName();
    });
    return name;
}

juce::String readState (te::Plugin& plugin)
{
    if (auto* ext = dynamic_cast<te::ExternalPlugin*> (&plugin); ext != nullptr && ext->getAudioPluginInstance() != nullptr)
    {
        ext->flushPluginStateToValueTree();
        return ext->state.getProperty (te::IDs::state).toString();
    }

    return {};
}

juce::String problemFor (te::Plugin* plugin, const PluginRef& ref, const PluginCatalog* catalog)
{
    if (isOpen (plugin))
        return {};

    auto* ext = dynamic_cast<te::ExternalPlugin*> (plugin);
    const auto file = ext != nullptr ? ext->desc.fileOrIdentifier : descriptionOf (ref).fileOrIdentifier;

    if (catalog != nullptr)
    {
        if (const auto reason = catalog->blockReason (file); reason.isNotEmpty())
            return "Plugin bloqueado: "_t + ref.name + " (" + reason + ")";

        bool known = false;

        for (auto& d : catalog->getTypes())
            known = known || (d.name == ref.name && juce::String::toHexString (d.uniqueId) == ref.uid) || d.fileOrIdentifier == file;

        if (! known)
            return "Plugin não encontrado: "_t + ref.name + ". Escaneie os plugins (F8) ou instale o plugin.";
    }

    const auto error = ext != nullptr ? ext->getLoadError() : juce::String();
    return ref.name + " não abriu"_t + (error.isNotEmpty() ? ": " + error : juce::String ("."));
}

} // namespace whynot::plugin_host
