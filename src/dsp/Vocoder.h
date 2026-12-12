#pragma once

// Vocoder (12/12): a voz robô do funk e do phonk. Escrito do zero, sem código de fora.
//
// A voz (o "modulador") passa por um banco de filtros passa-banda espaçados em escala log de 100 Hz a 8 kHz; um
// seguidor de envelope por banda mede quanto de energia ela tem ali. A portadora (serras no tom do projeto, ou ruído
// para o sussurro) passa por um banco igual, e cada banda dela é achatada pelo próprio envelope e multiplicada pelo
// envelope da voz: a saída tem o espectro da voz e o tom da portadora. Uma parte do agudo da voz (acima de 5 kHz)
// volta por cima, para o "s" e o "t" continuarem inteligíveis. Nada aloca: o estado é todo de arrays fixos.

#include "Processor.h"
#include "Svf.h"

#include <array>
#include <cstdint>

namespace whynot::dsp
{

class VocoderProcessor final : public Processor
{
public:
    enum Param { carrier, key, scale, follow, octave, bands, release, clarity, mix, autoGain, count };   // autoGain: 12/12
    enum Carrier { note, chord, noise, sidechain };   // sidechain: a portadora vem de outra trilha (12/12)

    static constexpr int maxBands = 24;
    static constexpr double lowestHz = 100.0, highestHz = 8000.0;

    static const FxInfo& staticInfo();
    const FxInfo& info() const noexcept override   { return staticInfo(); }

    void prepare (double sampleRate, int maxBlockSize) override;
    void reset() noexcept override;
    void setParam (int index, float value) noexcept override;
    void process (AudioBlock&) noexcept override;
    void snapToTargets() noexcept override;

    /** Quantas bandas estão ligadas agora (8, 16 ou 24) e o centro da banda `b` (para o autoteste e a tela). */
    int bandCount() const noexcept           { return activeBands; }
    double bandCentre (int b) const noexcept { return centres[(size_t) b]; }

    /** As frequências das serras da portadora (1 ou 3 notas) para o modo, o tom, a escala e a oitava dados. */
    static int carrierNotes (int carrierMode, int keyRoot, int scaleIndex, int octaveShift, double* hzOut) noexcept;

private:
    // um passa-banda de 4ª ordem (duas seções iguais em série): separa melhor as bandas vizinhas
    struct Band
    {
        Svf voiceA, voiceB, carrierA, carrierB;
        float voiceEnv = 0.0f, carrierEnv = 0.0f;
    };

    void rebuildBands() noexcept;
    void rebuildCarrier() noexcept;
    float nextCarrier (int mode) noexcept;

    double sampleRate = 48000.0;
    std::array<float, count> values {};
    std::array<Band, maxBands> bandState {};
    std::array<SvfCoeffs, maxBands> coeffs {};
    std::array<double, maxBands> centres {};
    int activeBands = 16;

    SvfCoeffs clarityCoeffs;
    Svf clarityFilter;
    Ballistics voiceBallistics, carrierBallistics;
    Smoothed wet, clarityGain;

    // volume automático: a média do quadrado da voz e do robô (~200 ms) e o ganho que iguala os dois
    float voicePower = 0.0f, robotPower = 0.0f, powerCoeff = 0.0f, gainCoeff = 0.0f, makeup = 1.0f;

    // portadora: até 3 serras com PolyBLEP (sem o chiado do aliasing) e um ruído xorshift
    std::array<double, 3> phase {}, increment {};
    int voices = 1;
    std::uint32_t noiseState = 0x9E3779B9u;
    bool bandsDirty = true, carrierDirty = true;
};

} // namespace whynot::dsp
