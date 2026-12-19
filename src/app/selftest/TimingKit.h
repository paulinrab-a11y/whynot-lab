#pragma once

// Medidas de tempo do autoteste que aguentam a máquina carregada (12/12).
//
// Comparar duas medianas tiradas uma depois da outra falha quando a carga muda no meio (um build no fundo, o antivírus):
// a mediana de A cai num momento calmo e a de B num momento cheio. Aqui A e B andam intercaladas, uma logo depois da
// outra em cada rodada (a ordem alterna para nenhuma ficar sempre com o cache quente), e o resultado é a mediana da
// razão A/B de cada rodada: a carga de um instante pesa nos dois lados e se cancela.
//
// (30/12) A razão conta os ciclos de CPU da própria thread (threadCycles), não o relógio. As contas medidas levam de 1
// a 10 ms, menos que uma fatia de tempo do Windows (~15 ms): com a máquina cheia (o app do DJ aberto) a thread perde
// a vez no meio de um lado só, e a razão pulava de 0,50 para 0,85 e de 2,0 para 3,7. Os ciclos da thread não andam
// enquanto ela espera a vez: medem só o trabalho. Os milissegundos (a, b) seguem no relógio, só para o relatório.

#include <JuceHeader.h>

#include <algorithm>
#include <vector>

namespace whynot::selftest
{

/** Ciclos de CPU gastos até agora pela thread que chama (ThreadCycles.cpp). */
double threadCycles() noexcept;

struct TimedRatio
{
    double ratio = 0.0;   // mediana de A/B por rodada
    double a = 0.0, b = 0.0;   // medianas de cada lado, só para o relatório
    double best = 0.0;         // o menor A sobre o menor B, em ciclos: o menor é o que menos varia (21/12)
};

template <typename FA, typename FB>
TimedRatio medianRatio (int rounds, FA&& fa, FB&& fb)
{
    std::vector<double> ratios, as, bs, cas, cbs;
    const auto now = [] { return juce::Time::getMillisecondCounterHiRes(); };

    for (int i = 0; i < rounds; ++i)
    {
        double ta = 0.0, tb = 0.0, ca = 0.0, cb = 0.0;
        const auto timeA = [&] { const auto t0 = now(); const auto c0 = threadCycles(); fa (i); ca = threadCycles() - c0; ta = now() - t0; };
        const auto timeB = [&] { const auto t0 = now(); const auto c0 = threadCycles(); fb (i); cb = threadCycles() - c0; tb = now() - t0; };

        if (i % 2 == 0) { timeA(); timeB(); }
        else            { timeB(); timeA(); }

        as.push_back (ta);
        bs.push_back (tb);
        cas.push_back (ca);
        cbs.push_back (cb);
        ratios.push_back (ca / std::max (cb, 1.0));
    }

    const auto median = [] (std::vector<double>& v) { std::sort (v.begin(), v.end()); return v.empty() ? 0.0 : v[v.size() / 2]; };
    const double minA = cas.empty() ? 0.0 : *std::min_element (cas.begin(), cas.end());
    const double minB = cbs.empty() ? 0.0 : *std::min_element (cbs.begin(), cbs.end());
    return { median (ratios), median (as), median (bs), minA / std::max (minB, 1.0) };
}

} // namespace whynot::selftest
