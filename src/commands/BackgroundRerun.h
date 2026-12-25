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

/** Medida (25/12): quanto a última volta do fundo segurou a tela, por etapa: o comando de novo com o passo de
    desfazer, o aviso e a tela selecionar o que chegou. Só a thread da tela escreve e lê. */
struct RerunTiming { double stepMs = 0.0, noticeMs = 0.0, doneMs = 0.0; };
RerunTiming lastRerunTiming();

/** A resposta de quem foi para o fundo: { pending: true }. */
CommandResult backgroundPendingResult();
} // namespace whynot
