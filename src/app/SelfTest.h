#pragma once

#include <JuceHeader.h>

namespace whynot
{

/** Roda os testes headless e grava o relatório. Devolve o número de falhas. Com parts >= 2 roda só a parte `part`
    (1..parts) e escreve uma linha "## area i/N Nome: X checagens em Y ms" por área, para o CI somar as partes. */
int runSelfTest (const juce::File& reportFile, const juce::File& workFolder, int part = 1, int parts = 1);

} // namespace whynot
