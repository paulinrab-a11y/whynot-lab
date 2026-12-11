#pragma once

#include <juce_audio_formats/juce_audio_formats.h>
#include <functional>

namespace whynot
{

/** Converte o WAV do render em outro formato (FLAC ou OGG, 10/12). Escreve num ".parcial.<ext>" ao lado e só troca
    no fim: parar ou falhar não deixa arquivo pela metade com o nome final. bits < 0 = os do WAV, até 24 (o FLAC);
    quality = o índice de qualidade do formato (o OGG). */
inline juce::Result encodeWav (const juce::File& wav, const juce::File& flac, juce::AudioFormat& format, const juce::String& label,
                               int bits, int quality, juce::AudioFormatManager& readers, const std::function<bool()>& shouldStop)
{
    std::unique_ptr<juce::AudioFormatReader> reader (readers.createReaderFor (wav));

    if (reader == nullptr)
        return juce::Result::fail ("Não consegui ler o áudio renderizado para o " + label + ".");

    if (bits < 0)
        bits = reader->bitsPerSample <= 16 ? 16 : 24;   // o FLAC vai até 24 bits inteiros

    const auto partial = flac.getSiblingFile (flac.getFileNameWithoutExtension() + ".parcial" + flac.getFileExtension());
    partial.deleteFile();
    bool written = true, stopped = false;

    {
        std::unique_ptr<juce::OutputStream> stream (partial.createOutputStream().release());

        if (stream == nullptr)
            return juce::Result::fail ("Não consegui gravar em " + flac.getParentDirectory().getFullPathName() + ".");

        auto writer = format.createWriterFor (stream, juce::AudioFormatWriterOptions{}
                                                          .withSampleRate (reader->sampleRate)
                                                          .withNumChannels ((int) reader->numChannels)
                                                          .withBitsPerSample (bits)
                                                          .withQualityOptionIndex (quality));

        if (writer == nullptr)
        {
            partial.deleteFile();
            return juce::Result::fail ("O " + label + " não aceita este formato de áudio.");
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
        return juce::Result::fail (stopped ? "Exportação parada." : "Falha ao gravar o " + label + ".");
    }

    flac.deleteFile();

    if (! partial.moveFileTo (flac))
    {
        partial.deleteFile();
        return juce::Result::fail ("Não consegui gravar " + flac.getFullPathName() + ".");
    }

    return juce::Result::ok();
}

/** FLAC (pesquisa FL x WHYNOT, 10/12): sem perda, nos bits do WAV do render (16 com o dither já feito, ou 24). */
inline juce::Result wavToFlac (const juce::File& wav, const juce::File& flac, juce::AudioFormatManager& readers,
                               const std::function<bool()>& shouldStop = {})
{
    juce::FlacAudioFormat format;
    return encodeWav (wav, flac, format, "FLAC", -1, 0, readers, shouldStop);
}

/** OGG Vorbis (10/12): `quality` de 0 a 10 é o índice do Vorbis, de 64 a 500 kbps em média (6 = 192 kbps). */
inline juce::Result wavToOgg (const juce::File& wav, const juce::File& ogg, int quality, juce::AudioFormatManager& readers,
                              const std::function<bool()>& shouldStop = {})
{
    juce::OggVorbisAudioFormat format;
    return encodeWav (wav, ogg, format, "OGG", 32, juce::jlimit (0, 10, quality), readers, shouldStop);
}

} // namespace whynot
