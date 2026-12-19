// Autoteste (31/12, leva 34): o cache de BPM e tom (cache.json) com outro programa lendo o arquivo. Ele era gravado num
// temporário e trocado; com o arquivo aberto em outro lugar a troca falhava calada e o disco ficava com o cache velho.
// Na abertura seguinte o som parecia mudado e era lido de novo: o "o cache reabre do disco" que às vezes levava 0,4 a 5 s.

#include "SelfTestKit.h"
#include "../../engine/SoundInfo.h"

namespace whynot::selftest
{

void* openWithoutShareDelete (const wchar_t* path) noexcept;   // OpenWithoutDelete.cpp
void closeOpenedFile (void* handle) noexcept;

void runSoundCacheLockedSelfTest (SelfTestContext& ctx)
{
    auto& rep = ctx.rep;
    rep.section ("O cache de BPM e tom grava com outro programa lendo o arquivo (31/12)"_t);

   #if ! JUCE_WINDOWS
    rep.lines.add ("  (pulado: a troca do arquivo aberto só falha no Windows)"_t);
    rep.flush();
    return;
   #endif

    const auto dir = ctx.work.getChildFile ("sons-cache-aberto");
    dir.deleteRecursively();
    dir.createDirectory();
    const auto sound = dir.getChildFile ("Pad.wav");
    const auto cacheFile = dir.getChildFile ("cache.json");

    auto writeWav = [&] (double seconds)
    {
        const int length = (int) (seconds * 44100.0);
        juce::AudioBuffer<float> buffer (1, length);

        for (int i = 0; i < length; ++i)
            buffer.setSample (0, i, (float) (0.3 * std::sin (juce::MathConstants<double>::twoPi * 220.0 * i / 44100.0)));

        sound.deleteFile();
        std::unique_ptr<juce::OutputStream> out = std::make_unique<juce::FileOutputStream> (sound);

        if (auto w = juce::WavAudioFormat().createWriterFor (out, juce::AudioFormatWriterOptions{}.withSampleRate (44100.0).withNumChannels (1).withBitsPerSample (16)))
            w->writeFromAudioSampleBuffer (buffer, 0, length);
    };

    writeWav (1.0);
    {
        SoundInfoCache cache (cacheFile);
        cache.waitFor (sound, 30000);
    }

    // o som muda (o produtor exportou de novo) e o cache grava com o cache.json aberto em outro programa
    writeWav (2.0);
    const auto stamp = soundinfo::stampOf (sound);
    bool opened = false;

    if (auto* reader = openWithoutShareDelete (cacheFile.getFullPathName().toWideCharPointer()))
    {
        opened = true;
        {
            SoundInfoCache cache (cacheFile);
            cache.waitFor (sound, 30000);
        }   // o destrutor espera a thread terminar a gravação: só então o arquivo é solto
        closeOpenedFile (reader);
    }

    SoundInfoCache again (cacheFile);
    const auto saved = again.find (sound);
    rep.check (opened && saved.has_value() && saved->stamp == stamp,
               "o cache.json aberto em outro programa recebe a leitura nova (data e tamanho "_t
                   + (saved.has_value() ? saved->stamp : juce::String ("nenhum")) + ", o som tem " + stamp + ")");
}

} // namespace whynot::selftest
