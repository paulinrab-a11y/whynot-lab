#include "StemsUi.h"

namespace whynot::stemsui
{

namespace
{
    juce::var pendingAfterDownload;   // a separação pedida que esperava o modelo (só uma; thread de mensagem)

    void separate (AppController& app, const juce::var& args, const StatusFn& onStatus)
    {
        const auto r = app.run ("audio.separateStems", args);

        if (onStatus)
            onStatus (r.ok ? "Separando os stems em segundo plano: dá para continuar usando o app."_t : r.error, ! r.ok);
    }
}

void start (AppController& app, const juce::var& args, StatusFn onStatus)
{
    auto* s = app.stems();

    if (s == nullptr || ! StemSeparator::engineBuilt() || s->modelReady() || s->isBusy())
        return separate (app, args, onStatus);   // o comando explica o que falta, ou começa

    juce::AlertWindow::showAsync (juce::MessageBoxOptions()
                                      .withIconType (juce::MessageBoxIconType::QuestionIcon)
                                      .withTitle ("Baixar o modelo de separação?"_t)
                                      .withMessage ("Separar stems usa um modelo de IA, o HTDemucs (Meta), de 84 MB. Ele é baixado uma vez só, da "
                                                    "página do projeto no GitHub, para a pasta de dados da WHYNOT LAB. Depois, tudo roda no seu computador, sem internet.\n\n"
                                                    "O programa que roda o modelo é aberto (demucs.cpp, licença MIT). Os autores do Demucs avisam que a "
                                                    "licença dos pesos do modelo não está clara, porque parte do treino usou músicas liberadas só para "
                                                    "pesquisa. Detalhes em docs/licencas.md."_t)
                                      .withButton ("Baixar e separar"_t)
                                      .withButton ("Agora não"_t),
                                  [&app, args, onStatus] (int result)
                                  {
                                      if (result != 1)
                                          return;

                                      const auto r = app.run ("audio.downloadStemsModel");

                                      if (r.ok)
                                          pendingAfterDownload = args;

                                      if (onStatus)
                                          onStatus (r.ok ? "Baixando o modelo de separação (84 MB). A separação começa quando acabar."_t : r.error, ! r.ok);
                                  });
}

juce::String progressText (AppController& app)
{
    auto* s = app.stems();

    if (s == nullptr || ! s->isBusy())
        return {};

    const auto st = s->status();
    const auto percent = juce::String (juce::roundToInt (st.progress * 100.0f)) + "%";

    return st.download ? "Baixando o modelo de separação: "_t + percent
                       : "Separando stems de "_t + st.source.getFileNameWithoutExtension() + ": " + percent;
}

void finished (AppController& app, const StemSeparator::Status& s, const CommandResult& placed, StatusFn onStatus)
{
    using State = StemSeparator::State;
    juce::String text;
    bool error = s.state == State::failed || ! placed.ok;

    if (s.state == State::cancelled)
        text = s.download ? "Download do modelo cancelado."_t : "Separação de stems cancelada. Nada foi gravado."_t;
    else if (s.state == State::failed)
        text = s.error;
    else if (s.download)
        text = "Modelo de separação baixado."_t;
    else if (! placed.ok)
        text = "Os stems foram gravados ao lado do original, mas não entraram na playlist: "_t + placed.error;
    else
        text = "Stems de "_t + s.source.getFileNameWithoutExtension() + " na playlist: voz, bateria, baixo e o resto"
               + (s.reused ? " (já estavam separados)."_t : " ("_t + juce::String (juce::roundToInt (s.seconds)) + " s).")
               + (s.item.isNotEmpty() ? " O original ficou mudo. Ctrl+Z desfaz."_t : " Ctrl+Z desfaz."_t);

    if (onStatus)
        onStatus (text, error);

    if (s.download && s.state == State::done && ! pendingAfterDownload.isVoid())
    {
        const auto args = std::exchange (pendingAfterDownload, juce::var());
        separate (app, args, onStatus);
    }
    else if (s.download)
    {
        pendingAfterDownload = juce::var();
    }
}

} // namespace whynot::stemsui
