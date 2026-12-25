#include "IsolatedPlugin.h"
#include "../common/Text.h"
#include "../common/StopThread.h"

#if JUCE_WINDOWS
 #ifndef WIN32_LEAN_AND_MEAN
  #define WIN32_LEAN_AND_MEAN
 #endif
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
 #include <tlhelp32.h>
#endif

#include <algorithm>
#include <cmath>
#include <condition_variable>
#include <mutex>
#include <set>
#include <thread>
#include <utility>

namespace whynot
{

namespace
{
    constexpr const char* workerId = "wnl-isolado";
    constexpr int maxChannels = 8;
    constexpr int maxBlock = 8192;
    constexpr int fadeSamples = 256;   // (25/12) a rampa da troca entre o som do plugin e o som seco
    constexpr int midiBytes = 64 * 1024;
    constexpr double hangAfterMs = 2000.0;   // tanto tempo seguido sem resposta do filho = travou

    // (28/12) o ping do JUCE entre o app e o filho. Com 3 s, o PC carregado (o filho sem CPU uns segundos) dava o
    // filho como perdido, e o plugin como caído. A queda de verdade não depende dele: o pipe quebra na hora e o
    // processAlive() vê o processo morto; a trava vem dos prazos dos pedidos e do áudio (hangAfterMs).
    constexpr int pingTimeoutMs = 20000;

    /** O bloco de áudio que vai e volta. O app escreve a entrada e reqSeq; o filho processa no
        mesmo lugar e escreve doneSeq. Um bloco por vez: o app só manda o próximo depois do anterior. */
    struct SharedBlock
    {
        std::atomic<juce::uint32> reqSeq, doneSeq;
        std::atomic<juce::int32> handling;   // o pedido que a thread de mensagem do filho faz agora: 0 = nenhum, -1 = um sem id
        juce::int32 numSamples, midiSize;
        float audio[maxChannels][maxBlock];
        juce::uint8 midi[midiBytes];   // [int32 posição][int32 tamanho][bytes]...
    };

    static_assert (std::atomic<juce::uint32>::is_always_lock_free, "atomics entre processos precisam ser lock-free");

    juce::MemoryBlock toBlock (const juce::var& v)
    {
        const auto text = juce::JSON::toString (v, true);
        return { text.toRawUTF8(), text.getNumBytesAsUTF8() };
    }

    juce::var fromBlock (const juce::MemoryBlock& mb)   { return juce::JSON::parse (mb.toString()); }

    juce::var object (std::initializer_list<std::pair<const char*, juce::var>> kv)
    {
        auto o = new juce::DynamicObject();

        for (auto& [k, v] : kv)
            o->setProperty (k, v);

        return juce::var (o);
    }

    std::set<const IsolatedPluginInstance*>& liveInstances()   // thread de mensagem
    {
        static std::set<const IsolatedPluginInstance*> s;
        return s;
    }
}

#if JUCE_WINDOWS

//==============================================================================
// Lado do app: o processo filho, o pipe de controle e a memória compartilhada.
struct IsolatedPluginInstance::Link final : public juce::ChildProcessCoordinator
{
    HANDLE mapping = nullptr, reqEvent = nullptr, doneEvent = nullptr, process = nullptr;
    SharedBlock* shared = nullptr;
    juce::String baseName;
    DWORD pid = 0;

    std::mutex lock;
    std::condition_variable replied;
    int nextId = 0, awaiting = 0;
    juce::var reply;
    bool hasReply = false;
    std::atomic<bool> lost { false };
    std::atomic<int> reportedLatency { -1 };   // (28/12) a latência nova que o filho avisou; -1 = nada novo

    ~Link() override
    {
        killWorkerProcess();
        terminate();

        if (shared != nullptr)  UnmapViewOfFile (shared);
        for (auto h : { mapping, reqEvent, doneEvent, process })
            if (h != nullptr) CloseHandle (h);
    }

    bool openShared()
    {
        baseName = "Local\\wnl-iso-" + juce::String::toHexString (juce::Random().nextInt64());
        mapping = CreateFileMappingW (INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, (DWORD) sizeof (SharedBlock),
                                      (baseName + "-mem").toWideCharPointer());
        reqEvent = CreateEventW (nullptr, FALSE, FALSE, (baseName + "-req").toWideCharPointer());
        doneEvent = CreateEventW (nullptr, FALSE, FALSE, (baseName + "-done").toWideCharPointer());

        if (mapping == nullptr || reqEvent == nullptr || doneEvent == nullptr)
            return false;

        shared = static_cast<SharedBlock*> (MapViewOfFile (mapping, FILE_MAP_ALL_ACCESS, 0, 0, sizeof (SharedBlock)));
        return shared != nullptr;   // a memória nova vem zerada: seqs em 0
    }

    /** Manda e espera a resposta com o mesmo id. var() se o filho não respondeu a tempo ou caiu. */
    juce::var request (juce::var message, int timeoutMs)
    {
        std::unique_lock<std::mutex> l (lock);
        const int id = ++nextId;
        awaiting = id;
        hasReply = false;
        message.getDynamicObject()->setProperty ("id", id);
        l.unlock();

        // logo depois de abrir, o filho pode ainda não ter ligado o pipe
        const auto start = juce::Time::getMillisecondCounter();

        while (! lost.load() && ! sendMessageToWorker (toBlock (message)))
        {
            if (juce::Time::getMillisecondCounter() - start > (juce::uint32) juce::jmin (timeoutMs, 5000))
                return {};

            juce::Thread::sleep (20);
        }

        // (25/12) o prazo conta do momento em que o filho larga o pedido anterior: um estado pesado carregando
        // (setState que passou do prazo dele) é lentidão, não trava. Até slowLimitMs; depois disso, travou.
        constexpr double slowLimitMs = 120000.0;
        const double t0 = juce::Time::getMillisecondCounterHiRes();
        double ours = t0;
        l.lock();

        while (! replied.wait_for (l, std::chrono::milliseconds (50), [this] { return hasReply || lost.load(); }))
        {
            const int busyWith = shared != nullptr ? (int) shared->handling.load() : 0;
            const double now = juce::Time::getMillisecondCounterHiRes();

            if (busyWith != 0 && busyWith != id && processAlive())
                ours = now;
            else if (now - ours > timeoutMs)
                break;

            if (now - t0 > slowLimitMs)
                break;
        }

        return hasReply ? reply : juce::var();
    }

    void post (const juce::var& message)
    {
        if (! lost.load())
            sendMessageToWorker (toBlock (message));
    }

    /** (25/12) Quem espera resposta (a thread de abertura) desiste já, como se o filho tivesse caído. */
    void abandon()
    {
        {
            const std::lock_guard<std::mutex> l (lock);
            lost = true;
        }
        replied.notify_all();
    }

    bool processAlive() const   { return process == nullptr || WaitForSingleObject (process, 0) == WAIT_TIMEOUT; }

