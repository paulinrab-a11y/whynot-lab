#pragma once

// Esperar a exportação em segundo plano no autoteste, com o prazo que acompanha a carga da máquina (12/12).
//
// O prazo antigo era fixo (90 s, 180 s): com a máquina ocupada o render anda devagar, o prazo estourava no meio e as
// checagens seguintes falhavam sem dizer por quê. Agora o prazo conta só o tempo PARADO: enquanto o andamento
// (passo, etapa ou porcentagem) muda, a espera continua, até um teto de 10 vezes o prazo. Estourou? A exportação é
// cancelada (para não travar a próxima) e o status ganha "timedOut"; exportReport() diz o que aconteceu, para ir na
// mensagem da checagem.

#include "../AppController.h"

namespace whynot::selftest
{

inline juce::var waitBackgroundExport (AppController& app, double stallSeconds)
{
    const auto now = [] { return juce::Time::getMillisecondCounterHiRes(); };
    const auto start = now();
    const double capMs = 10.0 * stallSeconds * 1000.0;
    auto lastMove = start;
    juce::String lastMark;
    juce::var st;

    for (;;)
    {
        juce::MessageManager::getInstance()->runDispatchLoopUntil (20);
        st = app.run ("export.status").value;

        if ((bool) st["finished"] || ! (bool) st["running"])
            break;

        const auto mark = st["step"].toString() + "|" + st["stage"].toString() + "|" + juce::String ((double) st["progress"], 3);

        if (mark != lastMark)
        {
            lastMark = mark;
            lastMove = now();
        }

        if (now() - lastMove > stallSeconds * 1000.0 || now() - start > capMs)
        {
            app.run ("export.cancel");

            for (int i = 0; i < 500 && ! (bool) app.run ("export.status").value["finished"]; ++i)   // até 10 s para o cancelar
                juce::MessageManager::getInstance()->runDispatchLoopUntil (20);

            if (auto* o = st.getDynamicObject())
                o->setProperty ("timedOut", true);

            break;
        }
    }

    if (auto* o = st.getDynamicObject())
        o->setProperty ("elapsedSeconds", (now() - start) / 1000.0);

    return st;
}

/** Vazio se terminou bem; senão, o que aconteceu (para a mensagem da checagem). */
inline juce::String exportReport (const juce::var& st)
{
    const auto secs = juce::String ((double) st["elapsedSeconds"], 1) + " s";

    if ((bool) st["timedOut"])
        return " [prazo estourado: parado em \"" + st["stage"].toString() + "\", passo " + st["step"].toString() + " de "
               + st["steps"].toString() + ", " + juce::String ((double) st["progress"] * 100.0, 0) + "%, depois de " + secs + "; cancelada]";

    if (! (bool) st["finished"])
        return juce::String (" [a exportação não começou ou sumiu, depois de ") + secs + "]";

    if (! (bool) st["ok"])
        return " [a exportação falhou depois de " + secs + ": " + st["message"].toString() + "]";

    return {};
}

} // namespace whynot::selftest
