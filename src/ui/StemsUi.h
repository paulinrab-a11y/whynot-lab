#pragma once

// Separação de stems por IA (06/12): o que a playlist e o navegador de sons chamam, e o que o pé da janela mostra.
// A pergunta antes de baixar o modelo, o progresso com Cancelar e o aviso no fim. Dono: frente Stems (extra-stems).

#include <JuceHeader.h>

#include "../app/AppController.h"

namespace whynot::stemsui
{

using StatusFn = std::function<void (const juce::String&, bool isError)>;

/** Separa o bloco ({ item }) ou o arquivo ({ path }). Sem o modelo, pergunta antes de baixar (84 MB) e separa depois. */
void start (AppController&, const juce::var& args, StatusFn onStatus);

/** "Separando stems de Nome: 42%" enquanto a tarefa anda; vazio quando nada está rodando. */
juce::String progressText (AppController&);

/** A tarefa acabou (AppController::onStems): o aviso final e, depois do download, a separação que esperava. */
void finished (AppController&, const StemSeparator::Status&, const CommandResult& placed, StatusFn onStatus);

} // namespace whynot::stemsui