    void terminate()
    {
        if (process != nullptr && processAlive())
        {
            TerminateProcess (process, 1);
            WaitForSingleObject (process, 2000);
        }
    }

    void adoptProcess (DWORD id)
    {
        pid = id;
        process = OpenProcess (PROCESS_TERMINATE | SYNCHRONIZE | PROCESS_QUERY_LIMITED_INFORMATION, FALSE, id);
    }

private:
    void handleMessageFromWorker (const juce::MemoryBlock& mb) override
    {
        const auto v = fromBlock (mb);

        if (v["event"].toString() == "latency")
        {
            reportedLatency.store (juce::jmax (0, (int) v["latency"]));   // (28/12) o temporizador da instância aplica
            return;
        }

        {
            const std::lock_guard<std::mutex> l (lock);

            if ((int) v["id"] == awaiting)
            {
                reply = v;
                hasReply = true;
            }
        }
        replied.notify_all();
    }

    void handleConnectionLost() override
    {
        {
            const std::lock_guard<std::mutex> l (lock);   // sem a trava, o aviso pode chegar antes de quem espera dormir
            lost = true;
        }
        replied.notify_all();
    }
};

//==============================================================================
namespace
{

    /** A janela que o app mostra no lugar da do plugin: diz que ele roda isolado, a latência e o que fazer. */
    class ProxyEditor final : public juce::AudioProcessorEditor, private juce::Timer
    {
    public:
        explicit ProxyEditor (IsolatedPluginInstance& p) : juce::AudioProcessorEditor (p), owner (p)
        {
            text.setJustificationType (juce::Justification::topLeft);
            addAndMakeVisible (text);
            addAndMakeVisible (showButton);
            addAndMakeVisible (reloadButton);
            showButton.onClick = [this] { owner.showChildEditor(); };
            reloadButton.onClick = [this] { owner.reloadInBackground(); refresh(); };   // (25/12) sem a tela esperar

            setSize (440, 130);
            refresh();
            startTimer (300);
            owner.showChildEditor();
        }

        // (25/12) a janela do plugin fecha junto: sozinha, ela ficava na frente e as mudanças nela não marcavam o projeto
        ~ProxyEditor() override   { owner.hideChildEditor(); }

    private:
        void timerCallback() override   { refresh(); }

        void refresh()
        {
            const auto problem = owner.problem();
            const int extra = owner.extraLatency();
            const auto ms = juce::String (1000.0 * extra / juce::jmax (1.0, owner.sampleRate()), 1);

            text.setText (problem.isNotEmpty()
                              ? problem
                              : owner.getName() + " roda isolado, em outro processo: se ele cair, o app continua.\n"_t
                                    + "Latência extra: " + juce::String (extra) + " amostras (" + ms + " ms), compensada na mixagem."_t,
                          juce::dontSendNotification);
            showButton.setEnabled (problem.isEmpty());
            reloadButton.setVisible (problem.isNotEmpty() && owner.health() != IsolatedPluginInstance::Health::loading);
        }

        void resized() override
        {
            auto r = getLocalBounds().reduced (12);
            auto buttons = r.removeFromBottom (28);
            showButton.setBounds (buttons.removeFromLeft (200));
            buttons.removeFromLeft (8);
            reloadButton.setBounds (buttons.removeFromLeft (120));
            text.setBounds (r);
        }

        IsolatedPluginInstance& owner;
        juce::Label text;
        juce::TextButton showButton { "Mostrar janela do plugin" }, reloadButton { "Recarregar" };
    };
}

//==============================================================================
juce::AudioProcessor::BusesProperties IsolatedPluginInstance::busesFor (const juce::PluginDescription& d)
{
    BusesProperties b;

    if (d.numInputChannels > 0)
        b = b.withInput ("Entrada", juce::AudioChannelSet::canonicalChannelSet (juce::jmin (maxChannels, d.numInputChannels)), true);

    return b.withOutput ("Saída"_t, juce::AudioChannelSet::canonicalChannelSet (juce::jlimit (1, maxChannels, d.numOutputChannels > 0 ? d.numOutputChannels : 2)), true);
}

std::unique_ptr<IsolatedPluginInstance> IsolatedPluginInstance::create (const juce::PluginDescription& d, double sampleRate,
                                                                        int block, juce::String& error)
{
    const int channels = juce::jlimit (1, maxChannels, juce::jmax (d.numInputChannels, d.numOutputChannels > 0 ? d.numOutputChannels : 2));
    std::unique_ptr<IsolatedPluginInstance> p (new IsolatedPluginInstance (d, busesFor (d), channels));
    p->rate = sampleRate > 0.0 ? sampleRate : 48000.0;
    p->blockSize = juce::jlimit (16, maxBlock, block > 0 ? block : 512);

    if (! p->start (error))
        return {};

    return p;
}

/** (24/12) A abertura sem espera: o JUCE só volta do launchWorkerProcess quando o filho liga o pipe, e o plugin leva
    o tempo dele para abrir; os dois esperam nesta thread. Ela fica com o processo: se a instância sair antes,
    o processo morre junto com a tarefa, quando a thread acabar. */
struct IsolatedPluginInstance::LoadJob
{
    std::unique_ptr<Link> link;
    juce::var reply;
    juce::String error;
    std::atomic<bool> done { false };
    std::thread thread;   // jobs() guarda a tarefa até a thread acabar e ser esperada

