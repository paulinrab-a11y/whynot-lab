#pragma once

// Separação de stems por IA (item 30 da pesquisa, 06/12): um áudio vira voz, bateria, baixo e o resto, em WAVs
// novos ao lado do original. Roda numa thread de fundo, uma separação por vez, com progresso e cancelar; o app
// continua usável. O modelo (HTDemucs de 4 fontes, 84 MB) não vai no pacote: é baixado na primeira vez, para a
// pasta de dados, e conferido pelo SHA-256 (ver docs/licencas.md, por quê). Dono: frente Stems (extra-stems).

#include <JuceHeader.h>

#include "../common/Text.h"

#include "StemDemucs.h"

#include <optional>

namespace whynot
{

class StemSeparator : private juce::Thread,
                      private juce::AsyncUpdater
{
public:
    enum class State { idle, downloading, separating, done, failed, cancelled };

    struct Status
    {
        State state = State::idle;
        float progress = 0.0f;             // 0..1
        juce::File source;                 // o áudio separado (vazio no download)
        juce::String item;                 // o bloco da playlist que pediu (vazio = navegador ou comando com path)
        juce::Array<juce::File> stems;     // voz, bateria, baixo e resto, nessa ordem
        juce::String error;
        double seconds = 0.0;              // quanto levou
        bool reused = false;               // os WAVs já existiam, mais novos que o original: nada a separar
        bool download = false;             // a tarefa era baixar o modelo
    };

    /** Separa sem modelo, para o autoteste e para máquinas sem o motor. Devolve vazio ou o erro. */
    using Backend = std::function<juce::String (const std::vector<float>& left, const std::vector<float>& right,
                                                stems::StemAudio&, const stems::Progress&)>;

    explicit StemSeparator (juce::File modelFile);
    ~StemSeparator() override;

    /** O motor (demucs.cpp) entrou neste build. */
    static bool engineBuilt() noexcept;
    /** O modelo está na pasta de dados, com o tamanho certo (o SHA-256 é conferido no download). */
    bool modelReady() const;
    juce::File getModelFile() const   { return modelFile; }

    /** Começa a separar. Volta vazio, ou o motivo da recusa (ocupado, sem modelo, arquivo não existe). */
    juce::String separate (const juce::File& source, const juce::String& item = {});
    /** Começa a baixar o modelo. Volta vazio, ou o motivo da recusa. */
    juce::String downloadModel();
    void cancel();

    Status status() const;
    bool isBusy() const;
    /** Espera a tarefa acabar (até timeoutMs). Bloqueia quem chama: só para o comando com wait e o autoteste. */
    bool waitUntilIdle (int timeoutMs);
    /** O resultado de uma tarefa que acabou, uma vez só: quem pega coloca os stems na playlist. */
    std::optional<Status> takeFinished();

    /** Uma tarefa acabou (thread de mensagem), se ninguém pegou o resultado antes com takeFinished. */
    std::function<void (const Status&)> onFinished;

    void setBackendForTest (Backend b)   { const juce::ScopedLock sl (lock); testBackend = std::move (b); }

    /** Os 4 WAVs ao lado do original: "Nome (voz).wav", "(bateria)", "(baixo)" e "(resto)". */
    static juce::Array<juce::File> stemFilesFor (const juce::File& source);
    static juce::StringArray stemNames();   // voz, bateria, baixo, resto

    // os pesos oficiais da Meta (dl.fbaipublicfiles.com/demucs, sha256 8726e21a...) convertidos com tools/stems/converter-pesos.py;
    // o arquivo fica numa Release do próprio whynot-lab (o Paulo publica; ver docs/licencas.md)
    static constexpr const char* modelUrl = "https://github.com/paulinrab-a11y/whynot-lab/releases/download/modelo-stems-1/ggml-model-htdemucs-4s-f16.bin";
    static constexpr const char* modelSha256 = "72b17c42d308982ddb5069bc3bf48b81a5aac4cb6516e4366c0fa7cef6df0064";
    static constexpr juce::int64 modelBytes = 83994361;

    /** O separador de mentira do autoteste: faixas de frequência (sem IA). A soma dá o original. */
    static juce::String bandSplit (const std::vector<float>& left, const std::vector<float>& right, stems::StemAudio&, const stems::Progress&);

private:
    void run() override;
    void handleAsyncUpdate() override;
    juce::String start (Status first);
    void runSeparation (Status&);
    void runDownload (Status&);
    bool keepGoing (float progress);

    const juce::File modelFile;
    mutable juce::CriticalSection lock;
    Status current;
    std::optional<Status> finished;
    Backend testBackend;
    std::atomic<bool> cancelled { false };
};

} // namespace whynot
