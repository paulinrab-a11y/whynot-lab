#include "StemSeparator.h"
#include "../common/StopThread.h"

namespace whynot
{

namespace
{
    // a ordem do modelo é bateria, baixo, resto, voz; a dos arquivos (e da playlist) começa pela voz
    constexpr int fileToModel[4] { 3, 0, 1, 2 };

    /** Lê o áudio inteiro em estéreo a 44,1 kHz (mono vira os dois lados). */
    juce::String readStereo44k (const juce::File& file, std::vector<float>& left, std::vector<float>& right)
    {
        juce::AudioFormatManager formats;
        formats.registerBasicFormats();
        std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (file));

        if (reader == nullptr)
            return "Não consegui ler o áudio: "_t + file.getFullPathName();

        if (reader->lengthInSamples <= 0 || reader->sampleRate <= 0.0)
            return "O áudio está vazio: "_t + file.getFullPathName();

        if (reader->lengthInSamples > (juce::int64) reader->sampleRate * 60 * 20)
            return "Áudio longo demais para separar (o limite é 20 minutos)."_t;

        const int n = (int) reader->lengthInSamples;
        juce::AudioBuffer<float> in (2, n);
        reader->read (&in, 0, n, 0, true, true);

        if (reader->numChannels == 1)
            in.copyFrom (1, 0, in, 0, 0, n);

        const double ratio = reader->sampleRate / stems::modelRate;
        const int out = (int) std::ceil (n / ratio);
        left.assign ((size_t) out, 0.0f);
        right.assign ((size_t) out, 0.0f);

        if (std::abs (ratio - 1.0) < 1.0e-9)
        {
            std::copy (in.getReadPointer (0), in.getReadPointer (0) + out, left.begin());
            std::copy (in.getReadPointer (1), in.getReadPointer (1) + out, right.begin());
            return {};
        }

        for (int ch = 0; ch < 2; ++ch)
        {
            juce::WindowedSincInterpolator sinc;
            auto& dst = ch == 0 ? left : right;
            // o interpolador lê um pouco além do fim: a entrada ganha zeros no rabo
            std::vector<float> padded (in.getReadPointer (ch), in.getReadPointer (ch) + n);
            padded.resize ((size_t) n + 256, 0.0f);
            sinc.process (ratio, padded.data(), dst.data(), out);
        }

        return {};
    }

    juce::String writeWav (const juce::File& file, const std::array<std::vector<float>, 2>& audio)
    {
        file.deleteFile();
        std::unique_ptr<juce::OutputStream> stream (file.createOutputStream());

        if (stream == nullptr)
            return "Não consegui gravar "_t + file.getFullPathName() + " (a pasta é só leitura?)";

        juce::WavAudioFormat wav;
        std::unique_ptr<juce::AudioFormatWriter> writer (wav.createWriterFor (stream, juce::AudioFormatWriterOptions()
                                                                                          .withSampleRate (stems::modelRate)
                                                                                          .withNumChannels (2)
                                                                                          .withBitsPerSample (24)));

        if (writer == nullptr)
            return "Não consegui gravar "_t + file.getFullPathName();

        const float* channels[2] { audio[0].data(), audio[1].data() };
        return writer->writeFromFloatArrays (channels, 2, (int) audio[0].size()) ? juce::String()
                                                                                 : "Faltou espaço para gravar "_t + file.getFullPathName();
    }

    /** Passa-baixa de um polo, para o separador de mentira. */
    std::vector<float> lowPass (const std::vector<float>& x, double hz)
    {
        const float a = (float) std::exp (-juce::MathConstants<double>::twoPi * hz / stems::modelRate);
        std::vector<float> y (x.size());
        float s = 0.0f;

        for (size_t i = 0; i < x.size(); ++i)
            y[i] = s = x[i] + a * (s - x[i]);

        return y;
    }
}

//==============================================================================
StemSeparator::StemSeparator (juce::File model)
    : juce::Thread ("WHYNOT stems"), modelFile (std::move (model))
{
}

StemSeparator::~StemSeparator()
{
    cancelPendingUpdate();
    cancel();
    whynot::stopThreadWithoutKilling (*this, 60000);   // um trecho do modelo em andamento termina antes de a thread sair
}

bool StemSeparator::engineBuilt() noexcept
{
   #if WHYNOT_HAS_DEMUCS
    return true;
   #else
    return false;
   #endif
}

bool StemSeparator::modelReady() const
{
    return modelFile.getSize() == modelBytes;
}

juce::StringArray StemSeparator::stemNames()
{
    return { "voz", "bateria", "baixo", "resto" };
}

juce::Array<juce::File> StemSeparator::stemFilesFor (const juce::File& source)
{
    juce::Array<juce::File> files;

    for (auto& name : stemNames())
        files.add (source.getSiblingFile (source.getFileNameWithoutExtension() + " (" + name + ").wav"));

    return files;
}

