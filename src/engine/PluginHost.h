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

    /** (25/12) O marcador "abrindo plugin" (carregando-plugin.txt) cobre também o estado salvo, que o Tracktion aplica
        depois que a instância abre. Quem abre a instância anota o marcador aqui, na mesma thread; create() o apaga assim
        que o plugin montou com o estado. finishOpening() apaga o desta thread (a abertura fora do create(), ao fechar). */
    void noteOpeningMarker (const juce::File&);
    void finishOpening();

    /** A instância carregada, ou nullptr (plugin ausente, bloqueado ou com erro). */
    juce::AudioPluginInstance* instanceOf (te::Plugin*);

    /** (25/12) Tem instância e ela abriu: o plugin isolado que não abriu (createLoading que falhou) conta como sem
        instância, para o Projector tentar de novo depois de um scan e a tela dizer por quê. */
    bool isOpen (te::Plugin*);

    /** (25/12) Algum plugin isolado deste Edit ainda está abrindo (o congelamento espera por ele). */
    bool anyOpening (te::Edit&);

    /** (25/12) O motivo de cancelar o export: um plugin isolado ligado que não abriu no processo dele; vazio se todos
        abriram. Ausente, bloqueado ou em bypass não conta: o export segue como com um plugin comum nesse estado. */
    juce::String isolatedNotOpen (te::Edit&, const PluginCatalog*);

    /** (25/12) O nome do primeiro plugin isolado ligado do Edit que parou (caiu ou travou), para o export não sair com
        o silêncio dele; vazio se nenhum. */
    juce::String stoppedIsolated (te::Edit&);

    /** Estado atual do plugin vivo, em base64; vazio se não carregou. */
    juce::String readState (te::Plugin&);

    /** "" se o plugin está tocando; senão o motivo, em português, para mostrar ao usuário. */
    juce::String problemFor (te::Plugin*, const PluginRef&, const PluginCatalog*);
}

} // namespace whynot