    // (25/12) o estado que o projeto mandou enquanto abria: a thread de abertura entrega antes de acabar (vale o último)
    std::mutex stateLock;
    juce::MemoryBlock newState;
    bool hasNewState = false;
};

std::mutex& IsolatedPluginInstance::jobsLock()
{
    static std::mutex m;
    return m;
}

std::vector<std::shared_ptr<IsolatedPluginInstance::LoadJob>>& IsolatedPluginInstance::jobs()
{
    static std::vector<std::shared_ptr<LoadJob>> all;
    return all;
}

void IsolatedPluginInstance::stopAllLoading()
{
    std::vector<std::shared_ptr<LoadJob>> all;
    {
        const std::lock_guard<std::mutex> l (jobsLock());
        all.swap (jobs());
    }

    for (auto& job : all)
    {
        job->link->abandon();

        if (job->thread.joinable())
            job->thread.join();

        job->link->killWorkerProcess();   // a instância pode ainda segurar a tarefa: o filho morre já
    }
}

int IsolatedPluginInstance::childProcessesForTest()
{
    const auto snapshot = CreateToolhelp32Snapshot (TH32CS_SNAPPROCESS, 0);

    if (snapshot == INVALID_HANDLE_VALUE)
        return -1;

    int n = 0;
    PROCESSENTRY32W e {};
    e.dwSize = sizeof (e);

    for (BOOL ok = Process32FirstW (snapshot, &e); ok; ok = Process32NextW (snapshot, &e))
        n += e.th32ParentProcessID == GetCurrentProcessId() ? 1 : 0;

    CloseHandle (snapshot);
    return n;
}

int IsolatedPluginInstance::loadingThreadsForTest()
{
    const std::lock_guard<std::mutex> l (jobsLock());
    return (int) std::count_if (jobs().begin(), jobs().end(), [] (auto& j) { return ! j->done.load(); });
}

std::unique_ptr<IsolatedPluginInstance> IsolatedPluginInstance::createLoading (const juce::PluginDescription& d, double sampleRate,
                                                                               int block, juce::String& error)
{
    const int channels = juce::jlimit (1, maxChannels, juce::jmax (d.numInputChannels, d.numOutputChannels > 0 ? d.numOutputChannels : 2));
    std::unique_ptr<IsolatedPluginInstance> p (new IsolatedPluginInstance (d, busesFor (d), channels));
    p->rate = sampleRate > 0.0 ? sampleRate : 48000.0;
    p->blockSize = juce::jlimit (16, maxBlock, block > 0 ? block : 512);

    if (! p->beginLoading (error))
        return {};

    return p;
}

bool IsolatedPluginInstance::beginLoading (juce::String& error, std::unique_ptr<Link> retire)
{
    auto job = std::make_shared<LoadJob>();
    job->link = std::make_unique<Link>();

    if (! job->link->openShared())
    {
        error = "Não deu para criar a memória compartilhada do plugin isolado."_t;
        return false;
    }

    {
        const std::lock_guard<std::mutex> l (jobsLock());

        // as que já acabaram saem (a instância de cada uma pode ainda segurar a tarefa: a thread já foi esperada)
        for (auto it = jobs().begin(); it != jobs().end();)
        {
            if ((*it)->done.load())
            {
                if ((*it)->thread.joinable())
                    (*it)->thread.join();

                it = jobs().erase (it);
            }
            else
            {
                ++it;
            }
        }

        auto* raw = job.get();   // jobs() mantém a tarefa viva até esperar a thread
        job->thread = std::thread ([raw, message = loadMessage (*job->link), exe = juce::File::getSpecialLocation (juce::File::currentExecutableFile),
                                    old = std::shared_ptr<Link> (std::move (retire))] () mutable
        {
            old.reset();   // (25/12) fechar o processo antigo leva segundos: fora da tela

            if (! raw->link->launchWorkerProcess (exe, workerId, pingTimeoutMs))
                raw->error = "O processo do plugin isolado não abriu."_t;
            else
                raw->reply = raw->link->request (message, 30000);

            // (25/12) o estado mudado no meio vai daqui, antes de tocar: a tela não espera e o plugin não toca o preset padrão
            std::unique_lock<std::mutex> stateGuard (raw->stateLock);

            while (raw->hasNewState && (bool) raw->reply["ok"] && ! raw->link->lost.load())
            {
                const auto state = std::exchange (raw->newState, {});
                raw->hasNewState = false;
                stateGuard.unlock();
                raw->link->request (object ({ { "cmd", "setState" }, { "state", state.toBase64Encoding() } }), 10000);
                stateGuard.lock();
            }

            const bool abandoned = raw->link->lost.load();   // tirado do projeto enquanto abria: o filho não fica vivo
            raw->done = true;
            stateGuard.unlock();

            if (abandoned)
                raw->link->killWorkerProcess();
        });

        jobs().push_back (job);
    }

    loading = std::move (job);
    loadRate = rate;
    loadBlock = blockSize;
    openFailed = false;
    failureText.clear();
    health_ = Health::loading;
    fifoLatency = blockSize;   // o bloco do isolamento já se sabe; a latência do plugin chega quando ele abrir
    updateLatency();
    startTimer (20);
    return true;
}

void IsolatedPluginInstance::abandonLoading()
{
    if (auto job = std::exchange (loading, nullptr))
    {
        job->link->abandon();   // a thread sai logo; jobs() a espera depois

        // (25/12) já tinha aberto (a thread acabou antes de ver o abandono): o filho morre aqui
        const std::lock_guard<std::mutex> stateGuard (job->stateLock);

        if (job->done.load())
            if (const auto pid = (DWORD) (juce::int64) job->reply["pid"]; pid != 0)
            {
                job->link->adoptProcess (pid);
                job->link->terminate();
            }
    }
}

void IsolatedPluginInstance::reloadInBackground()
{
    if (loading != nullptr)
        return;   // já abrindo

    {
        const juce::SpinLock::ScopedLockType sl (audioLock);
        running = false;
    }

    std::unique_ptr<Link> old;
    {
        const juce::SpinLock::ScopedLockType sl (audioLock);
        old = std::move (link);
    }

    juce::String error;

    if (! beginLoading (error, std::move (old)))   // a thread de abertura fecha o processo antigo
    {
        health_ = Health::crashed;
        openFailed = true;
        failureText = error;

        if (onFailure)
            onFailure (*this);
    }
}

void IsolatedPluginInstance::finishLoading()
{
    if (! loading->done.load())
        return;   // ainda abrindo (a thread desiste sozinha: 30 s sem resposta)

    const auto job = std::move (loading);

    {
        const std::lock_guard<std::mutex> l (jobsLock());

        if (job->thread.joinable())
            job->thread.join();   // já acabou: volta na hora

        std::erase (jobs(), job);
    }

    juce::String error = job->error;
    const bool resized = loadRate != rate || loadBlock != blockSize;   // o motor preparou outro tamanho enquanto abria

    if (error.isEmpty() && adopt (std::move (job->link), job->reply, error, ! resized))
    {
        if (resized)
            prepareToPlay (rate, blockSize);   // o filho recebe o bloco novo antes do primeiro bloco de áudio

        if (std::exchange (stateChangedWhileLoading, false))
            setStateInformation (lastState.getData(), (int) lastState.getSize());   // o projeto restaurou o estado enquanto abria

        if (std::exchange (editorWanted, false))
            showChildEditor();   // pediram a janela enquanto abria

        if (onLoadFinished)
            onLoadFinished();

        return;
    }

    stopTimer();
    health_ = Health::crashed;
    openFailed = true;
    editorWanted = false;
    failureText = error;

    if (onFailure)
        onFailure (*this);

    if (onLoadFinished)
        onLoadFinished();
}

IsolatedPluginInstance::IsolatedPluginInstance (const juce::PluginDescription& d, const BusesProperties& buses, int channels)
    : juce::AudioPluginInstance (buses), desc (d), numChannels (channels), serial ([] { static juce::uint64 n = 0; return ++n; }())
{
    dryScratch.setSize (numChannels, maxBlock);
    lastPushed.assign ((size_t) numChannels, 0.0f);
    lastOut.assign ((size_t) numChannels, 0.0f);
    liveInstances().insert (this);
}

IsolatedPluginInstance::~IsolatedPluginInstance()
{
    liveInstances().erase (this);
    stopTimer();
    abandonLoading();
    const juce::SpinLock::ScopedLockType sl (audioLock);
    running = false;
    link.reset();
}

bool IsolatedPluginInstance::isAlive (const IsolatedPluginInstance* p, juce::uint64 serialNumber)
{
    return liveInstances().count (p) > 0 && p->serial == serialNumber;
}

bool IsolatedPluginInstance::start (juce::String& error)
{
    std::unique_ptr<Link> next;

    if (! launch (next, error))
        return false;

    const auto reply = next->request (loadMessage (*next), 30000);
    return adopt (std::move (next), reply, error);
}

bool IsolatedPluginInstance::launch (std::unique_ptr<Link>& next, juce::String& error)
{
    next = std::make_unique<Link>();

    if (! next->openShared())
    {
        error = "Não deu para criar a memória compartilhada do plugin isolado."_t;
        return false;
    }

    if (! next->launchWorkerProcess (juce::File::getSpecialLocation (juce::File::currentExecutableFile), workerId, pingTimeoutMs))
    {
        error = "O processo do plugin isolado não abriu."_t;
        return false;
    }

    return true;
}

juce::var IsolatedPluginInstance::loadMessage (const Link& next) const
{
    return object ({ { "cmd", "load" },
                     { "desc", desc.createXml()->toString (juce::XmlElement::TextFormat().singleLine().withoutHeader()) },
                     { "rate", rate }, { "block", blockSize }, { "channels", numChannels },
                     { "shm", next.baseName },
                     { "state", lastState.isEmpty() ? juce::String() : lastState.toBase64Encoding() } });
}

bool IsolatedPluginInstance::adopt (std::unique_ptr<Link> next, const juce::var& reply, juce::String& error, bool play)
{
    if (! (bool) reply["ok"])
    {
        error = desc.name + " não abriu no processo isolado"_t
                    + (reply["error"].toString().isNotEmpty() ? ": " + reply["error"].toString()
                                                               : juce::String (next->lost ? " (o processo caiu)." : " (sem resposta)."));
        return false;
    }

    next->adoptProcess ((DWORD) (juce::int64) reply["pid"]);

    {
        const juce::SpinLock::ScopedLockType sl (audioLock);
        link = std::move (next);
        pluginLatency = (int) reply["latency"];
        fifoLatency = blockSize;
        resetFifo();
        running = play;   // (25/12) false: o motor mudou o bloco enquanto abria; liga depois do prepare com o bloco novo
        health_ = Health::running;
        failureText.clear();
    }

    openFailed = false;
    updateLatency();
    startTimer (100);
    return true;
}

bool IsolatedPluginInstance::reload (juce::String& error)
{
    abandonLoading();   // ainda abrindo (createLoading): este pedido manda mais

    {
        const juce::SpinLock::ScopedLockType sl (audioLock);
        running = false;
    }

    std::unique_ptr<Link> old;
    {
        const juce::SpinLock::ScopedLockType sl (audioLock);
        old = std::move (link);
    }
    old.reset();   // fora da trava: fechar o processo antigo pode demorar

    if (start (error))
        return true;

    health_ = Health::crashed;
    failureText = error;
    return false;
}

void IsolatedPluginInstance::resetFifo()
{
    // capacidade: no pior caso (um bloco descartado) a fila chega a latência + um bloco
    fifo.setSize (numChannels, 2 * maxBlock + 16, false, false, true);
    fifo.clear();
    fifoRead = 0;
    fifoLevel = fifoLatency;   // começa com um bloco de silêncio: é o atraso
    inFlight = inFlightStale = false;
    inFlightSamples = 0;
    lateMs = 0;   // sentSeq só sobe: o filho ignora um seq igual ao último que fez
    // (25/12) a rampa do bloco atrasado parte de zero no processo novo, não da última amostra do que caiu
    std::fill (lastPushed.begin(), lastPushed.end(), 0.0f);
    fadeOutPos = 0;
}

bool IsolatedPluginInstance::stopped() const
{
    const auto h = health_.load();
    return h == Health::crashed || h == Health::hung
        || (h == Health::running && (link == nullptr || link->lost.load() || ! link->processAlive()));
}

void IsolatedPluginInstance::updateLatency()
{
    setLatencySamples (running.load() || desc.isInstrument ? fifoLatency + pluginLatency : 0);
}

void IsolatedPluginInstance::prepareToPlay (double sampleRate, int block)
{
    // (25/12) abriu com outro bloco (adopt sem tocar): também prepara, e só então toca
    const bool wasRunning = link != nullptr && (running.load() || (health_.load() == Health::running && loading == nullptr));

    {
        const juce::SpinLock::ScopedLockType sl (audioLock);
        running = false;   // o filho troca de tamanho de bloco sem nada em voo
        rate = sampleRate > 0.0 ? sampleRate : rate;
        blockSize = juce::jlimit (16, maxBlock, block > 0 ? block : blockSize);
        pendingMidi.ensureSize (midiBytes);

        if (loading != nullptr)
            fifoLatency = blockSize;   // ainda abrindo: o bloco do isolamento acompanha
    }

    if (wasRunning)
    {
        const auto reply = link->request (object ({ { "cmd", "prepare" }, { "rate", rate }, { "block", blockSize } }), 10000);

        if (! (bool) reply["ok"])
        {
            fail (link->lost.load() ? Health::crashed : Health::hung);
        }
        else
        {
            const juce::SpinLock::ScopedLockType sl (audioLock);
            pluginLatency = (int) reply["latency"];
            fifoLatency = blockSize;
            resetFifo();
            running = true;
        }
    }

    updateLatency();
}

bool IsolatedPluginInstance::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    // o layout é o que o plugin tinha no scan: o filho abre o plugin com o layout padrão dele
    return layouts.getMainInputChannels() == getMainBusNumInputChannels()
        && layouts.getMainOutputChannels() == getMainBusNumOutputChannels();
}

