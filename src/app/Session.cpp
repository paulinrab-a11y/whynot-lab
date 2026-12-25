#include "Session.h"

#include "../common/FileWrite.h"
#include "../common/Log.h"
#include "../common/Text.h"

#if JUCE_WINDOWS
// Só o necessário do kernel32, sem puxar o <windows.h> inteiro para perto do JUCE.
extern "C"
{
    __declspec (dllimport) void* __stdcall OpenProcess (unsigned long access, int inherit, unsigned long pid);
    __declspec (dllimport) int __stdcall GetExitCodeProcess (void* process, unsigned long* code);
    __declspec (dllimport) int __stdcall CloseHandle (void* handle);
    __declspec (dllimport) unsigned long __stdcall GetCurrentProcessId();
    __declspec (dllimport) int __stdcall QueryFullProcessImageNameW (void* process, unsigned long flags, wchar_t* name, unsigned long* size);
    __declspec (dllimport) unsigned int __stdcall GetDriveTypeW (const wchar_t* root);
}
#elif JUCE_MAC
 #include <cerrno>
 #include <libproc.h>
 #include <signal.h>
 #include <unistd.h>
#endif

namespace whynot
{

namespace
{
    /** Na dúvida, calado (25/12): um caminho de rede pode demorar a responder (a abertura não espera por ele), e o
        FAT32 guarda a data em passos de 2 s (um salvar que chegou ao fim no mesmo passo parece não ter mudado nada). */
    bool unsureAbout (const juce::File& file, juce::int64 before)
    {
        const auto path = file.getFullPathName();

        if (path.startsWith ("\\\\") || path.startsWith ("//"))
            return true;

       #if JUCE_WINDOWS
        // letra de rede (4) ou drive que nem existe mais (1): perguntar ao arquivo pode demorar, ou não diz nada.
        // (O File::isOnRemovableDrive do JUCE conta a rede como removível; aqui o pendrive precisa passar.)
        if (const auto type = GetDriveTypeW (path.substring (0, 3).toWideCharPointer()); type == 4 || type == 1)
            return true;
       #endif

        if (! file.getParentDirectory().isDirectory())
            return true;   // o pendrive (ou a pasta) não está aqui: não dá para dizer nada do arquivo

        return before >= 0 && before % 2000 == 0;   // data redonda em 2 s: pode ser FAT32 (o exFAT anda de 10 em 10 ms)
    }
}

int Session::currentPid()
{
   #if JUCE_WINDOWS
    return (int) GetCurrentProcessId();
   #elif JUCE_MAC
    return (int) getpid();
   #else
    return 0;
   #endif
}

bool Session::processAlive (int pid)
{
   #if JUCE_WINDOWS
    constexpr unsigned long queryLimitedInformation = 0x1000;
    constexpr unsigned long stillActive = 259;

    if (pid <= 0)
        return false;

    void* process = OpenProcess (queryLimitedInformation, 0, (unsigned long) pid);

    if (process == nullptr)
        return false;   // não existe (ou não é nosso: nesse caso também não é uma WHYNOT nossa)

    unsigned long code = 0;
    const bool alive = GetExitCodeProcess (process, &code) != 0 && code == stillActive;
    CloseHandle (process);
    return alive;
   #elif JUCE_MAC
    // sinal 0 só pergunta se o processo existe; EPERM = existe, mas é de outro usuário
    return pid > 0 && (kill ((pid_t) pid, 0) == 0 || errno == EPERM);
   #else
    juce::ignoreUnused (pid);
    return false;
   #endif
}

bool Session::isWhynotProcess (int pid)
{
   #if JUCE_WINDOWS
    constexpr unsigned long queryLimitedInformation = 0x1000;
    constexpr unsigned long stillActive = 259;

    if (pid <= 0)
        return false;

    void* process = OpenProcess (queryLimitedInformation, 0, (unsigned long) pid);

    if (process == nullptr)
        return false;

    unsigned long code = 0;
    wchar_t path[1024] = {};
    unsigned long size = 1024;
    const bool alive = GetExitCodeProcess (process, &code) != 0 && code == stillActive;
    const bool named = QueryFullProcessImageNameW (process, 0, path, &size) != 0;
    CloseHandle (process);

    if (! alive || ! named)
        return false;

    const auto exe = juce::File::getSpecialLocation (juce::File::currentExecutableFile).getFileName();
    return juce::File (juce::String (path, (size_t) size)).getFileName().equalsIgnoreCase (exe);
   #elif JUCE_MAC
    if (! processAlive (pid))
        return false;

    char path[PROC_PIDPATHINFO_MAXSIZE] = {};

    if (proc_pidpath (pid, path, sizeof (path)) <= 0)
        return false;

    const auto exe = juce::File::getSpecialLocation (juce::File::currentExecutableFile).getFileName();
    return juce::File (juce::String::fromUTF8 (path)).getFileName() == exe;
   #else
    juce::ignoreUnused (pid);
    return false;
   #endif
}

Session::Session (const juce::File& dataFolder)
{
    const auto folder = dataFolder.getChildFile ("sessoes");
    folder.createDirectory();

    // marcas de sessões que não fecharam direito: guarda o autosave mais novo entre elas
    for (auto& f : folder.findChildFiles (juce::File::findFiles, false, "sessao-*.txt"))
    {
        const int pid = f.getFileNameWithoutExtension().fromFirstOccurrenceOf ("sessao-", false, false).getIntValue();

        if (isWhynotProcess (pid))
            continue;   // outra WHYNOT aberta agora: não é queda (PID reusado por outro programa conta como queda)

        const auto lines = juce::StringArray::fromLines (f.loadFileAsString());
        const juce::File autosave (lines[0].trim());

        if (juce::File::isAbsolutePath (lines[0].trim()) && autosave.existsAsFile()
            && autosave.getLastModificationTime() > recovery.when)
        {
            recovery.autosave = autosave;
            recovery.original = juce::File::isAbsolutePath (lines[1].trim()) ? juce::File (lines[1].trim()) : juce::File();
            recovery.when = autosave.getLastModificationTime();
        }

        // (25/12) o salvar que estava gravando quando ela morreu: "salvando<TAB>arquivo<TAB>data dele antes (ms; -1 = não
        // existia)". Só vale se o arquivo ainda está como antes: se mudou, a troca chegou a acontecer.
        for (int i = 2; i < lines.size(); ++i)
        {
            const auto parts = juce::StringArray::fromTokens (lines[i], "\t", {});

            if (parts.size() < 3 || parts[0] != "salvando" || ! juce::File::isAbsolutePath (parts[1]))
                continue;

            const juce::File file (parts[1]);
            const auto before = parts[2].getLargeIntValue();

            if (unsureAbout (file, before))
                continue;

            const bool same = before < 0 ? ! file.exists() : file.existsAsFile() && file.getLastModificationTime().toMilliseconds() == before;

            if (same)
            {
                recovery.unfinishedSave = file;
                recovery.unfinishedSaveExisted = before >= 0;
                recovery.unfinishedSaveAsOf = juce::Time (before >= 0 ? before : 0);
            }
        }

        f.deleteFile();
    }

    // o porquê da queda, se o registro de queda (CrashReport) deixou um .txt que ninguém viu ainda
    // As capturas (--screenshot*) não contam a queda a ninguém: ela fica para a próxima abertura de verdade.
    if (! juce::JUCEApplicationBase::getCommandLineParameters().trimStart().startsWith ("--screenshot"))
        crashRecord = CrashReport::lastCrash (std::filesystem::path (dataFolder.getChildFile ("quedas").getFullPathName().toWideCharPointer()));

    if (crashRecord.found)
    {
        recovery.crash = juce::String::fromUTF8 (crashRecord.sentence().c_str());
        recovery.crashReport = juce::File (juce::String (crashRecord.textFile.wstring().c_str()));
        whynot::log ("A sessão anterior "_t + recovery.crash + ". Registro: "_t
                       + juce::String (crashRecord.textFile.wstring().c_str()));
    }

    if (recovery.autosave != juce::File())
        whynot::log ("Sessão anterior não fechou direito; autosave a oferecer: "_t + recovery.autosave.getFullPathName());

    if (recovery.unfinishedSave != juce::File())
        whynot::log ("Sessão anterior morreu no meio de salvar "_t + recovery.unfinishedSave.getFullPathName());

    marker = folder.getChildFile ("sessao-" + juce::String (currentPid()) + ".txt");
    marker.replaceWithText ({});
}

Session::~Session()
{
    marker.deleteFile();   // fechou direito: nada a recuperar
}

void Session::writeMarker()
{
    auto text = lastAutosave.getFullPathName() + "\n" + lastOriginal.getFullPathName() + "\n";

    if (auto* mm = juce::MessageManager::getInstanceWithoutCreating(); mm != nullptr && mm->isThisTheMessageThread())
        wroteOnMessageThread = true;

    for (auto& [path, before] : saving)
        text << "salvando\t" << path << "\t" << before << "\n";

    // (31/12) por cima da marca: com ela aberta em outro programa a troca falhava calada, e uma queda depois oferecia
    // o autosave velho (ou nenhum)
    if (! writeTextFile (marker, text))
        whynot::log ("Não consegui anotar na marca da sessão: "_t + marker.getFullPathName());
}

void Session::noteSaving (const juce::File& target, bool started)
{
    const juce::ScopedLock sl (lock);
    const auto path = target.getFullPathName();

    // a fila grava um de cada vez: a data é a do arquivo agora, depois do salvar anterior
    if (started)
        saving[path] = target.existsAsFile() ? target.getLastModificationTime().toMilliseconds() : (juce::int64) -1;
    else
        saving.erase (path);

    writeMarker();
}

void Session::noteAutosave (const juce::File& autosave, const juce::File& original)
{
    {
        const juce::ScopedLock sl (lock);
        lastAutosave = autosave;
        lastOriginal = original;
        writeMarker();
    }

    whynot::log ("Autosave: "_t + autosave.getFullPathName());
}

} // namespace whynot
