// Autoteste (31/12, leva 35): as preferências gravadas sem conferir (a tag do produtor, o ajuste da gravação, o índice
// da biblioteca, a versão do kit). Eram trocadas por um temporário; com o arquivo aberto em outro programa a troca
// falhava calada e a escolha se perdia. Aqui pela tag do produtor (export.setProducerTag).

#include "SelfTestKit.h"

namespace whynot::selftest
{

void* openWithoutShareDelete (const wchar_t* path) noexcept;   // OpenWithoutDelete.cpp
void closeOpenedFile (void* handle) noexcept;

void runSettingsLockedSelfTest (SelfTestContext& ctx)
{
    auto& rep = ctx.rep;
    auto& app = ctx.app;
    rep.section ("A tag do produtor fica guardada com o arquivo aberto (31/12)"_t);

   #if ! JUCE_WINDOWS
    rep.lines.add ("  (pulado: a troca do arquivo aberto só falha no Windows)"_t);
    rep.flush();
    return;
   #endif

    const auto dir = ctx.work.getChildFile ("tag-aberta");
    dir.deleteRecursively();
    dir.createDirectory();
    const auto tagA = dir.getChildFile ("tag A.wav");
    const auto tagB = dir.getChildFile ("tag B.wav");
    tagA.replaceWithText ("a");   // o comando só confere que o arquivo existe
    tagB.replaceWithText ("b");

    const auto store = app.getDataFolder().getChildFile ("tag-do-produtor.txt");
    app.run ("export.setProducerTag", args ({ { "path", tagA.getFullPathName() } }));
    bool opened = false;

    if (auto* held = openWithoutShareDelete (store.getFullPathName().toWideCharPointer()))
    {
        opened = true;
        app.run ("export.setProducerTag", args ({ { "path", tagB.getFullPathName() } }));
        closeOpenedFile (held);
    }

    const auto saved = juce::File (app.run ("export.producerTag").value["path"].toString());
    app.run ("export.setProducerTag", args ({ { "path", juce::String() } }));
    rep.check (opened && saved == tagB, "a tag nova fica guardada mesmo com o arquivo aberto ("_t + saved.getFileName() + ")");
}

} // namespace whynot::selftest