void IsolatedPluginInstance::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    const int n = buffer.getNumSamples();
    const juce::SpinLock::ScopedTryLockType tl (audioLock);

    if (! tl.isLocked() || ! running.load() || link == nullptr || n > fifoLatency || n <= 0)
    {
        // (25/12) efeito parado (abrindo, não abriu, caiu, travou): o som seco passa, com rampa na entrada; instrumento: mudo
        // a última amostra do plugin desce em rampa enquanto o seco sobe (antes pulava dela para zero)
        const bool firstStill = ! std::exchange (dryLast, true) && n > 0;

        if (desc.isInstrument)
            buffer.clear();
        else if (firstStill)
            for (int ch = 0; ch < buffer.getNumChannels(); ++ch)
                buffer.applyGainRamp (ch, 0, n, 0.0f, 1.0f);

        if (firstStill)
        {
            for (int ch = 0; ch < juce::jmin (buffer.getNumChannels(), numChannels); ++ch)
            {
                auto* w = buffer.getWritePointer (ch);

                for (int i = 0; i < n; ++i)
                    w[i] += lastOut[(size_t) ch] * (1.0f - (float) (i + 1) / (float) n);
            }

            std::fill (lastOut.begin(), lastOut.end(), 0.0f);
        }

        midi.clear();
        return;
    }

    auto* sh = link->shared;
    ++statBlocks;

    auto push = [this] (const SharedBlock* from, int count)   // from = nullptr: silêncio
    {
        const int size = fifo.getNumSamples();
        int write = (fifoRead + fifoLevel) % size;

        for (int i = 0; i < count;)
        {
            const int chunk = juce::jmin (count - i, size - write);

            for (int ch = 0; ch < numChannels; ++ch)
            {
                if (from != nullptr)
                {
                    fifo.copyFrom (ch, write, from->audio[ch] + i, chunk);

                    // (24/12) o plugin devolveu NaN ou infinito: vira silêncio aqui, não chega ao app
                    auto* w = fifo.getWritePointer (ch, write);

                    for (int k = 0; k < chunk; ++k)
                        if (! std::isfinite (w[k]))
                            w[k] = 0.0f;

                    lastPushed[(size_t) ch] = w[chunk - 1];
                }
                else
                {
                    // (25/12) no lugar do bloco que não veio, o som desce em rampa da última amostra (antes pulava para zero)
                    auto* w = fifo.getWritePointer (ch, write);

                    for (int k = 0; k < chunk; ++k)
                        w[k] = lastPushed[(size_t) ch] * juce::jmax (0.0f, 1.0f - (float) (fadeOutPos + k + 1) / (float) fadeSamples);
                }
            }

            if (from != nullptr)
                fadeOutPos = 0;
            else if ((fadeOutPos += chunk) >= fadeSamples)
                std::fill (lastPushed.begin(), lastPushed.end(), 0.0f);

            i += chunk;
            write = (write + chunk) % size;
        }

        fifoLevel += count;
    };

    // 1. a resposta do bloco anterior: o filho teve um bloco inteiro para processar
    if (inFlight)
    {
        bool done = sh->doneSeq.load (std::memory_order_acquire) == sentSeq;
        double waited = 0;

        if (! done)
        {
            // ao vivo espera no máximo meio bloco (o resto do tempo é do motor); no export, o quanto precisar
            const double budget = isNonRealtime() ? hangAfterMs : juce::jmax (1.0, 500.0 * n / rate);
            const double t0 = juce::Time::getMillisecondCounterHiRes();

            while (! done && waited < budget)
            {
                WaitForSingleObject (link->doneEvent, (DWORD) juce::jmax (1.0, std::ceil (budget - waited)));
                done = sh->doneSeq.load (std::memory_order_acquire) == sentSeq;
                waited = juce::Time::getMillisecondCounterHiRes() - t0;
            }
        }

        if (done)
        {
            if (! inFlightStale)
                push (sh, inFlightSamples);

            inFlight = false;
            lateMs = 0;
        }
        else
        {
            ++statLate;

            if (! inFlightStale)
            {
                push (nullptr, inFlightSamples);   // atrasou: no lugar dele toca silêncio, o atraso fica igual
                inFlightStale = true;
            }

            lateMs += isNonRealtime() ? hangAfterMs + 1.0 : 1000.0 * n / rate;

            if (lateMs > hangAfterMs)
            {
                running = false;
                health_ = Health::hung;   // a thread de mensagem mata o processo (timerCallback)
            }
        }
    }

    // 2. o bloco de agora vai para o filho; se ele ainda está ocupado, este bloco vira silêncio
    if (! inFlight && running.load())
    {
        const int inChannels = juce::jmin (buffer.getNumChannels(), numChannels);

        for (int ch = 0; ch < numChannels; ++ch)
        {
            if (ch < inChannels)
                std::memcpy (sh->audio[ch], buffer.getReadPointer (ch), sizeof (float) * (size_t) n);
            else
                std::fill (sh->audio[ch], sh->audio[ch] + n, 0.0f);
        }

        int used = 0;

        // o MIDI de blocos descartados vai no começo deste (note-off perdido prende a nota no plugin)
        if (! pendingMidi.isEmpty())
        {
            midi.addEvents (pendingMidi, 0, -1, 0);
            pendingMidi.clear();
        }

        for (const auto m : midi)
        {
            const int size = m.numBytes;

            if (used + 8 + size > midiBytes)
                break;

            const juce::int32 header[2] = { m.samplePosition, size };
            std::memcpy (sh->midi + used, header, sizeof (header));
            std::memcpy (sh->midi + used + 8, m.data, (size_t) size);
            used += 8 + size;
        }

        sh->midiSize = used;
        sh->numSamples = n;
        sh->reqSeq.store (++sentSeq, std::memory_order_release);
        SetEvent (link->reqEvent);
        inFlight = true;
        inFlightStale = false;
        inFlightSamples = n;
    }
    else
    {
        push (nullptr, n);

        for (const auto m : midi)
            pendingMidi.addEvent (m.data, m.numBytes, 0);
    }

    // (25/12) voltou do som seco: ele sai em rampa por cima do silêncio do atraso, e o som do plugin entra em rampa
    const bool fromDry = std::exchange (dryLast, false);

    if (fromDry)
    {
        for (int ch = 0; ch < juce::jmin (buffer.getNumChannels(), dryScratch.getNumChannels()); ++ch)
            dryScratch.copyFrom (ch, 0, buffer, ch, 0, n);

        wetFadePos = -fifoLatency;
    }

    // 3. toca o que está na frente da fila: sempre exatamente fifoLatency amostras atrás da entrada
    const int size = fifo.getNumSamples();

    for (int i = 0; i < n;)
    {
        const int chunk = juce::jmin (n - i, size - fifoRead);

        for (int ch = 0; ch < buffer.getNumChannels(); ++ch)
        {
            if (ch < numChannels)
                buffer.copyFrom (ch, i, fifo, ch, fifoRead, chunk);
            else
                buffer.clear (ch, i, chunk);
        }

        i += chunk;
        fifoRead = (fifoRead + chunk) % size;
    }

    fifoLevel -= n;

    if (wetFadePos < fadeSamples)
    {
        for (int i = 0; i < n; ++i)
        {
            const float g = juce::jlimit (0.0f, 1.0f, (float) (wetFadePos + i) / (float) fadeSamples);

            for (int ch = 0; ch < buffer.getNumChannels(); ++ch)
                buffer.setSample (ch, i, buffer.getSample (ch, i) * g);
        }

        wetFadePos += n;
    }

    if (fromDry && ! desc.isInstrument)
        for (int ch = 0; ch < juce::jmin (buffer.getNumChannels(), dryScratch.getNumChannels()); ++ch)
            buffer.addFromWithRamp (ch, 0, dryScratch.getReadPointer (ch), n, 1.0f, 0.0f);

    for (int ch = 0; ch < juce::jmin (buffer.getNumChannels(), numChannels); ++ch)
        lastOut[(size_t) ch] = buffer.getSample (ch, n - 1);

    midi.clear();
}

