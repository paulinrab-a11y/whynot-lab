#include "MasterLog.h"
#include "../common/Text.h"

namespace whynot::record
{

juce::File MasterLog::save (const InputLogger& log, const juce::File& folder, double wanted, juce::String& error)
{
    const auto audio = log.snapshot (juce::jlimit (0.5, seconds, wanted));

    if (audio.getNumSamples() == 0)
    {
        error = "O master ainda não tocou nada desde que o app abriu."_t;
        return {};
    }

    folder.createDirectory();
    const auto out = folder.getNonexistentChildFile ("Master " + juce::Time::getCurrentTime().formatted ("%Y-%m-%d %H-%M-%S"), ".wav", false);
    std::unique_ptr<juce::OutputStream> stream (out.createOutputStream().release());
    juce::WavAudioFormat format;
    auto writer = stream == nullptr ? nullptr
                                    : format.createWriterFor (stream, juce::AudioFormatWriterOptions{}
                                                                         .withSampleRate (log.sampleRate())
                                                                         .withNumChannels (audio.getNumChannels())
                                                                         .withBitsPerSample (24));

    if (writer == nullptr || ! writer->writeFromAudioSampleBuffer (audio, 0, audio.getNumSamples()))
    {
        writer.reset();
        out.deleteFile();
        error = "Não consegui gravar o WAV em "_t + folder.getFullPathName();
        return {};
    }

    return out;
}

} // namespace whynot::record
