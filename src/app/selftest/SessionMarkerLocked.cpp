// Autoteste (31/12, leva 35): a marca da sessão anota o autosave a oferecer depois de uma queda. Ela era trocada por
// um temporário a cada autosave; com o arquivo aberto em outro programa a troca falhava calada, e a recuperação
// oferecia o autosave velho (ou nenhum).

#include "SelfTestKit.h"
#include "../Session.h"

namespace whynot::selftest
{

void* openWithoutShareDelete (const wchar_t* path) noexcept;   // OpenWithoutDelete.cpp
void closeOpenedFile (void* handle) noexcept;

void runSessionMarkerLockedSelfTest (SelfTestContext& ctx)
{
    auto& rep = ctx.rep;
    rep.section ("A marca da sessão anota o autosave com o arquivo aberto (31/12)"_t);

   #if ! JUCE_WINDOWS
    rep.lines.add ("  (pulado: a troca do arquivo aberto só falha no Windows)"_t);
    rep.flush();
    return;
   #endif

    const auto data = ctx.work.getChildFile ("sessao-aberta");
    data.deleteRecursively();
    const auto first = data.getChildFile ("Musica - autosave 1.wnl");
    const auto second = data.getChildFile ("Musica - autosave 2.wnl");
    const auto original = data.getChildFile ("Musica.wnl");
    juce::String text;
    bool opened = false;

    {
        Session session (data);
        const auto marker = data.getChildFile ("sessoes").getChildFile ("sessao-" + juce::String (Session::currentPid()) + ".txt");
        session.noteAutosave (first, original);

        if (auto* held = openWithoutShareDelete (marker.getFullPathName().toWideCharPointer()))
        {
            opened = true;
            session.noteAutosave (second, original);
            closeOpenedFile (held);
        }

        text = marker.loadFileAsString();
    }

    rep.check (opened && text.startsWith (second.getFullPathName() + "\n") && ! text.contains (first.getFullPathName()),
               "a marca aberta em outro programa fica com o autosave novo: \""_t + text.upToFirstOccurrenceOf ("\n", false, false) + "\"");
}

} // namespace whynot::selftest