void IsolatedPluginInstance::timerCallback()
{
    if (loading != nullptr)
    {
        finishLoading();
        return;
    }

    if (! failureText.isEmpty())
        return;   // já avisou

    // (28/12) o plugin mudou a latência dele (antecipação ligada): a compensação da mixagem (PDC) acompanha
    if (link != nullptr)
        if (const int latency = link->reportedLatency.exchange (-1); latency >= 0 && latency != pluginLatency)
        {
            {
                const juce::SpinLock::ScopedLockType sl (audioLock);
                pluginLatency = latency;
            }

            updateLatency();
        }

    if (health_.load() == Health::hung)
        fail (Health::hung);
    else if (link == nullptr || link->lost.load() || ! link->processAlive())
        fail (Health::crashed);
}

void IsolatedPluginInstance::fail (Health h)
{
    {
        const juce::SpinLock::ScopedLockType sl (audioLock);
        running = false;
    }

    health_ = h;
    updateLatency();
    const auto silentText = [this] { return desc.isInstrument ? "O canal ficou mudo."_t : "O som passa sem o efeito."_t; };
    failureText = h == Health::hung
                      ? desc.name + " travou no processo isolado e foi parado. "_t + silentText() + " O projeto continua salvável."_t
                      : desc.name + " caiu no processo isolado. "_t + silentText() + " O projeto continua salvável."_t;

    if (link != nullptr)
        link->terminate();

    if (onFailure)
        onFailure (*this);
}

