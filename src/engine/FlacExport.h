#pragma once

#include <juce_audio_formats/juce_audio_formats.h>
#include <functional>

namespace whynot
{

/** FLAC (pesquisa FL x WHYNOT, 10/12): converte o WAV do render (16 ou 24 bits; o dither do 16 já veio do render)
    em FLAC sem perda. Escreve num ".parcial.flac" ao lado e só troca no fim: parar ou falhar não deixa arquivo
    pela metade com o nome final. */
inline juce::Result wavToFlac (const juce::File& wav, const juce::File& flac, juce::AudioFormatManager& readers,
                               const std::function<bool()>& shouldStop = {})
{
    std::unique_ptr<juce::AudioFormatReader> reader (readers.createReaderFor (wav));

    if (reader == nullptr)
        return juce::Result::fail ("Não consegui ler o áudio renderizado para o FLAC.");

    const int bits = reader->bitsPerSample <= 16 ? 16 : 24;   // o FLAC vai até 24 bits inteiros
    const auto partial = flac.getSiblingFile (flac.getFileNameWithoutExtension() + ".parcial.flac");
    partial.deleteFile();
    bool written = true, stopped = false;

    {
        std::unique_ptr<juce::OutputStream> stream (partial.createOutputStream().release());

        if (stream == nullptr)
            return juce::Result::fail ("Não consegui gravar em " + flac.getParentDirectory().getFullPathName() + ".");

        juce::FlacAudioFormat format;
        auto writer = format.createWriterFor (stream, juce::AudioFormatWriterOptions{}
                                                          .withSampleRate (reader->sampleRate)
                                                          .withNumChannels ((int) reader->numChannels)
                                                          .withBitsPerSample (bits));

        if (writer == nullptr)
        {
            partial.deleteFile();
            return juce::Result::fail ("O FLAC não aceita este formato de áudio.");
        }

        constexpr juce::int64 block = 1 << 16;   // em blocos: o "Parar" do export responde no meio

        for (juce::int64 pos = 0; pos < reader->lengthInSamples && written; pos += block)
        {
            if (shouldStop && shouldStop())
            {
                stopped = true;
                break;
            }

            written = writer->writeFromAudioReader (*reader, pos, (int) juce::jmin (block, reader->lengthInSamples - pos));
        }
    }

    if (stopped || ! written)
    {
        partial.deleteFile();
        return juce::Result::fail (stopped ? "Exportação parada." : "Falha ao gravar o FLAC.");
    }

    flac.deleteFile();

    if (! partial.moveFileTo (flac))
    {
        partial.deleteFile();
        return juce::Result::fail ("Não consegui gravar " + flac.getFullPathName() + ".");
    }

    return juce::Result::ok();
}

} // namespace whynot
