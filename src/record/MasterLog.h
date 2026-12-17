#pragma once

#include "InputLogger.h"
#include "../dsp/Master.h"

namespace whynot::record
{

/** O gravador do master (23/12, leva 23; o "audio logger" do master): os últimos 60 s do que sai do master ficam
    sempre na memória, para salvar num WAV com um clique o take bom que tocou sem ninguém apertar gravar.

    É o InputLogger (a mesma memória circular, um escritor e leitores com conferência) alimentado pelo Medidor
    escondido no fim do master (Projector::setMasterSink). O render da exportação usa outro Edit e não escreve aqui.
    shortcut: a memória é alocada para 61 s a 48 kHz (~23 MB); a 96 kHz guarda ~30 s. Alocar pela taxa da placa
    quando alguém usar 96 kHz. */
class MasterLog final : public dsp::BlockSink
{
public:
    static constexpr double seconds = 60.0;

    /** Thread de mensagem, uma vez: aloca e liga. */
    void start()   { log.enable (seconds + 1.0, 48000.0); }   // + 1 s: a folga do escritor (InputLogger::margin)

    void prepare (double sampleRate) noexcept override
    {
        if (sampleRate > 0.0 && sampleRate != log.sampleRate())
            log.deviceRestarted (sampleRate);   // outra taxa: o que estava na memória não vale mais
    }

    void push (const float* left, const float* right, int numSamples) noexcept override
    {
        const float* channels[] { left, right != nullptr ? right : left };
        log.write (channels, 2, 0, 2, numSamples);
    }

    InputLogger& logger() noexcept               { return log; }
    const InputLogger& logger() const noexcept   { return log; }

    /** Thread de mensagem: grava os últimos `wanted` segundos (até 60) num WAV de 24 bits em `folder`, com o nome
        "Master <data e hora>.wav". Devolve o arquivo; vazio e `error` preenchido se não havia som ou não gravou. */
    static juce::File save (const InputLogger&, const juce::File& folder, double wanted, juce::String& error);

private:
    InputLogger log;
};

} // namespace whynot::record