juce::String IsolatedPluginInstance::problem() const
{
    if (running.load())
        return {};

    if (health_.load() == Health::loading)
        return desc.name + " está abrindo no processo isolado."_t;

    return failureText.isNotEmpty() ? failureText : desc.name + " está parado."_t;
}

void IsolatedPluginInstance::getStateInformation (juce::MemoryBlock& dest)
{
    if (link != nullptr && running.load())
    {
        const auto reply = link->request (object ({ { "cmd", "getState" }, { "delayMs", stateDelayForTestMs } }), stateTimeoutMs);

        if ((bool) reply["ok"])
        {
            juce::MemoryBlock fresh;

            if (fresh.fromBase64Encoding (reply["state"].toString()))
            {
                lastState = fresh;
                ++freshStatesForTest;
            }
        }
        else if (running.load() && ! link->lost.load())
        {
            // (26/12) não devolveu o estado no prazo (30 s), parado no próprio pedido (o anterior a ele já conta à parte):
            // travou. Antes o arquivo saía com o último estado lido, calado; agora a barra avisa, como numa trava
            fail (Health::hung);
        }
    }

    dest = lastState;   // caiu ou não respondeu: o último estado bom
}

void IsolatedPluginInstance::setStateInformation (const void* data, int size)
{
    lastState = juce::MemoryBlock (data, (size_t) juce::jmax (0, size));

    if (loading != nullptr)
    {
        const std::lock_guard<std::mutex> stateGuard (loading->stateLock);

        if (! loading->done.load())
        {
            loading->newState = lastState;   // (25/12) a thread de abertura entrega
            loading->hasNewState = true;
        }
        else
        {
            stateChangedWhileLoading = true;   // ela já acabou: vai no finishLoading
        }
    }

    if (link != nullptr && running.load())
        link->request (object ({ { "cmd", "setState" }, { "state", lastState.toBase64Encoding() } }), 10000);
}

juce::AudioProcessorEditor* IsolatedPluginInstance::createEditor()
{
    return new ProxyEditor (*this);
}

void IsolatedPluginInstance::showChildEditor()
{
    if (link == nullptr || ! running.load())
    {
        editorWanted = loading != nullptr;   // (25/12) abrindo ainda: mostra quando abrir
        return;
    }

    if (offscreenEditorForTest)
    {
        link->post (object ({ { "cmd", "showEditor" }, { "offscreen", true } }));
        return;
    }

    AllowSetForegroundWindow (link->pid);   // a janela do filho pode vir para a frente
    link->post (object ({ { "cmd", "showEditor" } }));
}

void IsolatedPluginInstance::hideChildEditor()
{
    editorWanted = false;

    if (link != nullptr && running.load())
        link->post (object ({ { "cmd", "hideEditor" } }));
}

bool IsolatedPluginInstance::childEditorVisibleForTest()
{
    return link != nullptr && running.load() && (bool) link->request (object ({ { "cmd", "editorVisible" } }), 10000)["visible"];
}

void IsolatedPluginInstance::changeChildLatencyForTest (int samples)
{
    if (link != nullptr)
        link->post (object ({ { "cmd", "testLatency" }, { "latency", samples } }));
}

void IsolatedPluginInstance::busyChildForTest (int ms)
{
    if (link != nullptr)
        link->post (object ({ { "cmd", "busy" }, { "ms", ms } }));
}

bool IsolatedPluginInstance::testChildEditor()
{
    return link != nullptr && running.load() && (bool) link->request (object ({ { "cmd", "testEditor" } }), 10000)["ok"];
}

IsolatedPluginInstance::Stats IsolatedPluginInstance::stats() const
{
    return { statBlocks.load(), statLate.load() };
}

void IsolatedPluginInstance::killChildForTest()
{
    if (link != nullptr && link->process != nullptr)
        TerminateProcess (link->process, 0xDEAD);
}

void IsolatedPluginInstance::stallChildForTest (int ms)
{
    // o filho inteiro parado (todas as threads, a do ping também), como num PC sem CPU sobrando
    using NtProcessFn = LONG (NTAPI*) (HANDLE);
    const auto ntdll = GetModuleHandleW (L"ntdll.dll");
    const auto suspend = ntdll != nullptr ? reinterpret_cast<NtProcessFn> (reinterpret_cast<void*> (GetProcAddress (ntdll, "NtSuspendProcess"))) : nullptr;
    const auto resume = ntdll != nullptr ? reinterpret_cast<NtProcessFn> (reinterpret_cast<void*> (GetProcAddress (ntdll, "NtResumeProcess"))) : nullptr;
    const HANDLE process = link != nullptr ? OpenProcess (PROCESS_SUSPEND_RESUME, FALSE, link->pid) : nullptr;

    if (process != nullptr && suspend != nullptr && resume != nullptr && suspend (process) >= 0)
    {
        juce::Thread::sleep (ms);
        resume (process);
    }

    if (process != nullptr)
        CloseHandle (process);
}

double IsolatedPluginInstance::childCpuMs() const
{
    FILETIME created, exited, kernel, user;

    if (link == nullptr || link->process == nullptr || ! GetProcessTimes (link->process, &created, &exited, &kernel, &user))
        return 0;

    auto ms = [] (FILETIME t) { return (double) (((juce::uint64) t.dwHighDateTime << 32) | t.dwLowDateTime) / 10000.0; };
    return ms (kernel) + ms (user);
}

int IsolatedPluginInstance::childPid() const
{
    return link != nullptr && link->processAlive() ? (int) link->pid : 0;
}

