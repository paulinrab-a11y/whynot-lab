// WHYNOT Teste Ganho: efeito VST3 mínimo para o autoteste da WHYNOT LAB.
// Um parâmetro (Ganho, em dB), estado salvo, editor genérico. Nada de alocação ou trava no processBlock,
// menos de propósito: uma amostra igual a crashSample derruba o processo e hangSample trava o áudio
// para sempre (autoteste do plugin isolado). Áudio de verdade nunca tem esses valores exatos.
// Estresse (24/12), também só de propósito, por variáveis de ambiente lidas ao abrir (o estado do VST3 chega
// embrulhado pelo host): WNL_TESTE_ABRIR_MS faz o plugin demorar isso para abrir; WNL_TESTE_NAN=1 faz a saída virar NaN e infinito
// (o Tracktion já zera NaN depois de cada plugin, infinito não). WNL_TESTE_FALHAR_ABRIR=1 (25/12) fecha o processo
// ao abrir: só com o plugin isolado, que é o processo filho que fecha. Também só isolado: WNL_TESTE_CAIR_BLOCOS=N fecha o
// processo no bloco N (um plugin que cai no meio do export); WNL_TESTE_ESTADO_MS faz o setState demorar isso.
// WNL_TESTE_CAIR_ESTADO=1 (25/12) derruba o processo no setState (o estado salvo do projeto).
// WNL_TESTE_CAIR_AUDIO=1 (25/12) derruba o processo no processBlock, com acesso inválido dentro deste .vst3.

#include <JuceHeader.h>

#include <chrono>
#include <cstdlib>
#include <limits>
#include <thread>

namespace
{
    juce::AudioProcessorValueTreeState::ParameterLayout makeLayout()
    {
        juce::AudioProcessorValueTreeState::ParameterLayout layout;
        layout.add (std::make_unique<juce::AudioParameterFloat> (juce::ParameterID { "gain", 1 }, "Ganho",
                                                                 juce::NormalisableRange<float> (-24.0f, 12.0f, 0.01f), 0.0f,
                                                                 juce::AudioParameterFloatAttributes().withLabel ("dB")));
        return layout;
    }
}

class WhynotTestGain final : public juce::AudioProcessor
{
public:
    static constexpr float crashSample = 1234.5f, hangSample = 4321.5f;

    WhynotTestGain()
        : juce::AudioProcessor (BusesProperties().withInput ("Entrada", juce::AudioChannelSet::stereo(), true)
                                                 .withOutput (juce::String::fromUTF8 ("Saída"), juce::AudioChannelSet::stereo(), true)),
          state (*this, nullptr, "WHYNOT_TEST_GAIN", makeLayout())
    {
        gainDb = state.getRawParameterValue ("gain");

        if (const int ms = juce::SystemStats::getEnvironmentVariable ("WNL_TESTE_ABRIR_MS", {}).getIntValue(); ms > 0)
            std::this_thread::sleep_for (std::chrono::milliseconds (juce::jmin (ms, 30000)));

        nanOut = juce::SystemStats::getEnvironmentVariable ("WNL_TESTE_NAN", {}) == "1";
        crashOnAudio = juce::SystemStats::getEnvironmentVariable ("WNL_TESTE_CAIR_AUDIO", {}) == "1";

        if (juce::SystemStats::getEnvironmentVariable ("WNL_TESTE_FALHAR_ABRIR", {}) == "1")
            std::_Exit (7);

        blocksUntilCrash = juce::SystemStats::getEnvironmentVariable ("WNL_TESTE_CAIR_BLOCOS", "-1").getIntValue();
        stateDelayMs = juce::jlimit (0, 30000, juce::SystemStats::getEnvironmentVariable ("WNL_TESTE_ESTADO_MS", "0").getIntValue());
        crashOnState = juce::SystemStats::getEnvironmentVariable ("WNL_TESTE_CAIR_ESTADO", {}) == "1";
    }

    const juce::String getName() const override   { return "WHYNOT Teste Ganho"; }

    void prepareToPlay (double sampleRate, int) override
    {
        smoothed.reset (sampleRate, 0.02);
        smoothed.setCurrentAndTargetValue (juce::Decibels::decibelsToGain (gainDb->load()));
    }

    void releaseResources() override {}

    bool isBusesLayoutSupported (const BusesLayout& layouts) const override
    {
        const auto out = layouts.getMainOutputChannelSet();
        return (out == juce::AudioChannelSet::mono() || out == juce::AudioChannelSet::stereo())
               && layouts.getMainInputChannelSet() == out;
    }

    void processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) override
    {
        juce::ScopedNoDenormals noDenormals;

        if (crashOnAudio)
        {
            volatile int* nowhere = nullptr;
            *nowhere = 42;   // (25/12) cai no meio do som, sem janela aberta: o registro da queda aponta este .vst3
        }

        smoothed.setTargetValue (juce::Decibels::decibelsToGain (gainDb->load()));

        const int numChannels = buffer.getNumChannels();
        const int numSamples = buffer.getNumSamples();

        if (numChannels > 0 && numSamples > 0)
        {
            if (blocksUntilCrash >= 0 && blocksUntilCrash-- == 0)
                std::_Exit (9);   // caiu no meio do render

            const float first = buffer.getReadPointer (0)[0];

            if (first == crashSample)
                *static_cast<volatile int*> (nullptr) = 42;   // queda de verdade, como um plugin com bug

            if (first == hangSample)
                for (;;)
                    std::this_thread::sleep_for (std::chrono::seconds (1));
        }

        for (int i = 0; i < numSamples; ++i)
        {
            const float g = smoothed.getNextValue();

            for (int ch = 0; ch < numChannels; ++ch)
                buffer.getWritePointer (ch)[i] = nanOut ? bad[i % 3] : buffer.getWritePointer (ch)[i] * g;
        }
    }

    bool hasEditor() const override                   { return true; }
    juce::AudioProcessorEditor* createEditor() override   { return new juce::GenericAudioProcessorEditor (*this); }

    bool acceptsMidi() const override                 { return false; }
    bool producesMidi() const override                { return false; }
    double getTailLengthSeconds() const override      { return 0.0; }

    int getNumPrograms() override                     { return 1; }
    int getCurrentProgram() override                  { return 0; }
    void setCurrentProgram (int) override             {}
    const juce::String getProgramName (int) override  { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& dest) override
    {
        if (auto xml = state.copyState().createXml())
            copyXmlToBinary (*xml, dest);
    }

    void setStateInformation (const void* data, int size) override
    {
        if (stateDelayMs > 0)
            std::this_thread::sleep_for (std::chrono::milliseconds (stateDelayMs));   // um estado pesado

        if (crashOnState)
        {
            volatile int* nowhere = nullptr;
            *nowhere = 42;   // (25/12) um plugin que cai ao receber o estado salvo do projeto
        }

        if (auto xml = getXmlFromBinary (data, size); xml != nullptr && xml->hasTagName (state.state.getType()))
            state.replaceState (juce::ValueTree::fromXml (*xml));
    }

private:
    juce::AudioProcessorValueTreeState state;
    std::atomic<float>* gainDb = nullptr;
    bool crashOnState = false;
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Multiplicative> smoothed;
    bool nanOut = false;
    bool crashOnAudio = false;
    int blocksUntilCrash = -1, stateDelayMs = 0;
    static constexpr float bad[3] = { std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::infinity(),
                                      -std::numeric_limits<float>::infinity() };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (WhynotTestGain)
};

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new WhynotTestGain();
}
