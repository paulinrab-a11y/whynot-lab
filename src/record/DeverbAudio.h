#pragma once

// O arquivo sem eco de um bloco (12/12): o audio.deverb escreve "Voz_take03_sem-eco.wav" ao lado do original e o bloco
// passa a tocar ele (PlaylistItem::file). O original fica intacto (Ctrl+Z volta a ele). Mesmo molde do DeclipAudio.h.

#include <JuceHeader.h>

#include "../common/Text.h"
#include "../dsp/Deverb.h"

namespace whynot::deverbfile
{

struct Result
{
    float reductionDb = 0.0f;   // quanto a energia caiu (a cauda que saiu), no canal que mais mudou
};

inline juce::File fileFor (const juce::File& source)
{
    return source.getSiblingFile (source.getFileNameWithoutExtension() + "_sem-eco.wav");
}

/** Lê `source`, tira a cauda de cada canal e grava `target` (WAV 32 bits float). Até 30 minutos de áudio. */
inline juce::Result write (const juce::File& source, const juce::File& target, double t60, double strength, Result& out)
{
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (source));

    if (reader == nullptr || reader->lengthInSamples <= 0)
        return juce::Result::fail ("Não consegui ler o áudio do bloco: "_t + source.getFullPathName());

    if (reader->lengthInSamples > (juce::int64) (reader->sampleRate * 60.0 * 30.0))
        return juce::Result::fail ("O bloco passa de 30 minutos: corte um pedaço antes de tirar o eco."_t);

    const int channels = (int) juce::jlimit (1u, 2u, reader->numChannels);
    juce::AudioBuffer<float> all (channels, (int) reader->lengthInSamples);
    reader->read (&all, 0, all.getNumSamples(), 0, true, channels > 1);

    for (int ch = 0; ch < channels; ++ch)
        out.reductionDb = juce::jmin (out.reductionDb, dsp::deverb::process (all.getWritePointer (ch), all.getNumSamples(), reader->sampleRate, t60, strength).reductionDb);

    // escreve ao lado e só troca no fim (como o declip): um arquivo pela metade não fica no lugar
    target.getParentDirectory().createDirectory();
    const auto part = target.getSiblingFile (target.getFileName() + ".part");
    part.deleteFile();
    std::unique_ptr<juce::OutputStream> stream (part.createOutputStream().release());

    if (stream == nullptr)
        return juce::Result::fail ("Não consegui criar "_t + target.getFullPathName());

    juce::WavAudioFormat wav;
    auto writer = wav.createWriterFor (stream, juce::AudioFormatWriterOptions{}
                                                 .withSampleRate (reader->sampleRate)
                                                 .withNumChannels (channels)
                                                 .withBitsPerSample (32)
                                                 .withSampleFormat (juce::AudioFormatWriterOptions::SampleFormat::floatingPoint));

    const bool written = writer != nullptr && writer->writeFromAudioSampleBuffer (all, 0, all.getNumSamples());
    writer.reset();
    stream.reset();

    if (! written || ! part.moveFileTo (target))
    {
        part.deleteFile();
        return juce::Result::fail ("Não consegui escrever "_t + target.getFullPathName());
    }

    return juce::Result::ok();
}

} // namespace whynot::deverbfile
