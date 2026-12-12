#pragma once

#include <JuceHeader.h>

namespace whynot::midipreview
{

/** .mid ou .midi: o navegador lista e toca a prévia (12/12, docs/fl-x-whynot-2026-12.md seção 3). */
bool isMidiFile (const juce::File&);

/** Toca as notas do arquivo num timbre simples (seno com um pouco da oitava, ataque de 2 ms e queda leve), no andamento
    do arquivo (sem andamento: `fallbackBpm`), até `maxSeconds`. Mono, pico em -2 dB. Thread de mensagem; vazio se o
    arquivo não abriu ou não tem notas. Serve para ouvir a ideia (acorde, melodia, 808), não para mixar. */
juce::AudioBuffer<float> render (const juce::File&, double sampleRate, double fallbackBpm = 140.0, double maxSeconds = 30.0);

} // namespace whynot::midipreview
