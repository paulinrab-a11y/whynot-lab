// WHYNOT Teste Synth: instrumento VST3 mínimo para o autoteste da WHYNOT LAB.
// Seno afinado em A4 = 440 Hz, envelope curto, 8 vozes e um parâmetro de volume.
// Com WHYNOT_TESTE_MIDI_LOG apontando para um arquivo, registra o MIDI que recebe (o autoteste do glide em VST3 lê):
// uma linha por evento, "<amostra desde o prepare> on|off|pw|cc ...".
// (25/12) Com WNL_TESTE_NAN=1 no ambiente ao abrir, a saída vira NaN e ±infinito (autoteste da guarda de NaN).

#include <JuceHeader.h>

#include <limits>

namespace
{
    struct SineSound final : juce::SynthesiserSound
    {
        bool appliesToNote (int) override      { return true; }
        bool appliesToChannel (int) override   { return true; }
    };

    struct SineVoice final : juce::SynthesiserVoice
    {
        bool canPlaySound (juce::SynthesiserSound* s) override   { return dynamic_cast<SineSound*> (s) != nullptr; }

        void setCurrentPlaybackSampleRate (double rate) override
        {
            juce::SynthesiserVoice::setCurrentPlaybackSampleRate (rate);

            if (rate > 0.0)
            {
                adsr.setSampleRate (rate);
                adsr.setParameters ({ 0.005f, 0.0f, 1.0f, 0.05f });
            }
        }

        void startNote (int note, float velocity, juce::SynthesiserSound*, int) override
        {
            const double hz = juce::MidiMessage::getMidiNoteInHertz (note);
            delta = juce::MathConstants<double>::twoPi * hz / getSampleRate();
            phase = 0.0;
            level = velocity;
            adsr.noteOn();
        }

        void stopNote (float, bool allowTailOff) override
        {
            if (allowTailOff)
                adsr.noteOff();
            else
            {
                adsr.reset();
                clearCurrentNote();
            }
        }

        void pitchWheelMoved (int) override {}
        void controllerMoved (int, int) override {}

        void renderNextBlock (juce::AudioBuffer<float>& out, int start, int num) override
        {
            if (! isVoiceActive())
                return;

            for (int i = start; i < start + num; ++i)
            {
                const float s = (float) std::sin (phase) * level * adsr.getNextSample();
                phase += delta;

                if (phase > juce::MathConstants<double>::twoPi)
                    phase -= juce::MathConstants<double>::twoPi;

                for (int ch = 0; ch < out.getNumChannels(); ++ch)
                    out.addSample (ch, i, s);

                if (! adsr.isActive())
                {
                    clearCurrentNote();
                    break;
                }
            }
        }

        juce::ADSR adsr;
        double phase = 0.0, delta = 0.0;
        float level = 0.0f;
    };

    juce::AudioProcessorValueTreeState::ParameterLayout makeLayout()
    {
        juce::AudioProcessorValueTreeState::ParameterLayout layout;
        layout.add (std::make_unique<juce::AudioParameterFloat> (juce::ParameterID { "volume", 1 }, "Volume",
                                                                 juce::NormalisableRange<float> (-24.0f, 0.0f, 0.01f), -6.0f,
                                                                 juce::AudioParameterFloatAttributes().withLabel ("dB")));
        return layout;
    }
}

class WhynotTestSynth final : public juce::AudioProcessor
{
public:
    WhynotTestSynth()
        : juce::AudioProcessor (BusesProperties().withOutput (juce::String::fromUTF8 ("Saída"), juce::AudioChannelSet::stereo(), true)),
          state (*this, nullptr, "WHYNOT_TEST_SYNTH", makeLayout())
    {
        volumeDb = state.getRawParameterValue ("volume");

        for (int i = 0; i < 8; ++i)
            synth.addVoice (new SineVoice());

        synth.addSound (new SineSound());

        // (25/12) só isolado: o processo filho fecha ao abrir (o plugin que não abre)
        if (juce::SystemStats::getEnvironmentVariable ("WNL_TESTE_FALHAR_ABRIR", {}) == "1")
            std::_Exit (7);
    }

    const juce::String getName() const override   { return "WHYNOT Teste Synth"; }

    void prepareToPlay (double sampleRate, int) override
    {
        synth.setCurrentPlaybackSampleRate (sampleRate);
        samplesSincePrepare = 0;
    }

    void releaseResources() override {}

    bool isBusesLayoutSupported (const BusesLayout& layouts) const override
    {
        const auto out = layouts.getMainOutputChannelSet();
        return out == juce::AudioChannelSet::mono() || out == juce::AudioChannelSet::stereo();
    }

    void processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) override
    {
        juce::ScopedNoDenormals noDenormals;

        // shortcut: escreve no arquivo dentro do processBlock; só serve para o autoteste (render offline), nunca ao vivo
        if (logFile != juce::File() && ! midi.isEmpty())
        {
            juce::String lines;

            for (const auto meta : midi)
            {
                const auto m = meta.getMessage();
                const auto at = juce::String (samplesSincePrepare + meta.samplePosition) + " ";

                if (m.isNoteOn())             lines << at << "on " << m.getNoteNumber() << " " << m.getVelocity() << juce::newLine;
                else if (m.isNoteOff())       lines << at << "off " << m.getNoteNumber() << juce::newLine;
                else if (m.isPitchWheel())    lines << at << "pw " << m.getPitchWheelValue() << juce::newLine;
                else if (m.isController())    lines << at << "cc " << m.getControllerNumber() << " " << m.getControllerValue() << juce::newLine;
            }

            logFile.appendText (lines);
        }

        samplesSincePrepare += buffer.getNumSamples();
        buffer.clear();
        synth.renderNextBlock (buffer, midi, 0, buffer.getNumSamples());
        buffer.applyGain (juce::Decibels::decibelsToGain (volumeDb->load()));

        if (nanOut)
            for (int ch = 0; ch < buffer.getNumChannels(); ++ch)
                for (int i = 0; i < buffer.getNumSamples(); ++i)
                    buffer.getWritePointer (ch)[i] = bad[i % 3];
    }

    bool hasEditor() const override                   { return true; }
    juce::AudioProcessorEditor* createEditor() override   { return new juce::GenericAudioProcessorEditor (*this); }

    bool acceptsMidi() const override                 { return true; }
    bool producesMidi() const override                { return false; }
    double getTailLengthSeconds() const override      { return 0.05; }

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
        if (auto xml = getXmlFromBinary (data, size); xml != nullptr && xml->hasTagName (state.state.getType()))
            state.replaceState (juce::ValueTree::fromXml (*xml));
    }

private:
    juce::AudioProcessorValueTreeState state;
    std::atomic<float>* volumeDb = nullptr;
    juce::Synthesiser synth;
    const juce::File logFile { juce::SystemStats::getEnvironmentVariable ("WHYNOT_TESTE_MIDI_LOG", {}) };
    juce::int64 samplesSincePrepare = 0;
    const bool nanOut = juce::SystemStats::getEnvironmentVariable ("WNL_TESTE_NAN", {}) == "1";
    static constexpr float bad[3] = { std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::infinity(),
                                      -std::numeric_limits<float>::infinity() };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (WhynotTestSynth)
};

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new WhynotTestSynth();
}
