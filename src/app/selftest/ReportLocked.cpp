// Autoteste (31/12, leva 33): o relatório do autoteste com outro programa lendo o arquivo. Ele era reescrito inteiro a
// cada linha, trocado por um temporário; com o arquivo aberto em outro lugar a troca falhava, o JUCE tentava 5 vezes em
// 0,5 s e desistia. O relatório parava na última linha e o autoteste seguia lento, linha a linha: o vigia via "travou".

#include "SelfTestKit.h"

namespace whynot::selftest
{

void* openWithoutShareDelete (const wchar_t* path) noexcept;   // OpenWithoutDelete.cpp
void closeOpenedFile (void* handle) noexcept;

void runReportLockedSelfTest (SelfTestContext& ctx)
{
    auto& rep = ctx.rep;
    rep.section ("O relatório anda com outro programa lendo o arquivo (31/12)"_t);

   #if ! JUCE_WINDOWS
    rep.lines.add ("  (pulado: a troca do arquivo aberto só falha no Windows)"_t);
    rep.flush();
    return;
   #endif

    Report probe;
    probe.file = ctx.work.getChildFile ("relatorio-aberto.txt");
    probe.file.deleteFile();
    probe.section ("antes");

    bool written = false;
    double ms = 0.0;

    // como quem lê o relatório (um editor, o antivírus): aberto sem liberar o arquivo para troca
    if (auto* reader = openWithoutShareDelete (probe.file.getFullPathName().toWideCharPointer()))
    {
        const auto t0 = juce::Time::getMillisecondCounterHiRes();
        probe.check (true, "com o arquivo aberto");
        ms = juce::Time::getMillisecondCounterHiRes() - t0;
        written = probe.file.loadFileAsString().contains ("com o arquivo aberto");
        closeOpenedFile (reader);
    }

    probe.check (true, "depois");
    const auto lines = juce::StringArray::fromLines (probe.file.loadFileAsString().trimEnd());
    rep.check (written && ms < 200.0 && lines.size() == 3 && lines[0] == "antes" && lines[2] == "  ok: depois",
               "a linha nova chega ao arquivo aberto ("_t + juce::String (ms, 0) + " ms), e o arquivo fica com as 3 linhas, sem repetir ("
                   + juce::String (lines.size()) + ")");
}

} // namespace whynot::selftest
