#pragma once

#include <JuceHeader.h>

#include <atomic>
#include <functional>
#include <memory>
#include <mutex>
#include <vector>

namespace whynot
{

/** Plugin VST3 rodando isolado num processo filho (item 11 da pesquisa, "rodar isolado").

    O próprio app vira o host do plugin quando é aberto com --wnl-isolado:<pipe> (como o scan faz com
    --scan-plugin). Esta classe é a procuradora que fica no app: para o Tracktion ela é um
    AudioPluginInstance comum, então estado, inserts, janela e PDC seguem o caminho de qualquer VST3.

    - Áudio e MIDI vão por memória compartilhada, com um bloco de atraso (o filho processa o bloco N
      enquanto o app toca o N-1). Esse atraso é somado em getLatencySamples(): o PDC do Tracktion compensa.
    - Controle (carregar, preparar, estado, janela) vai pelo pipe do ChildProcessCoordinator do JUCE.
    - Se o filho cair ou travar, a saída fica em silêncio, onFailure avisa (thread de mensagem) e o
      último estado bom continua saindo em getStateInformation: o projeto segue salvável. reload()
      abre outro processo com esse estado.

    Só Windows (memória compartilhada e eventos nomeados do Win32). Thread de mensagem, menos processBlock.
*/
class IsolatedPluginInstance final : public juce::AudioPluginInstance,
                                     private juce::Timer
{
public:
    /** Abre o processo filho e o plugin. nullptr com `error` preenchido se não deu. */
    static std::unique_ptr<IsolatedPluginInstance> create (const juce::PluginDescription&, double sampleRate,
                                                           int blockSize, juce::String& error);

    /** (24/12) Como create(), sem esperar o plugin abrir: volta na hora (a tela não trava com um plugin que leva
        segundos para abrir). Até abrir a saída é silêncio e health() é loading; se não abrir, onFailure avisa. */
    static std::unique_ptr<IsolatedPluginInstance> createLoading (const juce::PluginDescription&, double sampleRate,
                                                                  int blockSize, juce::String& error);
    ~IsolatedPluginInstance() override;

    enum class Health { running, crashed, hung, loading };
    Health health() const noexcept   { return health_.load(); }

    /** "" se está tocando; senão o motivo, em português, para a barra de status. */
    juce::String problem() const;

    /** Abre um processo novo com o último estado bom. */
    bool reload (juce::String& error);

    /** (25/12) Como reload(), sem a tela esperar: o plugin abre numa thread, como no createLoading(). O Recarregar
        da barra e da janela usam este. Abrindo ainda: não faz nada. */
    void reloadInBackground();

    /** (25/12) Não abriu (createLoading/reloadInBackground que falhou): o Projector tenta de novo depois de um scan. */
    bool failedToOpen() const noexcept   { return openFailed; }
    /** (25/12) Não toca o som do plugin agora: não abriu, caiu, travou, ou o processo já morreu e o temporizador de
        100 ms ainda não viu. Abrindo não conta. Na thread de mensagem. */
    bool stopped() const;

    /** (25/12) Só o Edit que toca abre isolado sem esperar (o Projector do app liga isto enquanto monta). O render
        e o congelamento montam com o plugin já aberto: sem isso o som dele saía em silêncio. */
    struct OpenInBackground
    {
        OpenInBackground()  { ++depth(); }
        ~OpenInBackground() { --depth(); }
        static int& depth();
    };

    static bool opensInBackground()   { return OpenInBackground::depth() > 0; }

    /** (25/12) Fechar o app: desiste das aberturas em andamento e espera as threads; os processos filhos morrem. */
    static void stopAllLoading();

    /** Só o autoteste: quantas aberturas em segundo plano ainda têm thread viva. */
    static int loadingThreadsForTest();

    /** Só o autoteste: quantos processos filhos deste app estão vivos (Windows; 0 nos outros). */
    static int childProcessesForTest();

    /** Amostras somadas pelo isolamento (o bloco de atraso), sem a latência do próprio plugin. */
    int extraLatency() const noexcept   { return fifoLatency; }
    double sampleRate() const noexcept  { return rate; }

    /** Chamado na thread de mensagem quando o processo do plugin cai ou trava. */
    std::function<void (IsolatedPluginInstance&)> onFailure;

    /** (25/12) A abertura em segundo plano terminou, aberta ou não: quem esperava por ela (o congelamento) segue.
        Chamado do temporizador da instância; não apague a instância aqui (use callAsync). */
    std::function<void()> onLoadFinished;

    struct Stats { int blocks = 0, late = 0; };
    Stats stats() const;

    /** Só para o autoteste: derruba o processo filho como uma queda de verdade. */
    void killChildForTest();

    /** Só para o autoteste (28/12): o processo filho fica parado por `ms`, todas as threads (o PC sem CPU). */
    void stallChildForTest (int ms);

    /** Só para o autoteste (28/12): o plugin no filho passa a ter `samples` de latência, como um limitador que
        liga a antecipação depois de aberto. */
    void changeChildLatencyForTest (int samples);

    /** Só para o autoteste: o filho cria o editor do plugin fora da tela, mede e fecha. */
    bool testChildEditor();

    /** Só para o autoteste (25/12): a janela do filho abre fora da tela e sem tomar o foco. */
    static inline bool offscreenEditorForTest = false;

    /** Só para o autoteste: a janela do plugin está aberta no filho. */
    bool childEditorVisibleForTest();

    /** Só para o autoteste: a thread de mensagem do filho fica ocupada por `ms` (um estado pesado carregando). */
    void busyChildForTest (int ms);

    /** Só para o autoteste (26/12): o filho demora isto para devolver o estado (um plugin que não responde), e
        quantas vezes o estado voltou do filho. */
    static inline int stateDelayForTestMs = 0;
    static inline std::atomic<int> freshStatesForTest { 0 };

    /** Prazo do filho para devolver o estado (o autoteste encurta). */
    static inline int stateTimeoutMs = 30000;

    /** O processo do plugin, ou 0 se não está vivo. */
    int childPid() const;

    /** Tempo de CPU (usuário + sistema) gasto pelo processo do plugin até agora, em ms. */
    double childCpuMs() const;

    /** Ainda existe (o aviso de queda guarda o ponteiro até o clique em Recarregar). Thread de mensagem.
        (26/12) Confere também o número da instância: outra no mesmo endereço não conta. */
    static bool isAlive (const IsolatedPluginInstance*, juce::uint64 serial);

    /** Número único desta instância no processo (o endereço se repete depois que uma sai). */
    juce::uint64 serialNumber() const noexcept   { return serial; }

    //==========================================================================
    const juce::String getName() const override   { return desc.name; }
    void fillInPluginDescription (juce::PluginDescription& d) const override   { d = desc; }

    void prepareToPlay (double sampleRate, int blockSize) override;
    void releaseResources() override {}
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using juce::AudioPluginInstance::processBlock;
    bool isBusesLayoutSupported (const BusesLayout&) const override;

    double getTailLengthSeconds() const override   { return 0.0; }
    bool acceptsMidi() const override              { return desc.isInstrument; }
    bool producesMidi() const override             { return false; }

    bool hasEditor() const override                { return true; }
    juce::AudioProcessorEditor* createEditor() override;

    int getNumPrograms() override                  { return 1; }
    int getCurrentProgram() override               { return 0; }
    void setCurrentProgram (int) override          {}
    const juce::String getProgramName (int) override   { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    /** Pede ao filho para mostrar a janela do plugin (a janela é dele, não do app). */
    void showChildEditor();

    /** Pede ao filho para esconder a janela do plugin (a janela do app fechou). */
    void hideChildEditor();

    struct Link;

private:
    IsolatedPluginInstance (const juce::PluginDescription&, const BusesProperties&, int channels);

    static BusesProperties busesFor (const juce::PluginDescription&);
    bool start (juce::String& error);   // processo novo + plugin + último estado
    bool launch (std::unique_ptr<Link>&, juce::String& error);            // memória e processo, sem o plugin
    juce::var loadMessage (const Link&) const;
    bool adopt (std::unique_ptr<Link>, const juce::var& reply, juce::String& error, bool play = true);   // o plugin abriu: passa a tocar
    void finishLoading();               // createLoading(): o temporizador vê se o plugin já abriu
    struct LoadJob;
    bool beginLoading (juce::String& error, std::unique_ptr<Link> retire = {});   // o plugin abre numa thread (que fecha o `retire`); o temporizador termina (finishLoading)
    void abandonLoading();
    static std::mutex& jobsLock();
    static std::vector<std::shared_ptr<LoadJob>>& jobs();   // toda thread de abertura viva: o app espera no fim
    void resetFifo();
    void updateLatency();   // (25/12) efeito parado: latência zero (o som seco passa direto)
    void fail (Health);
    void timerCallback() override;

    const juce::PluginDescription desc;
    std::unique_ptr<Link> link;
    std::shared_ptr<LoadJob> loading;   // createLoading(): o processo cujo plugin ainda está abrindo, numa thread
    double loadRate = 0;
    int loadBlock = 0;
    bool stateChangedWhileLoading = false;
    bool editorWanted = false;   // pediram a janela enquanto abria: mostra quando abrir
    bool openFailed = false;

    // thread de áudio: a de mensagem só pega a trava para trocar de processo ou de tamanho de bloco
    juce::SpinLock audioLock;
    std::atomic<bool> running { false };
    std::atomic<Health> health_ { Health::running };
    double rate = 48000.0;
    int blockSize = 512;
    int fifoLatency = 0;     // o bloco de atraso, em amostras
    int pluginLatency = 0;   // a do plugin, informada pelo filho
    const int numChannels;
    const juce::uint64 serial;

    juce::AudioBuffer<float> fifo;   // saída do filho esperando a vez de tocar
    juce::MidiBuffer pendingMidi;    // MIDI de blocos que não foram ao filho (filho ocupado)
    int fifoRead = 0, fifoLevel = 0;
    bool inFlight = false, inFlightStale = false;
    int inFlightSamples = 0;
    juce::uint32 sentSeq = 0;
    double lateMs = 0;               // atraso acumulado em seguida; passa do limite = travou

    // (25/12) efeito parado deixa passar o som seco; na troca, rampa em vez de estalo (thread de áudio)
    juce::AudioBuffer<float> dryScratch;
    bool dryLast = false;
    // (25/12) a última amostra do plugin que entrou na fila e a última que saiu, por canal: na queda o som desce delas
    // em rampa em vez de pular para zero (a fila, quando o bloco atrasa; a saída, quando o seco assume)
    std::vector<float> lastPushed, lastOut;
    int fadeOutPos = 0;
    int wetFadePos = 1 << 30;   // amostras desde a volta do som do plugin (a rampa acaba em fadeSamples)

    std::atomic<int> statBlocks { 0 }, statLate { 0 };

    juce::MemoryBlock lastState;   // o último estado bom: sai daqui se o filho cair
    juce::String failureText;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (IsolatedPluginInstance)
};

/** Modo filho: o app aberto com --wnl-isolado:<pipe>. Devolve o objeto que mantém a conexão viva;
    nullptr se a linha de comando não é deste modo. O processo sai sozinho quando o app some. */
std::unique_ptr<juce::ChildProcessWorker> startIsolatedPluginWorker (const juce::String& commandLine);

} // namespace whynot