//==============================================================================
// Lado do filho: abre o plugin, processa os blocos e mostra a janela.
namespace
{
    class Worker final : public juce::ChildProcessWorker, private juce::Thread, private juce::AudioProcessorListener
    {
    public:
        Worker() : juce::Thread ("wnl isolado: áudio") {}

        ~Worker() override
        {
            whynot::stopThreadWithoutKilling (*this, 2000);
            window.reset();

            if (plugin != nullptr)
                plugin->removeListener (this);

            plugin.reset();

            if (shared != nullptr)  UnmapViewOfFile (shared);
            for (auto h : { mapping, reqEvent, doneEvent })
                if (h != nullptr) CloseHandle (h);
        }

    private:
        void handleMessageFromCoordinator (const juce::MemoryBlock& mb) override
        {
            // o plugin só é tocado na thread de mensagem (menos o processBlock)
            juce::MessageManager::callAsync ([this, v = fromBlock (mb)] { handle (v); });
        }

        void audioProcessorChanged (juce::AudioProcessor* p, const ChangeDetails& details) override
        {
            if (details.latencyChanged && p != nullptr)
                sendMessageToCoordinator (toBlock (object ({ { "event", "latency" }, { "latency", p->getLatencySamples() } })));
        }

        void audioProcessorParameterChanged (juce::AudioProcessor*, int, float) override {}

        void handleConnectionLost() override
        {
            // o app sumiu ou mandou fechar: sai na hora, sem depender da thread de mensagem (que pode estar travada)
            TerminateProcess (GetCurrentProcess(), 0);
        }

        void answer (const juce::var& request, juce::var reply)
        {
            reply.getDynamicObject()->setProperty ("id", request["id"]);
            sendMessageToCoordinator (toBlock (reply));
        }

        void handle (const juce::var& v)
        {
            if (shared != nullptr)
                shared->handling.store (v["id"].isVoid() ? -1 : (int) v["id"]);

            handleCommand (v);

            if (shared != nullptr)
                shared->handling.store (0);
        }

        void handleCommand (const juce::var& v)
        {
            const auto cmd = v["cmd"].toString();

            if (cmd == "load")
            {
                juce::String error;
                const bool ok = load (v, error);
                answer (v, object ({ { "ok", ok }, { "error", error }, { "pid", (juce::int64) GetCurrentProcessId() },
                                     { "latency", plugin != nullptr ? plugin->getLatencySamples() : 0 } }));
            }
            else if (cmd == "prepare" && plugin != nullptr)
            {
                {
                    const juce::ScopedLock sl (processLock);
                    plugin->releaseResources();
                    plugin->prepareToPlay ((double) v["rate"], (int) v["block"]);
                    lastDone = shared->reqSeq.load();   // bloco pedido antes do prepare não é processado
                    shared->doneSeq.store (lastDone, std::memory_order_release);
                }
                answer (v, object ({ { "ok", true }, { "latency", plugin->getLatencySamples() } }));
            }
            else if (cmd == "getState" && plugin != nullptr)
            {
                if ((int) v["delayMs"] > 0)
                    juce::Thread::sleep (juce::jmin (60000, (int) v["delayMs"]));   // só o autoteste: um plugin que não responde

                juce::MemoryBlock state;
                plugin->getStateInformation (state);
                answer (v, object ({ { "ok", true }, { "state", state.toBase64Encoding() } }));
            }
            else if (cmd == "setState" && plugin != nullptr)
            {
                juce::MemoryBlock state;
                const bool ok = state.fromBase64Encoding (v["state"].toString());

                if (ok)
                    plugin->setStateInformation (state.getData(), (int) state.getSize());

                answer (v, object ({ { "ok", ok } }));
            }
            else if (cmd == "showEditor" && plugin != nullptr)
            {
                showEditor ((bool) v["offscreen"]);
            }
            else if (cmd == "hideEditor")
            {
                if (window != nullptr)
                    window->setVisible (false);
            }
            else if (cmd == "editorVisible")
            {
                answer (v, object ({ { "ok", true }, { "visible", window != nullptr && window->isVisible() } }));
            }
            else if (cmd == "testLatency" && plugin != nullptr)
            {
                plugin->setLatencySamples (juce::jlimit (0, 1 << 20, (int) v["latency"]));   // só o autoteste: avisa os ouvintes
            }
            else if (cmd == "busy")
            {
                juce::Thread::sleep (juce::jlimit (0, 60000, (int) v["ms"]));   // só o autoteste: um plugin lento
            }
            else if (cmd == "testEditor" && plugin != nullptr)
            {
                // o autoteste não abre janela na tela: só cria o editor do plugin, mede e fecha
                std::unique_ptr<juce::AudioProcessorEditor> editor (window == nullptr ? plugin->createEditorAndMakeActive() : nullptr);
                const bool ok = window != nullptr || (editor != nullptr && editor->getWidth() > 0 && editor->getHeight() > 0);
                editor.reset();
                answer (v, object ({ { "ok", ok } }));
            }
            else
            {
                answer (v, object ({ { "ok", false }, { "error", "comando desconhecido: " + cmd } }));
            }
        }

        bool load (const juce::var& v, juce::String& error)
        {
            const auto xml = juce::parseXML (v["desc"].toString());
            juce::PluginDescription d;

            if (xml == nullptr || ! d.loadFromXml (*xml))
            {
                error = "descrição do plugin inválida"_t;
                return false;
            }

            const auto base = v["shm"].toString();
            mapping = OpenFileMappingW (FILE_MAP_ALL_ACCESS, FALSE, (base + "-mem").toWideCharPointer());
            reqEvent = OpenEventW (EVENT_ALL_ACCESS, FALSE, (base + "-req").toWideCharPointer());
            doneEvent = OpenEventW (EVENT_ALL_ACCESS, FALSE, (base + "-done").toWideCharPointer());
            shared = mapping != nullptr ? static_cast<SharedBlock*> (MapViewOfFile (mapping, FILE_MAP_ALL_ACCESS, 0, 0, sizeof (SharedBlock))) : nullptr;

            if (shared == nullptr || reqEvent == nullptr || doneEvent == nullptr)
            {
                error = "memória compartilhada não abriu"_t;
                return false;
            }

            channels = juce::jlimit (1, maxChannels, (int) v["channels"]);
            juce::VST3PluginFormat format;
            plugin = format.createInstanceFromDescription (d, (double) v["rate"], (int) v["block"], error);

            if (plugin == nullptr)
                return false;

            if (juce::jmax (plugin->getTotalNumInputChannels(), plugin->getTotalNumOutputChannels()) > channels)
            {
                error = "o plugin pede mais canais do que o scan registrou"_t;
                plugin.reset();
                return false;
            }

            juce::MemoryBlock state;

            if (v["state"].toString().isNotEmpty() && state.fromBase64Encoding (v["state"].toString()))
                plugin->setStateInformation (state.getData(), (int) state.getSize());

            plugin->prepareToPlay ((double) v["rate"], (int) v["block"]);
            plugin->addListener (this);   // (28/12) a latência que o plugin muda depois (antecipação ligada) vai para o app
            lastDone = shared->doneSeq.load();
            startThread (juce::Thread::Priority::highest);
            return true;
        }