//==============================================================================
juce::String StemSeparator::separate (const juce::File& source, const juce::String& item)
{
    if (! source.existsAsFile())
        return "Arquivo não encontrado: "_t + source.getFullPathName();

    {
        const juce::ScopedLock sl (lock);

        if (testBackend == nullptr && ! engineBuilt())
            return "Este build da WHYNOT LAB não tem o motor de separação (demucs.cpp)."_t;

        if (testBackend == nullptr && ! modelReady())
            return "O modelo de separação ainda não foi baixado (84 MB, uma vez só)."_t;

       #if JUCE_MSVC   // só o build do Windows sai com /arch:AVX2; no Mac o Eigen usa o que o processador tem (NEON no chip da Apple)
        if (testBackend == nullptr && ! juce::SystemStats::hasAVX2())
            return "Este processador não tem AVX2, que o motor de separação precisa (processadores de 2013 em diante)."_t;
       #endif
    }

    Status s;
    s.state = State::separating;
    s.source = source;
    s.item = item;
    return start (s);
}

juce::String StemSeparator::downloadModel()
{
    if (modelReady())
        return "O modelo já está baixado."_t;

    Status s;
    s.state = State::downloading;
    s.download = true;
    return start (s);
}

juce::String StemSeparator::start (Status first)
{
    const juce::ScopedLock sl (lock);

    if (current.state == State::separating || current.state == State::downloading || isThreadRunning())
        return "Já tem uma separação ou um download em andamento. Espere acabar ou cancele."_t;

    current = std::move (first);
    finished.reset();
    cancelled = false;
    startThread (juce::Thread::Priority::low);   // a thread de áudio e a tela vêm antes
    return {};
}

void StemSeparator::cancel()
{
    cancelled = true;
}

StemSeparator::Status StemSeparator::status() const
{
    const juce::ScopedLock sl (lock);
    return current;
}

bool StemSeparator::isBusy() const
{
    const juce::ScopedLock sl (lock);
    return current.state == State::separating || current.state == State::downloading;
}

bool StemSeparator::waitUntilIdle (int timeoutMs)
{
    const auto until = juce::Time::getMillisecondCounterHiRes() + timeoutMs;

    while (isBusy() || isThreadRunning())
    {
        if (juce::Time::getMillisecondCounterHiRes() > until)
            return false;

        juce::Thread::sleep (20);
    }

    return true;
}

std::optional<StemSeparator::Status> StemSeparator::takeFinished()
{
    const juce::ScopedLock sl (lock);
    auto f = std::move (finished);
    finished.reset();
    return f;
}

bool StemSeparator::keepGoing (float progress)
{
    {
        const juce::ScopedLock sl (lock);
        current.progress = juce::jlimit (0.0f, 1.0f, progress);
    }

    return ! cancelled && ! threadShouldExit();
}

//==============================================================================
void StemSeparator::run()
{
    auto job = status();
    const auto t0 = juce::Time::getMillisecondCounterHiRes();

    if (job.download)
        runDownload (job);
    else
        runSeparation (job);

    job.seconds = (juce::Time::getMillisecondCounterHiRes() - t0) / 1000.0;

    if (job.state != State::failed && (cancelled || threadShouldExit()))
        job.state = State::cancelled;

    if (job.state == State::done)
        job.progress = 1.0f;

    {
        const juce::ScopedLock sl (lock);
        current = job;
        finished = job;
    }

    triggerAsyncUpdate();
}

void StemSeparator::handleAsyncUpdate()
{
    if (auto f = takeFinished(); f && onFinished)
        onFinished (*f);
}

void StemSeparator::runSeparation (Status& job)
{
    const auto files = stemFilesFor (job.source);
    job.stems = files;

    // já separado, e o original não mudou depois: usa os WAVs que estão lá
    if (std::all_of (files.begin(), files.end(), [&] (const juce::File& f)
                     { return f.existsAsFile() && f.getLastModificationTime() >= job.source.getLastModificationTime(); }))
    {
        job.reused = true;
        job.state = State::done;
        return;
    }

    std::vector<float> left, right;

    if (auto error = readStereo44k (job.source, left, right); error.isNotEmpty())
    {
        job.state = State::failed;
        job.error = error;
        return;
    }

    Backend backend;

    {
        const juce::ScopedLock sl (lock);
        backend = testBackend;
    }

    stems::StemAudio parts;
    const stems::Progress progress = [this] (float p) { return keepGoing (p * 0.97f); };   // os 3% finais são gravar
    juce::String error;

    if (backend != nullptr)
        error = backend (left, right, parts, progress);
    else
       #if WHYNOT_HAS_DEMUCS
    {
        // cada trecho em paralelo custa ~1,3 GB: deixa a DAW e o sistema com folga (2 com 16 GB, 1 com 8 GB)
        const int workers = juce::jlimit (1, 4, (juce::SystemStats::getMemorySizeInMegabytes() - 6000) / 4000);
        error = juce::String (stems::demucsSeparate (modelFile.getFullPathName().toStdString(), left, right, parts, progress, workers));
    }
       #else
        error = "Este build da WHYNOT LAB não tem o motor de separação (demucs.cpp)."_t;
       #endif

    if (cancelled || threadShouldExit())
        return;

    if (error.isNotEmpty())
    {
        job.state = State::failed;
        job.error = error;
        return;
    }

    // grava em .part e só troca no fim: cancelar ou falhar não deixa stem pela metade
    juce::Array<juce::File> temps;

    for (int i = 0; i < 4 && error.isEmpty(); ++i)
    {
        temps.add (files[i].withFileExtension (".wav.part"));
        error = writeWav (temps.getLast(), parts[(size_t) fileToModel[i]]);
    }

    for (int i = 0; i < temps.size(); ++i)
    {
        if (error.isEmpty() && ! temps[i].moveFileTo (files[i]))
            error = "Não consegui trocar "_t + files[i].getFullPathName() + " (está aberto em outro programa?)";

        temps[i].deleteFile();
    }

    job.state = error.isEmpty() ? State::done : State::failed;
    job.error = error;
}

