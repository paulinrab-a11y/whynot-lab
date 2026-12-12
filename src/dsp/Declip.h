#pragma once

// Declip (12/12, docs/fl-x-whynot-2026-12.md seção 3): redesenha os picos achatados de um áudio que estourou (a voz
// gravada com o ganho no talo). Escrito do zero: acha os trechos chapados no teto e liga as duas pontas de cada um
// por uma curva de Hermite, com a inclinação de antes e de depois do trecho; o pico volta a subir acima do teto.

#include <algorithm>
#include <cmath>

namespace whynot::dsp::declip
{

struct Stats
{
    int runs = 0;        // trechos chapados refeitos
    int samples = 0;     // amostras refeitas
    float ceiling = 0;   // o teto achado (o pico do canal)
};

/** Refaz, no lugar, os trechos chapados de um canal. Um trecho conta como estouro quando tem pelo menos `minRun`
    amostras seguidas, do mesmo lado, no teto (a 98 % do pico ou mais) e todas com o mesmo valor (diferença de até
    1e-5 do pico): é o que o conversor e o WAV inteiro deixam quando estouram. Um seno limpo, mesmo um 808 a 40 Hz,
    não tem isso. Cada amostra refeita só se afasta do zero (nunca fica abaixo do teto), até 4 vezes o pico. Sem pico
    (abaixo de -26 dB) não mexe em nada. */
inline Stats repair (float* x, int n, int minRun = 3)
{
    Stats st;
    float peak = 0.0f;

    for (int i = 0; i < n; ++i)
        peak = std::max (peak, std::abs (x[i]));

    if (peak < 0.05f)
        return st;

    st.ceiling = peak;
    const float top = 0.98f * peak, flat = 1.0e-5f * peak;

    for (int i = 0; i < n;)
    {
        if (std::abs (x[i]) < top)
        {
            ++i;
            continue;
        }

        const int a = i;
        const bool up = x[a] > 0.0f;

        while (i < n && std::abs (x[i]) >= top && (x[i] > 0.0f) == up && std::abs (x[i] - x[a]) <= flat)
            ++i;

        const int b = i;   // o trecho é [a, b)

        if (b - a < minRun || a < 2 || b + 1 >= n)
            continue;

        // Hermite de x[a-1] (t = 0) até x[b] (t = 1), com as inclinações de fora do trecho
        const float steps = (float) (b - a + 1);
        const float p0 = x[a - 1], p1 = x[b];
        const float m0 = (x[a - 1] - x[a - 2]) * steps, m1 = (x[b + 1] - x[b]) * steps;

        for (int k = a; k < b; ++k)
        {
            const float t = (float) (k - (a - 1)) / steps, t2 = t * t, t3 = t2 * t;
            const float y = (2 * t3 - 3 * t2 + 1) * p0 + (t3 - 2 * t2 + t) * m0 + (-2 * t3 + 3 * t2) * p1 + (t3 - t2) * m1;
            x[k] = up ? std::clamp (y, x[k], 4.0f * peak) : std::clamp (y, -4.0f * peak, x[k]);
        }

        ++st.runs;
        st.samples += b - a;
    }

    return st;
}

} // namespace whynot::dsp::declip