        void run() override
        {
            juce::MidiBuffer midi;
            midi.ensureSize (midiBytes);

            while (! threadShouldExit())
            {
                if (WaitForSingleObject (reqEvent, 100) != WAIT_OBJECT_0)
                    continue;

                const juce::ScopedLock sl (processLock);
                const auto seq = shared->reqSeq.load (std::memory_order_acquire);

                if (seq == lastDone)
                    continue;

                const int n = juce::jlimit (0, maxBlock, (int) shared->numSamples);
                float* chans[maxChannels];

                for (int ch = 0; ch < channels; ++ch)
                    chans[ch] = shared->audio[ch];

                juce::AudioBuffer<float> buffer (chans, channels, n);

                midi.clear();

                for (int used = 0; used + 8 <= shared->midiSize;)
                {
                    juce::int32 header[2];
                    std::memcpy (header, shared->midi + used, sizeof (header));

                    if (header[1] <= 0 || used + 8 + header[1] > shared->midiSize)
                        break;

                    midi.addEvent (shared->midi + used + 8, header[1], juce::jlimit (0, juce::jmax (0, n - 1), (int) header[0]));
                    used += 8 + header[1];
                }

                plugin->processBlock (buffer, midi);
                lastDone = seq;
                shared->doneSeq.store (seq, std::memory_order_release);
                SetEvent (doneEvent);
            }
        }

        void showEditor (bool offscreen)
        {
            if (window == nullptr)
            {
                struct Window final : juce::DocumentWindow
                {
                    explicit Window (const juce::String& name)
                        : juce::DocumentWindow (name, juce::Colours::black, juce::DocumentWindow::closeButton) {}
                    void closeButtonPressed() override   { setVisible (false); }
                };

                auto* editor = plugin->createEditorAndMakeActive();

                if (editor == nullptr)
                    return;

                window = std::make_unique<Window> (plugin->getName() + " (isolado)");
                window->setUsingNativeTitleBar (true);
                window->setContentOwned (editor, true);
                window->setAlwaysOnTop (true);
                window->centreWithSize (window->getWidth(), window->getHeight());
            }

            if (offscreen)
            {
                window->setTopLeftPosition (-30000, -30000);   // o autoteste: fora da tela, sem roubar o foco
                window->setVisible (true);
                return;
            }

            window->setVisible (true);
            window->toFront (true);
        }

        std::unique_ptr<juce::AudioPluginInstance> plugin;
        std::unique_ptr<juce::DocumentWindow> window;
        juce::CriticalSection processLock;
        HANDLE mapping = nullptr, reqEvent = nullptr, doneEvent = nullptr;
        SharedBlock* shared = nullptr;
        juce::uint32 lastDone = 0;
        int channels = 2;
    };
}

std::unique_ptr<juce::ChildProcessWorker> startIsolatedPluginWorker (const juce::String& commandLine)
{
    if (! commandLine.contains (juce::String ("--") + workerId + ":"))
        return {};

    // sem janelas de "o programa parou de funcionar": o processo some e o app percebe
    SetErrorMode (SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX | SEM_NOOPENFILEERRORBOX);

    auto worker = std::make_unique<Worker>();

    if (! worker->initialiseFromCommandLine (commandLine, workerId, pingTimeoutMs))
        return {};

    return worker;
}

// shortcut: só Windows (Win32 para memória e eventos); Mac/Linux precisam de shm_open e semáforos quando houver build lá
#else

//==============================================================================
// Fora do Windows: nada abre isolado (o AppController abre o plugin no próprio app). Estes corpos só existem
// para o app linkar; create() nunca devolve um objeto, então o resto não chega a rodar.
struct IsolatedPluginInstance::Link {};

std::unique_ptr<IsolatedPluginInstance> IsolatedPluginInstance::create (const juce::PluginDescription&, double, int, juce::String& error)
{
    error = "Rodar isolado só existe no Windows por enquanto."_t;
    return {};
}

std::unique_ptr<IsolatedPluginInstance> IsolatedPluginInstance::createLoading (const juce::PluginDescription& d, double r, int b, juce::String& error)
{
    return create (d, r, b, error);
}

IsolatedPluginInstance::~IsolatedPluginInstance() = default;
juce::String IsolatedPluginInstance::problem() const                                  { return failureText; }
bool IsolatedPluginInstance::stopped() const                                          { return false; }
bool IsolatedPluginInstance::reload (juce::String& error)                             { error = "Rodar isolado só existe no Windows por enquanto."_t; return false; }
IsolatedPluginInstance::Stats IsolatedPluginInstance::stats() const                   { return {}; }
void IsolatedPluginInstance::killChildForTest()                                       {}
void IsolatedPluginInstance::stallChildForTest (int)                                  {}
bool IsolatedPluginInstance::testChildEditor()                                        { return false; }
bool IsolatedPluginInstance::childEditorVisibleForTest()                              { return false; }
void IsolatedPluginInstance::busyChildForTest (int)                                   {}
void IsolatedPluginInstance::changeChildLatencyForTest (int)                          {}
int IsolatedPluginInstance::childPid() const                                          { return 0; }
double IsolatedPluginInstance::childCpuMs() const                                     { return 0.0; }
bool IsolatedPluginInstance::isAlive (const IsolatedPluginInstance* p, juce::uint64 s)   { return liveInstances().count (p) > 0 && p->serial == s; }
void IsolatedPluginInstance::prepareToPlay (double, int)                              {}
void IsolatedPluginInstance::processBlock (juce::AudioBuffer<float>& b, juce::MidiBuffer&)   { b.clear(); }
bool IsolatedPluginInstance::isBusesLayoutSupported (const BusesLayout&) const        { return false; }
juce::AudioProcessorEditor* IsolatedPluginInstance::createEditor()                    { return nullptr; }
void IsolatedPluginInstance::getStateInformation (juce::MemoryBlock& m)               { m = lastState; }
void IsolatedPluginInstance::setStateInformation (const void*, int)                   {}
void IsolatedPluginInstance::showChildEditor()                                        {}
void IsolatedPluginInstance::hideChildEditor()                                        {}
void IsolatedPluginInstance::timerCallback()                                          {}
void IsolatedPluginInstance::reloadInBackground()                                     {}
void IsolatedPluginInstance::stopAllLoading()                                         {}
int IsolatedPluginInstance::loadingThreadsForTest()                                   { return 0; }
int IsolatedPluginInstance::childProcessesForTest()                                   { return 0; }

std::unique_ptr<juce::ChildProcessWorker> startIsolatedPluginWorker (const juce::String&)
{
    return {};
}

#endif

int& IsolatedPluginInstance::OpenInBackground::depth()
{
    thread_local int d = 0;   // por thread: o render pode montar noutra
    return d;
}

} // namespace whynot
