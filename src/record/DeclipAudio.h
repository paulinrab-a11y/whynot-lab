#pragma once

// O arquivo sem estouro de um bloco (12/12): o audio.declip escreve "Voz_take03_sem-clip.wav" ao lado do original e o
// bloco passa a tocar ele (PlaylistItem::file). O original fica intacto (Ctrl+Z volta a ele).

#include <JuceHeader.h>

#include "../common/Text.h"
#include "../dsp/Declip.h"

namespace whynot::declipfile
{

struct Result
{
    int runs = 0, samples = 0;
    float gainDb = 0.0f;   // quanto o arquivo desceu para o pico novo caber no pico antigo
};

inline juce::File fileFor (const juce::File& source)
{
    return source.getSiblingFile (source.getFileNameWithoutExtension() + "_sem-clip.wav");
}

/** Lê `source`, refaz os picos chapados de cada canal e grava `target` (WAV 32 bits float), com o volume ajustado
    para o pico novo não passar do antigo. Sem estouro achado, não grava nada (runs = 0). Até uma hora de áudio. */
inline juce::Result write (const juce::File& source, const juce::File& target, Result& out)
{
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (source));

    if (reader == nullptr || reader->lengthInSamples <= 0 || reader->lengthInSamples > (juce::int64) 48000 * 60 * 60)
        return juce::Result::fail ("Não consegui ler o áudio do bloco: "_t + source.getFullPathName());

    const int channels = (int) juce::jlimit (1u, 2u, reader->numChannels);
    juce::AudioBuffer<float> all (channels, (int) reader->lengthInSamples);
    reader->read (&all, 0, all.getNumSamples(), 0, true, channels > 1);
    const float before = all.getMagnitude (0, all.getNumSamples());

    for (int ch = 0; ch < channels; ++ch)
    {
        const auto st = dsp::declip::repair (all.getWritePointer (ch), all.getNumSamples());
        out.runs += st.runs;
        out.samples += st.samples;
    }

    if (out.runs == 0)
        return juce::Result::ok();

    if (const float after = all.getMagnitude (0, all.getNumSamples()); after > before && before > 0.0f)
    {
        all.applyGain (before / after);
        out.gainDb = juce::Decibels::gainToDecibels (before / after);
    }

    // escreve ao lado e só troca no fim (como o invertido): um arquivo pela metade não fica no lugar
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

} // namespace whynot::declipfile
