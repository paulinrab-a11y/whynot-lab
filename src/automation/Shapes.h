#pragma once

// Formas prontas na curva de automação (07/12; pedido de "LFO na automação" no fórum da Image-Line e de MSEG no
// Bitwish, docs/pesquisa-comunidade-2026-12.md): seno, triângulo, rampa que sobe, rampa que desce, quadrada e
// aleatório (segura um valor por ciclo, com semente). Gera os pontos de um trecho; o comando automation.shape troca
// o trecho da curva por eles. Sem JUCE, como o AutomationMath.

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

namespace whynot::automation
{

struct ShapePoint
{
    int t = 0;
    float v = 0.0f;
};

/** Os pontos da forma `shape` de `from` a `to` (ticks, to > from), um ciclo a cada `cycle` ticks, entre `lo` e `hi`
    (posições do knob, 0 a 1). Formas: "sine", "triangle", "rampUp", "rampDown", "square", "random".
    Vazio se a forma não existe ou se passaria de `maxPoints` pontos. As retas entre os pontos fazem o resto:
    a rampa e a quadrada caem 1 tick antes do ciclo seguinte; o seno usa 16 pontos por ciclo. */
inline std::vector<ShapePoint> shapePoints (const std::string& shape, int from, int to, int cycle, float lo, float hi,
                                            std::uint32_t seed = 1, size_t maxPoints = 20000)
{
    std::vector<ShapePoint> out;
    cycle = std::max (2, cycle);

    if (to <= from)
        return out;

    const int cycles = (to - from + cycle - 1) / cycle;
    const int perCycle = shape == "sine" ? 16 : shape == "triangle" ? 2 : shape == "random" ? 2
                       : (shape == "rampUp" || shape == "rampDown" || shape == "square") ? 4 : 0;

    if (perCycle == 0 || (size_t) cycles * (size_t) perCycle + 1 > maxPoints)
        return out;

    auto at = [lo, hi] (double x) { return (float) (lo + (hi - lo) * x); };
    auto add = [&out, to] (int t, float v) { if (t <= to && (out.empty() || t > out.back().t)) out.push_back ({ t, v }); };
    std::uint32_t state = seed == 0 ? 1u : seed;
    auto next01 = [&state] { state = state * 1664525u + 1013904223u; return (double) (state >> 8) / (double) (1u << 24); };

    for (int c = 0; c < cycles; ++c)
    {
        const int s = from + c * cycle;
        const int e = s + cycle - 1;   // o último tick do ciclo

        if (shape == "sine")
        {
            for (int i = 0; i < 16; ++i)   // começa embaixo e passa pelo alto no meio do ciclo
                add (s + (int) std::lround ((double) cycle * i / 16.0), at (0.5 - 0.5 * std::cos (6.283185307179586 * i / 16.0)));
        }
        else if (shape == "triangle")
        {
            add (s, at (0.0));
            add (s + cycle / 2, at (1.0));
        }
        else if (shape == "rampUp" || shape == "rampDown")
        {
            const bool up = shape == "rampUp";
            add (s, at (up ? 0.0 : 1.0));
            add (e, at (up ? 1.0 : 0.0));
        }
        else if (shape == "square")
        {
            add (s, at (1.0));
            add (s + cycle / 2 - 1, at (1.0));
            add (s + cycle / 2, at (0.0));
            add (e, at (0.0));
        }
        else   // random: segura um valor por ciclo
        {
            const float v = at (next01());
            add (s, v);
            add (e, v);
        }
    }

    // o fim do trecho: seno e triângulo voltam para baixo no fim de um ciclo inteiro
    if ((shape == "sine" || shape == "triangle") && (to - from) % cycle == 0)
        add (to, at (0.0));

    return out;
}

} // namespace whynot::automation
