#pragma once

#include <JuceHeader.h>

#include "../model/Project.h"

namespace whynot
{

namespace te = tracktion;

class PluginCatalog;

/** Ponto único para criar e ler plugins externos (VST3) a partir do modelo.
    Usado pelo projetor para o instrumento de um canal e, pelos inserts do mixer, para o tipo "vst3".
    Thread de mensagem.
*/
namespace plugin_host
{
    PluginRef refFrom (const juce::PluginDescription&);
    juce::PluginDescription descriptionOf (const PluginRef&);

    /** ExternalPlugin do Tracktion com o estado salvo já restaurado. Não insere em nenhuma trilha. */
    te::Plugin::Ptr create (te::Edit&, const PluginRef&);

    /** A instância carregada, ou nullptr (plugin ausente, bloqueado ou com erro). */
    juce::AudioPluginInstance* instanceOf (te::Plugin*);

    /** (25/12) Tem instância e ela abriu: o plugin isolado que não abriu (createLoading que falhou) conta como sem
        instância, para o Projector tentar de novo depois de um scan e a tela dizer por quê. */
    bool isOpen (te::Plugin*);

    /** (25/12) Algum plugin isolado deste Edit ainda está abrindo (o congelamento espera por ele). */
    bool anyOpening (te::Edit&);

    /** (25/12) O nome do primeiro plugin isolado do Edit que não abriu; vazio se todos abriram. */
    juce::String firstIsolatedNotOpen (te::Edit&, const PluginCatalog*);

    /** Estado atual do plugin vivo, em base64; vazio se não carregou. */
    juce::String readState (te::Plugin&);

    /** "" se o plugin está tocando; senão o motivo, em português, para mostrar ao usuário. */
    juce::String problemFor (te::Plugin*, const PluginRef&, const PluginCatalog*);
}

} // namespace whynot
