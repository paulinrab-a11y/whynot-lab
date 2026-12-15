#pragma once

// Medidas de tempo do autoteste que aguentam a máquina carregada (12/12).
//
// Comparar duas medianas tiradas uma depois da outra falha quando a carga muda no meio (um build no fundo, o antivírus):
// a mediana de A cai num momento calmo e a de B num momento cheio. Aqui A e B andam intercaladas, uma logo depois da
// outra em cada rodada (a ordem alterna para nenhuma ficar sempre com o cache quente), e o resultado é a mediana da
// razão A/B de cada rodada: a carga de um instante pesa nos dois lados e se cancela.

#include <JuceHeader.h>

#include <algorithm>
#include <vector>

namespace whynot::selftest
{

struct TimedRatio
{
    double ratio = 0.0;   // mediana de A/B por rodada
    double a = 0.0, b = 0.0;   // medianas de cada lado, só para o relatório
    double best = 0.0;         // o menor A sobre o menor B: a carga só soma tempo, então o menor é o que menos varia (21/12)
};

template <typename FA, typename FB>
TimedRatio medianRatio (int rounds, FA&& fa, FB&& fb)
{
    std::vector<double> ratios, as, bs;
    const auto now = [] { return juce::Time::getMillisecondCounterHiRes(); };

    for (int i = 0; i < rounds; ++i)
    {
        double ta = 0.0, tb = 0.0;
        const auto timeA = [&] { const auto t0 = now(); fa (i); ta = now() - t0; };
        const auto timeB = [&] { const auto t0 = now(); fb (i); tb = now() - t0; };

        if (i % 2 == 0) { timeA(); timeB(); }
        else            { timeB(); timeA(); }

        as.push_back (ta);
        bs.push_back (tb);
        ratios.push_back (ta / std::max (tb, 1.0e-6));
    }

    const auto median = [] (std::vector<double>& v) { std::sort (v.begin(), v.end()); return v.empty() ? 0.0 : v[v.size() / 2]; };
    const double minA = as.empty() ? 0.0 : *std::min_element (as.begin(), as.end());
    const double minB = bs.empty() ? 0.0 : *std::min_element (bs.begin(), bs.end());
    return { median (ratios), median (as), median (bs), minA / std::max (minB, 1.0e-6) };
}

} // namespace whynot::selftest
