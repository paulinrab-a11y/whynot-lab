#pragma once

// Ferramentas de uma linha de passos do channel rack (10/12, docs/fl-x-whynot-2026-12.md 2.1):
// preencher a cada N passos e girar a linha. Funções puras, para o comando, a tela e o autoteste.

#include "Project.h"

#include <algorithm>
#include <cmath>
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

/** Espelhar (11/12): a linha de trás para frente, cada passo com força, roll, chance, tom e pan junto. */
inline void reverse (std::vector<Step>& steps)   { std::reverse (steps.begin(), steps.end()); }

/** Inverter (11/12): os ligados desligam e os desligados ligam (o contratempo do kick). Devolve quantos ficaram ligados. */
inline int invert (std::vector<Step>& steps)
{
    int on = 0;

    for (auto& s : steps)
        on += (s.on = ! s.on) ? 1 : 0;

    return on;
}

/** Rampa de força (11/12): os passos ligados vão da força `from` à `to` em linha reta, na ordem da linha (o hat que cresce).
    Os desligados não mudam. Devolve quantos passos ganharam força nova. */
inline int velocityRamp (std::vector<Step>& steps, int from, int to)
{
    std::vector<Step*> on;

    for (auto& s : steps)
        if (s.on)
            on.push_back (&s);

    const int n = (int) on.size();

    for (int i = 0; i < n; ++i)
    {
        const double t = n > 1 ? (double) i / (n - 1) : 0.0;
        on[(size_t) i]->velocity = std::clamp ((int) std::lround (from + (to - from) * t), 1, 127);
    }

    return n;
}

/** Humanizar a força (12/12): cada passo ligado ganha ou perde até `amount` de força, ao acaso (o hat de trap que não
    soa de máquina). A mesma semente dá o mesmo resultado. Os desligados não mudam. Devolve quantos passos mudaram. */
inline int humanizeVelocity (std::vector<Step>& steps, int amount, juce::int64 seed)
{
    juce::Random random (seed);
    int n = 0;

    for (auto& s : steps)
        if (s.on)
        {
            s.velocity = std::clamp (s.velocity + random.nextInt (2 * amount + 1) - amount, 1, 127);
            ++n;
        }

    return n;
}

} // namespace whynot::steptools
