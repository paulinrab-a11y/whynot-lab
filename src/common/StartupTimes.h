#pragma once

#include <JuceHeader.h>
#include <algorithm>
#include <vector>

// O tempo de abrir o app por etapa (fluidez, 25/12): Main.cpp começa a contar antes da logo, cada etapa fecha
// com mark() e a primeira pintura da tela fecha a conta (vai para o registro da sessão). O autoteste (área
// Startup) conta do mesmo jeito, fora da tela. Só a thread de mensagem marca.
namespace whynot::startup
{
struct Stage
{
    juce::String name;
    double ms = 0.0;
};

inline std::vector<Stage>& stages()   { static std::vector<Stage> s; return s; }
inline double& lastMark()             { static double t = 0.0; return t; }

/** Zera e começa a contar. */
inline void begin()
{
    stages().clear();
    lastMark() = juce::Time::getMillisecondCounterHiRes();
}

/** Fecha uma etapa com o tempo desde a marca anterior. Sem begin() (ou depois de finish()) não faz nada. */
inline void mark (const char* name)
{
    if (lastMark() <= 0.0)
        return;

    const auto now = juce::Time::getMillisecondCounterHiRes();
    stages().push_back ({ juce::String::fromUTF8 (name), now - lastMark() });
    lastMark() = now;
}

/** As etapas marcadas desde o begin(), da mais cara para a mais barata: "total N ms: nome 12 ms, ...". */
inline juce::String summary()
{
    auto sorted = stages();
    std::stable_sort (sorted.begin(), sorted.end(), [] (const Stage& x, const Stage& y) { return x.ms > y.ms; });
    juce::StringArray parts;
    double total = 0.0;

    for (auto& s : sorted)
    {
        parts.add (s.name + " " + juce::String (s.ms, 0) + " ms");
        total += s.ms;
    }

    return "total " + juce::String (total, 0) + " ms: " + parts.joinIntoString (", ");
}

/** Para de contar e devolve o summary(); vazio se não estava contando. */
inline juce::String finish()
{
    if (lastMark() <= 0.0)
        return {};

    lastMark() = 0.0;
    return summary();
}
}
