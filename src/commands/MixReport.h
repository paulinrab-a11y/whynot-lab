#pragma once

#include <JuceHeader.h>

namespace whynot
{

/** Checar a mix (12/12): o relatório em texto do project.checkMix (o painel Arquivo > Checar a mix e a IA). Recebe os
    objetos "loudness" e "mono" do comando. */
inline juce::String mixReportText (const juce::var& loudness, const juce::var& mono)
{
    const auto verdict = loudness["verdict"].toString();
    const auto title = verdict == "no alvo" ? juce::String ("Volume: no alvo") : "Volume: " + verdict;
    juce::String t;
    t << title << " (" << juce::String ((double) loudness["integrated"], 1) << " LUFS; alvo "
      << juce::String ((double) loudness["target"], 0) << " LUFS; pico " << juce::String ((double) loudness["truePeak"], 1) << " dBTP)\n"
      << loudness["advice"].toString() << "\n\n"
      << ((bool) mono["ok"] ? "Mono: ok" : "Mono: atenção") << " (correlação " << juce::String ((double) mono["correlation"], 2)
      << "; grave " << juce::String ((double) mono["lowCorrelation"], 2) << "; cai " << juce::String ((double) mono["monoLossDb"], 1)
      << " dB em mono)\n"
      << mono["advice"].toString();
    return t;
}

} // namespace whynot
