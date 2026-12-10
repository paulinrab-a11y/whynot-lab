#pragma once

// Ferramentas de uma linha de passos do channel rack (10/12, docs/fl-x-whynot-2026-12.md 2.1):
// preencher a cada N passos e girar a linha. Funções puras, para o comando, a tela e o autoteste.

#include "Project.h"

#include <algorithm>
#include <vector>

namespace whynot::steptools
{

/** Liga um passo a cada `every`, a partir de `offset`; os outros desligam (a linha fica só com o preenchimento).
    Devolve quantos passos ficaram ligados. every < 1 não muda nada. */
inline int fillEvery (std::vector<Step>& steps, int every, int offset, int velocity)
{
    if (every < 1)
        return 0;

    int on = 0;

    for (size_t i = 0; i < steps.size(); ++i)
    {
        steps[i] = Step{};

        if ((int) i >= offset && ((int) i - offset) % every == 0)
        {
            steps[i].on = true;
            steps[i].velocity = velocity;
            ++on;
        }
    }

    return on;
}

/** Gira a linha: by > 0 empurra para a direita (o último passo volta no começo), by < 0 para a esquerda.
    Cada passo leva junto força, roll, chance, tom e pan. */
inline void rotate (std::vector<Step>& steps, int by)
{
    const int n = (int) steps.size();

    if (n < 2)
        return;

    const int k = ((by % n) + n) % n;   // à direita por k = à esquerda por n - k
    std::rotate (steps.begin(), steps.begin() + (n - k) % n, steps.end());
}

} // namespace whynot::steptools