void StemSeparator::runDownload (Status& job)
{
    const auto part = modelFile.withFileExtension (".bin.part");
    auto fail = [&] (const juce::String& why) { part.deleteFile(); job.state = State::failed; job.error = why; };

    if (! modelFile.getParentDirectory().createDirectory())
        return fail ("Não consegui criar a pasta "_t + modelFile.getParentDirectory().getFullPathName());

    int status = 0;
    auto in = juce::URL (modelUrl).createInputStream (juce::URL::InputStreamOptions (juce::URL::ParameterHandling::inAddress)
                                                          .withConnectionTimeoutMs (20000)
                                                          .withNumRedirectsToFollow (8)
                                                          .withStatusCode (&status));

    if (in == nullptr || (status != 0 && status != 200))
        return fail ("Não consegui baixar o modelo (sem internet, ou o endereço mudou). Código "_t + juce::String (status) + ".");

    bool stopped = false, diskFull = false;

    {
        part.deleteFile();
        juce::FileOutputStream out (part);

        if (! out.openedOk())
            return fail ("Não consegui gravar "_t + part.getFullPathName());

        juce::HeapBlock<char> buffer (1 << 16);
        juce::int64 got = 0;

        while (! in->isExhausted())
        {
            const int n = in->read (buffer, 1 << 16);

            if (n <= 0)
                break;

            if (! out.write (buffer, (size_t) n))
            {
                diskFull = true;
                break;
            }

            got += n;

            if (! keepGoing ((float) ((double) got / (double) modelBytes) * 0.98f))
            {
                stopped = true;
                break;
            }
        }
    }

    // só aqui, com o arquivo já fechado: no Windows não dá para apagar um arquivo aberto
    if (stopped || diskFull)
    {
        part.deleteFile();

        if (diskFull)
            fail ("Faltou espaço em disco para o modelo (84 MB)."_t);

        return;
    }

    if (part.getSize() != modelBytes)
        return fail ("O download veio incompleto ("_t + juce::String (part.getSize()) + " de " + juce::String (modelBytes) + " bytes). Tente de novo.");

    if (juce::SHA256 (part).toHexString() != modelSha256)
        return fail ("O arquivo baixado não confere com o modelo esperado (SHA-256 diferente). Não vou usar."_t);

    if (! part.moveFileTo (modelFile))
        return fail ("Não consegui guardar o modelo em "_t + modelFile.getFullPathName());

    job.state = State::done;
}

//==============================================================================
juce::String StemSeparator::bandSplit (const std::vector<float>& left, const std::vector<float>& right, stems::StemAudio& out,
                                       const stems::Progress& progress)
{
    // shortcut: faixas de frequência no lugar da IA; só prova o caminho (thread, arquivos, playlist) no autoteste
    for (int ch = 0; ch < 2; ++ch)
    {
        const auto& x = ch == 0 ? left : right;
        const auto low = lowPass (x, 150.0), mid = lowPass (x, 3000.0), voiceLow = lowPass (x, 300.0);
        auto& drums = out[0][(size_t) ch];
        auto& bass = out[1][(size_t) ch];
        auto& other = out[2][(size_t) ch];
        auto& vocals = out[3][(size_t) ch];
        drums.resize (x.size());
        bass = low;
        other.resize (x.size());
        vocals.resize (x.size());

        for (size_t i = 0; i < x.size(); ++i)
        {
            vocals[i] = mid[i] - voiceLow[i];
            drums[i] = x[i] - mid[i];
            other[i] = x[i] - bass[i] - vocals[i] - drums[i];
        }

        if (! progress (0.5f * (float) (ch + 1)))
            return "cancelado";
    }

    return {};
}

} // namespace whynot
