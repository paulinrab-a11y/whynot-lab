#pragma once

// Dicas para começar (12/12, a primeira hora no app): o que mais confunde quem abre a WHYNOT LAB pela primeira vez,
// em uma linha cada, com o comando do app que faz aquilo (o autoteste confere que o comando existe).

#include <JuceHeader.h>
#include "../common/Text.h"

namespace whynot::tips
{

struct Tip
{
    juce::String title;
    juce::String text;
    juce::String command;   // o comando do app que a dica ensina (vazio = só tela)
};

inline const std::vector<Tip>& beginnerTips()
{
    static const std::vector<Tip> list {
        { "Tocar e parar"_t, "Espaço toca e para. O botão PAT toca só o padrão; o SONG toca a playlist (o arranjo)."_t, "transport.togglePlay" },
        { "Não ouço nada"_t, "No SONG, a playlist vazia não toca o padrão: volte para PAT ou ponha o padrão na playlist."_t, "transport.setSongMode" },
        { "Começar com um beat"_t, "Arquivo > Abrir exemplo traz um beat de trap ou de funk que já toca, para ouvir e mexer."_t, "template.new" },
        { "Fazer a batida"_t, "No channel rack, cada quadradinho é uma batida: clique para ligar. O botão direito no canal tem mais."_t, "steps.set" },
        { "Melodia e 808"_t, "Duplo clique no canal abre o piano roll: clique para pôr nota, arraste para mudar o tamanho."_t, "pianoroll.addNotes" },
        { "Sem ideia?"_t, "O WHYNOT Ideias gera acordes, melodia, 808 e bateria no tom do projeto."_t, "ideas.generate" },
        { "Errou?"_t, "Ctrl+Z desfaz quase tudo, até o que a IA fez. Ctrl+Y refaz."_t, "edit.undo" },
        { "Antes de exportar"_t, "Arquivo > Checar a mix diz se o volume está no alvo do streaming e se a mix funciona em mono."_t, "project.checkMix" },
    };

    return list;
}

/** O texto da janela de dicas: título e linha, uma por parágrafo. */
inline juce::String beginnerTipsText()
{
    juce::String t;

    for (auto& tip : beginnerTips())
        t << tip.title << ": " << tip.text << "\n\n";

    return t.trimEnd();
}

} // namespace whynot::tips
