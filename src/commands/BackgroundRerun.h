// Fluidez N6 (24/12): o que a #247 faz para o kit e o fatiador servir também a outros comandos (um som
// avulso no rack, channel.addSampler): a análise de um sample guardada por arquivo e o "ler no fundo, rodar de
// novo na tela". Implementado em SliceCommands.cpp.
#pragma once

#include "CommandRegistry.h"
#include "../engine/SampleAnalysis.h"
#include <functional>

namespace whynot
{
/** A análise do sample (nota e papel), guardada por arquivo (caminho, tamanho e data): a segunda chamada não lê o
    disco. Pode rodar em qualquer thread. */
SampleProfile cachedSampleProfile (const juce::File&);

/** A parte lenta (`warm`, que enche um cache) vai para a thread de fundo e o comando volta na hora; no fim, o mesmo
    comando roda de novo na tela, sem "background", num passo de desfazer só dele, e o aviso sai com `told`. `stale`
    true no fim: o pedido volta para o fundo. false = não há thread aqui (testes do controle): rode na hora. */
bool rerunCommandInBackground (CommandContext&, const juce::String& command, const juce::var& args, const juce::String& title,
                               std::function<void (const std::function<bool()>&)> warm,
                               std::function<juce::String (const CommandResult&)> told,
                               std::function<bool()> stale = {});

/** (revisão da #289) Para o kit que está entrando em lotes (channel.addKit com background): o aviso diz quantos sons
    entraram (e quais kits da fila não entraram) e a tela seleciona o que chegou. false = não havia kit. Thread da tela. */
bool stopKitInLots();

/** (revisão 2 da #289) true enquanto o comando roda como a volta do fundo (rerunCommandInBackground): o que sumiu no
    meio não é erro de quem pediu. Fica fora dos argumentos: um cliente não consegue dizer que é a volta do fundo. */
bool isBackgroundRerun();

/** Só o autoteste: a leitura de fundo desta pasta de kit (channel.addKit com background) espera até a pasta ser
    trocada ou solta (juce::File()). Para provar o que entra enquanto outra leitura está parada. */
void holdKitReadForTest (const juce::File& kit);

/** A resposta de quem foi para o fundo: { pending: true }. */
CommandResult backgroundPendingResult();
} // namespace whynot
