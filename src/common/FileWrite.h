#pragma once

#include <juce_core/juce_core.h>

namespace whynot
{

/** (31/12) Grava o texto inteiro no arquivo, sem deixar o que já estava lá: num temporário trocado de nome (quem lê
    nunca pega pela metade) e, se a troca falhar, no próprio arquivo. A troca falha quando outro programa está com o
    arquivo aberto sem liberar a troca (o antivírus lendo, um editor): o JUCE tenta por 0,5 s e desiste calado, e o
    disco ficava com o texto velho. Devolve se o texto chegou ao arquivo. */
inline bool writeTextFile (const juce::File& file, const juce::String& text)
{
    if (file.replaceWithText (text, false, false, nullptr))
        return true;

    juce::FileOutputStream out (file);

    if (! out.openedOk() || ! out.setPosition (0) || ! out.truncate().wasOk() || ! out.writeText (text, false, false, nullptr))
        return false;

    out.flush();
    return out.getStatus().wasOk();
}

} // namespace whynot
