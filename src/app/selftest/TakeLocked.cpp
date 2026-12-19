// Autoteste (31/12, leva 35): o take por cima de um arquivo que outro programa segura aberto. O apagar falhava calado
// e o stream do JUCE abre no fim do arquivo: o take novo ia depois dos bytes velhos, e o WAV não abria. O marcador de
// gravação em andamento (a recuperação depois de uma queda) era trocado por um temporário e também falhava calado.

#include "SelfTestKit.h"
#include "../../record/InputRecorder.h"

namespace whynot::selftest
{

void* openWithoutShareDelete (const wchar_t* path) noexcept;   // OpenWithoutDelete.cpp
void closeOpenedFile (void* handle) noexcept;

void runTakeLockedSelfTest (SelfTestContext& ctx)
{
    auto& rep = ctx.rep;
    rep.section ("O take grava por cima de um arquivo aberto em outro programa (31/12)"_t);

   #if ! JUCE_WINDOWS
    rep.lines.add ("  (pulado: o arquivo aberto só segura o apagar no Windows)"_t);
    rep.flush();
    return;
   #endif

    const auto dir = ctx.work.getChildFile ("take-aberto");
    dir.deleteRecursively();
    dir.createDirectory();
    const auto take = dir.getChildFile ("Take 1.wav");
    const auto marker = record::InputRecorder::markerFileFor (take);

    // o take e o marcador de antes, ainda abertos (o antivírus, um player)
    juce::MemoryBlock old (200000);
    old.fillWith (0x5a);
    take.replaceWithData (old.getData(), old.getSize());
    marker.replaceWithText ("{\"velho\": true}");
    auto* heldTake = openWithoutShareDelete (take.getFullPathName().toWideCharPointer());
    auto* heldMarker = openWithoutShareDelete (marker.getFullPathName().toWideCharPointer());

    record::InputRecorder recorder;
    const bool started = recorder.start (take, 48000.0, 0, 1).wasOk();
    const auto markerText = marker.loadFileAsString();

    juce::AudioBuffer<float> block (1, 480);

    for (int i = 0; i < 480; ++i)
        block.setSample (0, i, 0.25f);

    const float* ptr[1] { block.getReadPointer (0) };

    for (int i = 0; i < 10; ++i)
        recorder.pushInput (ptr, 1, 480, (int64_t) i * 480);

    const auto result = recorder.stop (false);

    if (heldTake != nullptr)   closeOpenedFile (heldTake);
    if (heldMarker != nullptr) closeOpenedFile (heldMarker);

    const auto audio = readWav (take);
    rep.check (heldTake != nullptr && started && result.numSamples == 4800 && audio.valid && audio.buffer.getNumSamples() == 4800
                 && audio.buffer.getSample (0, 0) == 0.25f && take.getSize() < 100000,
               "o take novo abre como WAV, com as 4800 amostras e sem os bytes do velho ("_t + juce::String (take.getSize()) + " bytes, "
                   + juce::String (audio.buffer.getNumSamples()) + " amostras)");
    rep.check (heldMarker != nullptr && markerText.contains ("Take 1.wav") && ! markerText.contains ("velho"),
               "o marcador da gravação em andamento é regravado mesmo aberto: \""_t + markerText.substring (0, 40) + "...\"");
}

} // namespace whynot::selftest
