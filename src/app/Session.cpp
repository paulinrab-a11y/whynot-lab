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
    // a sessão aberta agora, para o render (qualquer thread) anotar a exportação nela
    juce::CriticalSection currentLock;
    Session* current = nullptr;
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

        // (25/12) o que estava no meio quando ela morreu: "salvando<TAB>arquivo<TAB>data dele antes (ms; -1 = não existia)"
        // e "exportando<TAB>parcial<TAB>pedido"
        for (int i = 2; i < lines.size(); ++i)
        {
            const auto parts = juce::StringArray::fromTokens (lines[i], "\t", {});

            if (parts.size() < 3 || ! juce::File::isAbsolutePath (parts[1]))
                continue;

            const juce::File file (parts[1]);

            if (parts[0] == "salvando")
            {
                // só se for verdade: se o arquivo mudou depois da anotação, a troca chegou a acontecer
                const auto before = parts[2].getLargeIntValue();
                const bool same = before < 0 ? ! file.exists() : file.existsAsFile() && file.getLastModificationTime().toMilliseconds() == before;

                if (same)
                {
                    recovery.unfinishedSave = file;
                    recovery.unfinishedSaveExisted = before >= 0;
                    recovery.unfinishedSaveAsOf = juce::Time (before >= 0 ? before : 0);
                }
            }
            else if (parts[0] == "exportando" && file.existsAsFile() && juce::File::isAbsolutePath (parts[2]))
            {
                recovery.unfinishedExports.add ({ juce::File (parts[2]), file });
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

    for (auto& e : recovery.unfinishedExports)
        whynot::log ("Sessão anterior morreu no meio de exportar "_t + e.requested.getFullPathName() + "; ficou "_t + e.partial.getFullPathName());

    marker = folder.getChildFile ("sessao-" + juce::String (currentPid()) + ".txt");
    marker.replaceWithText ({});

    const juce::ScopedLock sl (currentLock);
    previous = std::exchange (current, this);
}

Session::~Session()
{
    {
        const juce::ScopedLock sl (currentLock);

        if (current == this)
            current = previous;
    }

    marker.deleteFile();   // fechou direito: nada a recuperar
}

void Session::writeMarker()
{
    auto text = lastAutosave.getFullPathName() + "\n" + lastOriginal.getFullPathName() + "\n";

    for (auto& [path, entry] : saving)
        text << "salvando\t" << path << "\t" << entry.second << "\n";

    for (auto& [partial, entry] : exporting)
        text << "exportando\t" << partial << "\t" << entry.first << "\n";

    // (31/12) por cima da marca: com ela aberta em outro programa a troca falhava calada, e uma queda depois oferecia
    // o autosave velho (ou nenhum)
    if (! writeTextFile (marker, text))
        whynot::log ("Não consegui anotar na marca da sessão: "_t + marker.getFullPathName());
}

void Session::noteSaving (const juce::File& target, bool started)
{
    const juce::ScopedLock sl (lock);
    const auto path = target.getFullPathName();

    if (started)
    {
        // a data de antes do primeiro da fila: se o arquivo não estiver mais assim ao reabrir, algum salvar chegou ao fim
        auto it = saving.try_emplace (path, 0, target.existsAsFile() ? target.getLastModificationTime().toMilliseconds() : (juce::int64) -1).first;
        ++it->second.first;
    }
    else if (auto it = saving.find (path); it != saving.end() && --it->second.first <= 0)
    {
        saving.erase (it);
    }

    writeMarker();
}

void Session::noteExport (const juce::File& partial, const juce::File& requested, bool started)
{
    const juce::ScopedLock cl (currentLock);

    if (current == nullptr)
        return;

    const juce::ScopedLock sl (current->lock);
    auto& map = current->exporting;
    const auto path = partial.getFullPathName();

    if (started)
    {
        auto& entry = map[path];
        entry.first = requested.getFullPathName();
        ++entry.second;
    }
    else if (auto it = map.find (path); it != map.end() && --it->second.second <= 0)
    {
        map.erase (it);
    }

    current->writeMarker();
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
