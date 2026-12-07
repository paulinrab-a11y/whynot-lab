#include "CommandRegistry.h"
#include "../engine/StemSeparator.h"
#include "../record/BlockFile.h"

// Separação de stems por IA (item 30 da pesquisa, 06/12): audio.separateStems começa a separar um bloco de áudio da
// playlist ou um arquivo, numa thread de fundo; audio.stemsStatus mostra o progresso; audio.cancelStems para; e
// audio.downloadStemsModel baixa o modelo (84 MB, uma vez só). Os 4 WAVs ficam ao lado do original e entram na
// playlist quando a separação acaba (AppController::placeStems, um passo de desfazer). Dono: frente Stems.

namespace whynot
{

namespace
{
    using params::schema;

    juce::String stateName (StemSeparator::State s)
    {
        switch (s)
        {
            case StemSeparator::State::downloading: return "downloading";
            case StemSeparator::State::separating:  return "separating";
            case StemSeparator::State::done:        return "done";
            case StemSeparator::State::failed:      return "failed";
            case StemSeparator::State::cancelled:   return "cancelled";
            case StemSeparator::State::idle:        break;
        }

        return "idle";
    }

    juce::var describe (const StemSeparator& s, const StemSeparator::Status& st)
    {
        auto o = new juce::DynamicObject();
        o->setProperty ("state", stateName (st.state));
        o->setProperty ("progress", std::round (st.progress * 1000.0f) / 1000.0f);
        o->setProperty ("task", st.download ? "download" : "separate");
        o->setProperty ("modelReady", s.modelReady());
        o->setProperty ("engine", StemSeparator::engineBuilt());

        if (st.source != juce::File())
            o->setProperty ("source", st.source.getFullPathName());

        if (st.item.isNotEmpty())
            o->setProperty ("item", st.item);

        if (! st.stems.isEmpty() && st.state == StemSeparator::State::done)
        {
            auto files = new juce::DynamicObject();
            const auto names = StemSeparator::stemNames();

            for (int i = 0; i < st.stems.size(); ++i)
                files->setProperty (names[i], st.stems[i].getFullPathName());

            o->setProperty ("stems", juce::var (files));
            o->setProperty ("reused", st.reused);
        }

        if (st.error.isNotEmpty())
            o->setProperty ("error", st.error);

        if (st.seconds > 0.0)
            o->setProperty ("seconds", std::round (st.seconds * 10.0) / 10.0);

        return juce::var (o);
    }

    CommandResult waitAndDescribe (StemSeparator& s, const juce::var& a)
    {
        if (params::boolean (a, "wait", false))
            s.waitUntilIdle (juce::jlimit (1, 3600, (int) params::number (a, "timeoutSeconds", 900)) * 1000);

        return CommandResult::success (describe (s, s.status()));
    }
}

void registerStemCommands (CommandRegistry& r)
{
    r.add ({ "audio.separateStems", "Separar stems"_t,
             schema ({ { "item", "string", false, "Id do bloco de áudio da playlist (separa o arquivo inteiro que ele toca)"_t },
                       { "path", "string", false, "Ou um arquivo de áudio (caminho completo)"_t },
                       { "wait", "boolean", false, "Esperar acabar (padrão: não; acompanhe com audio.stemsStatus)"_t },
                       { "timeoutSeconds", "number", false, "Com wait: quanto esperar, no máximo (padrão 900)"_t } }), false,
             [] (CommandContext& c, const juce::var& a)
             {
                 auto* s = c.app.stems();

                 if (s == nullptr)
                     return CommandResult::fail ("Separação de stems indisponível aqui."_t);

                 juce::File file;
                 juce::String item;

                 if (params::has (a, "item"))
                 {
                     const auto& p = c.model.get();
                     item = params::string (a, "item");
                     const auto* it = p.findItem (item);
                     const auto* channel = it != nullptr ? p.findChannel (it->ref) : nullptr;

                     if (it == nullptr || it->kind != "audio" || channel == nullptr)
                         return CommandResult::fail ("Bloco de áudio não encontrado."_t);

                     if (it->reversed)
                         return CommandResult::fail ("O bloco está invertido: desinverta antes de separar."_t);

                     file = blockfile::playedOf (c.model, *channel, *it);   // o consolidado, se o bloco tiver um
                 }
                 else if (params::has (a, "path"))
                 {
                     const auto path = params::string (a, "path");

                     if (! juce::File::isAbsolutePath (path))
                         return CommandResult::fail ("path precisa ser o caminho completo do arquivo."_t);

                     file = juce::File (path);
                 }
                 else
                 {
                     return CommandResult::fail ("Informe item (um bloco de áudio da playlist) ou path (um arquivo)."_t);
                 }

                 if (const auto why = s->separate (file, item); why.isNotEmpty())
                     return CommandResult::fail (why);

                 return waitAndDescribe (*s, a);
             } });

    r.add ({ "audio.stemsStatus", "Progresso da separação de stems"_t, schema ({}), false,
             [] (CommandContext& c, const juce::var&)
             {
                 auto* s = c.app.stems();
                 return s != nullptr ? CommandResult::success (describe (*s, s->status()))
                                     : CommandResult::fail ("Separação de stems indisponível aqui."_t);
             } });

    r.add ({ "audio.cancelStems", "Cancelar a separação de stems"_t, schema ({}), false,
             [] (CommandContext& c, const juce::var&)
             {
                 auto* s = c.app.stems();

                 if (s == nullptr)
                     return CommandResult::fail ("Separação de stems indisponível aqui."_t);

                 s->cancel();
                 return CommandResult::success (describe (*s, s->status()));
             } });

    r.add ({ "audio.downloadStemsModel", "Baixar o modelo de separação de stems"_t,
             schema ({ { "wait", "boolean", false, "Esperar acabar (padrão: não)"_t },
                       { "timeoutSeconds", "number", false, "Com wait: quanto esperar, no máximo (padrão 900)"_t } }), false,
             [] (CommandContext& c, const juce::var& a)
             {
                 auto* s = c.app.stems();

                 if (s == nullptr)
                     return CommandResult::fail ("Separação de stems indisponível aqui."_t);

                 if (! StemSeparator::engineBuilt())
                     return CommandResult::fail ("Este build da WHYNOT LAB não tem o motor de separação (demucs.cpp)."_t);

                 if (const auto why = s->downloadModel(); why.isNotEmpty())
                     return s->modelReady() ? CommandResult::success (describe (*s, s->status())) : CommandResult::fail (why);

                 return waitAndDescribe (*s, a);
             } });
}

} // namespace whynot
