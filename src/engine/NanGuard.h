#pragma once

#include <JuceHeader.h>

#include <cmath>

namespace whynot
{

namespace te = tracktion;

/** (24/12) Guarda escondida no fim dos efeitos de cada trilha do mixer: troca NaN e infinito por zero.
    Um VST3 que devolve NaN numa trilha somava NaN no master, e a mixagem inteira ficava muda; com a guarda,
    só a trilha dele fica muda. Não aparece no modelo nem na tela; o Projector põe e tira. */
class NanGuardPlugin final : public te::Plugin
{
public:
    explicit NanGuardPlugin (te::PluginCreationInfo info) : te::Plugin (info) {}
    ~NanGuardPlugin() override   { notifyListenersOfDeletion(); }

    static constexpr const char* xmlTypeName = "whynotNanGuard";

    juce::String getName() const override              { return "Guarda de NaN"; }
    juce::String getPluginType() override              { return xmlTypeName; }
    juce::String getSelectableDescription() override   { return getName(); }
    bool takesAudioInput() override                    { return true; }
    int getNumOutputChannelsGivenInputs (int) override { return 2; }
    BusLayout getBusses() const override               { return BusLayout::singleStereoInOut(); }
    bool canBeAddedToClip() override                   { return false; }
    bool canBeAddedToRack() override                   { return false; }

    void initialise (const te::PluginInitialisationInfo&) override   {}
    void deinitialise() override                                     {}

    void applyToBuffer (const te::PluginRenderContext& fc) override
    {
        if (fc.destBuffer == nullptr)
            return;

        for (int ch = 0; ch < fc.destBuffer->getNumChannels(); ++ch)
        {
            auto* x = fc.destBuffer->getWritePointer (ch, fc.bufferStartSample);

            for (int i = 0; i < fc.bufferNumSamples; ++i)
                if (! std::isfinite (x[i]))
                    x[i] = 0.0f;
        }
    }
};

} // namespace whynot
