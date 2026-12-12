#pragma once

#include <JuceHeader.h>

#include <string_view>

/** WHYNOT Pro: só no Android (decisão de 10/12/2026; o PC é 100% grátis).

    A chave é RSA sem padding sobre "WNLPRO1|<e-mail>", em hex, gerada por tools/pro/chave_pro.py.
    O código é aberto (AGPL): a trava protege só o APK oficial, e quem recompila pode tirá-la.
*/
namespace whynot::pro
{
    /** Os efeitos que no Android só tocam com a Pro. */
    bool isProEffect (std::string_view type) noexcept;

    /** Verdadeiro no Android sem chave ativa. Qualquer thread (atomic). */
    bool locked() noexcept;

    /** O e-mail da chave, se ela for válida para a chave pública dada (a de produção por padrão); senão vazio. */
    juce::String checkKey (const juce::String& key, const char* publicKeyHex = nullptr);

    /** Confere e guarda a chave; devolve o e-mail, ou vazio se ela não vale. */
    juce::String activate (const juce::String& key);

    /** Lê a chave guardada. Chamar uma vez ao abrir o app. */
    void load();

    /** O e-mail da chave ativa (vazio sem chave). */
    juce::String activeEmail();

    /** Só para o autoteste: liga a trava fora do Android. */
    void setLockAppliesForTest (bool applies) noexcept;
}
