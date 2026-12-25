#pragma once

#include <juce_core/juce_core.h>

#include <algorithm>
#include <functional>

#if JUCE_WINDOWS
extern "C" __declspec (dllimport) int __stdcall MoveFileExW (const wchar_t*, const wchar_t*, unsigned long);
#else
 #include <unistd.h>
#endif

namespace whynot
{

/** (25/12) Muda o nome sem nunca passar por cima de um arquivo que já está lá (o moveFileTo do JUCE apaga o destino
    antes): no Windows, MoveFileEx sem REPLACE_EXISTING; fora dele, link + unlink (link falha se o destino existe). */
inline bool moveWithoutReplacing (const juce::File& from, const juce::File& to)
{
   #if JUCE_WINDOWS
    return MoveFileExW (from.getFullPathName().toWideCharPointer(), to.getFullPathName().toWideCharPointer(), 0) != 0;
   #else
    if (::link (from.getFullPathName().toRawUTF8(), to.getFullPathName().toRawUTF8()) != 0)
        return false;

    ::unlink (from.getFullPathName().toRawUTF8());
    return true;
   #endif
}

/** O código aleatório do nome do temporário: 8 hex com ao menos uma letra (a-f). Sem letra, "Voz (gravando 20261225)"
    seria um nome que alguém dá a um projeto. */
inline juce::String writeTempCode()
{
    auto code = juce::Uuid().toString().substring (0, 8).toLowerCase();

    if (! code.containsAnyOf ("abcdef"))
        code = juce::String::charToString ((juce::juce_wchar) ('a' + (code[0] - '0') % 6)) + code.substring (1);

    return code;
}

/** O temporário de uma gravação de `file`: "<nome inteiro> (gravando XXXXXXXX).tmp". O .tmp tira a sobra de uma queda
    das listas e dos diálogos que filtram pela extensão (o "Abrir um autosave" do sistema, "*.wnl"). */
inline juce::File writeTempFor (const juce::File& file)
{
    return file.getSiblingFile (file.getFileName() + " (gravando " + writeTempCode() + ").tmp").getNonexistentSibling (false);
}

/** "<nome> (recuperado).<ext>" ao lado de `file`, com um número se já existe. */
inline juce::File recoveredNameFor (const juce::File& file)
{
    return file.getSiblingFile (file.getFileNameWithoutExtension() + " (recuperado)" + file.getFileExtension()).getNonexistentSibling (false);
}

/** Só o autoteste: troca o "pôr o temporário no lugar do arquivo" (para simular o ReplaceFile que falha no meio). */
inline std::function<bool (const juce::File& temp, const juce::File& target)> replaceForTest;

/** Só o autoteste: com 0 ou mais, a gravação do temporário para nesse byte e falha (o disco cheio no meio). */
inline int stopWritingAtForTest = -1;

/** Como terminou uma gravação conferida. */
struct CheckedWrite
{
    enum Outcome
    {
        ok,
        writeFailed,     // o temporário não foi gravado inteiro (disco cheio, pasta sem permissão): o arquivo de antes ficou
        replaceFailed,   // gravado, mas a troca não passou (outro programa com o arquivo aberto): o arquivo de antes ficou
        recovered        // a troca falhou no meio e o arquivo de antes saiu do lugar: o novo está em recoveredAt
    };

    Outcome outcome = ok;
    juce::File recoveredAt;

    bool wasOk() const { return outcome == ok; }
};

/** (25/12) Grava os bytes no arquivo sem nunca deixar no lugar dele um pela metade:
    - num temporário ao lado ("<nome inteiro> (gravando XXXXXXXX).tmp", com um trecho aleatório para duas janelas não
      escolherem o mesmo), conferindo abrir, escrever, flush e o estado do stream, fechado antes da troca. O
      replaceWithText do JUCE ignora o erro da escrita (disco cheio) e trocava o arquivo bom por um pela metade;
    - troca de nome tentada por 0,5 s (como o JUCE), ou até insistMs;
    - o ReplaceFile sem cópia pode falhar (erro 1176) depois de já ter tirado o arquivo antigo: aí o temporário é o
      único que sobra, e fica como "<nome> (recuperado).<ext>" (ou como está, se nem isso der). Nunca é apagado.
    keepTemp: na troca que não passa com o arquivo antigo no lugar, o temporário fica (em recoveredAt) para quem vai
    gravar no lugar e só o apaga depois que der certo. */
/** Só a prova de queda (mcp/test/queda.test.ts): WHYNOT_TESTE_PAUSA_GRAVAR="meio:<ms>" para no meio da escrita de um
    .wnl, com a metade no disco; "troca:<ms>" para com o temporário inteiro, antes da troca. O teste mata o app na pausa. */
inline int pauseForCrashTest ([[maybe_unused]] const juce::File& file, [[maybe_unused]] const char* where)
{
   #ifndef WHYNOT_TEST_HOOKS
    return 0;   // o app que a pessoa baixa nunca para no meio de gravar
   #else
    static const auto spec = juce::SystemStats::getEnvironmentVariable ("WHYNOT_TESTE_PAUSA_GRAVAR", {});
    return spec.startsWith (juce::String (where) + ":") && file.hasFileExtension ("wnl") ? spec.fromFirstOccurrenceOf (":", false, false).getIntValue() : 0;
   #endif
}

inline CheckedWrite writeFileChecked (const juce::File& file, const void* data, size_t size, int insistMs = 0, bool keepTemp = false)
{
    CheckedWrite result;
    const auto temp = writeTempFor (file);
    bool wrote = false;

    {
        juce::FileOutputStream out (temp);

        if (out.openedOk())
        {
            const bool cut = stopWritingAtForTest >= 0 && (size_t) stopWritingAtForTest < size;
            const auto total = cut ? (size_t) stopWritingAtForTest : size;
            size_t first = 0;

            if (const int pause = pauseForCrashTest (file, "meio"); pause > 0)
            {
                first = total / 2;
                out.write (data, first);
                out.flush();
                juce::Thread::sleep (pause);
            }

            wrote = out.write (static_cast<const char*> (data) + first, total - first) && ! cut;
            out.flush();
            wrote = wrote && out.getStatus().wasOk();
        }
    }   // o stream fecha aqui, antes da troca

    if (! wrote)
    {
        temp.deleteFile();
        result.outcome = CheckedWrite::writeFailed;
        return result;
    }

    if (const int pause = pauseForCrashTest (file, "troca"); pause > 0)
        juce::Thread::sleep (pause);

    const bool hadFile = file.existsAsFile();
    const auto put = [&temp, &file] { return replaceForTest ? replaceForTest (temp, file) : temp.replaceFileIn (file); };
    const auto deadline = juce::Time::getMillisecondCounter() + (juce::uint32) juce::jmax (500, insistMs);   // o JUCE: 5 x 100 ms
    bool replaced = put();

    for (; ! replaced && juce::Time::getMillisecondCounter() < deadline;)
    {
        juce::Thread::sleep (100);
        replaced = put();
    }

    if (replaced)
        return result;

    if (hadFile && ! file.exists() && temp.existsAsFile())
    {
        const auto kept = recoveredNameFor (file);
        result.outcome = CheckedWrite::recovered;
        result.recoveredAt = moveWithoutReplacing (temp, kept) ? kept : temp;
        return result;
    }

    result.outcome = CheckedWrite::replaceFailed;

    if (keepTemp)
        result.recoveredAt = temp;
    else
        temp.deleteFile();   // o arquivo de antes continua no lugar (ou não havia): o temporário é só sobra

    return result;
}

/** O texto em UTF-8, sem BOM e sem mexer nas quebras de linha. */
inline CheckedWrite writeTextChecked (const juce::File& file, const juce::String& text, int insistMs = 0, bool keepTemp = false)
{
    return writeFileChecked (file, text.toRawUTF8(), text.getNumBytesAsUTF8(), insistMs, keepTemp);
}

/** (25/12) O arquivo de que `leftover` é a sobra de uma gravação interrompida (queda de energia, app morto entre gravar
    e trocar), ou File() se não for sobra. Dois nomes:
    - "<nome inteiro> (gravando XXXXXXXX)[N].tmp", o de agora;
    - "<nome> (gravando XXXXXXXX)[N].<ext>", o da beta de 25/12, só com ao menos uma letra a-f no código (só dígitos,
      "Voz (gravando 20261225).wnl", pode ser o nome de um projeto: esse fica como é).
    As listas do app não mostram a sobra. */
inline juce::File leftoverOriginal (const juce::File& leftover)
{
    const auto name = leftover.getFileNameWithoutExtension();
    const auto at = name.lastIndexOf (" (gravando ");

    if (at < 0)
        return {};

    const auto tail = name.substring (at + 11);   // "XXXXXXXX)" e talvez dígitos
    const auto code = tail.substring (0, 8);

    if (tail.length() < 9 || ! code.containsOnly ("0123456789abcdefABCDEF") || tail[8] != ')'
        || ! tail.substring (9).containsOnly ("0123456789"))
        return {};

    if (leftover.hasFileExtension ("tmp"))
        return name.substring (0, at).containsChar ('.') ? leftover.getSiblingFile (name.substring (0, at)) : juce::File();

    return code.containsAnyOf ("abcdefABCDEF") ? leftover.getSiblingFile (name.substring (0, at) + leftover.getFileExtension())
                                               : juce::File();
}

inline bool isWriteLeftover (const juce::File& f)   { return leftoverOriginal (f) != juce::File(); }

/** (25/12) Uma sobra inteira (isComplete diz) pode ser a única cópia do trabalho mais novo: a gravação terminou e a
    troca não chegou a acontecer. Ela vai para o lado do arquivo como "<nome> (recuperado).<ext>", que as listas mostram.
    Só se for mais velha que minAge (mais nova, pode ser a gravação de outra janela em andamento). A que não está
    inteira fica onde está, escondida das listas: nunca se apaga sozinha. Duas janelas não recuperam a mesma sobra
    juntas: uma trava entre processos (sem ela, nada nesta passada) e um mover que nunca passa por cima de arquivo.
    Devolve o recuperado, ou File(). */
inline juce::File recoverWriteLeftover (const juce::File& leftover, const std::function<bool (const juce::File&)>& isComplete,
                                        juce::RelativeTime minAge = juce::RelativeTime::minutes (10))
{
    const auto original = leftoverOriginal (leftover);

    if (original == juce::File() || juce::Time::getCurrentTime() - leftover.getLastModificationTime() < minAge)
        return {};

    juce::InterProcessLock lock ("whynot-lab-recuperar-sobras");

    if (! lock.enter (0) || ! leftover.existsAsFile() || ! isComplete (leftover))
        return {};

    const auto kept = recoveredNameFor (original);
    return moveWithoutReplacing (leftover, kept) ? kept : juce::File();
}

/** (25/12) Rodízio das sobras (o autosave grava sempre arquivo novo, e uma queda por dia deixaria uma sobra por dia):
    guarda as `keep` mais novas; das outras, só apaga a que for mais velha que `newestWhole`, a hora do arquivo inteiro
    mais novo do mesmo projeto (sem ele, nenhuma sai: pode ser a única cópia). Devolve quantas apagou. */
inline int pruneWriteLeftovers (juce::Array<juce::File> leftovers, juce::Time newestWhole, int keep = 5)
{
    leftovers.removeIf ([] (const juce::File& f) { return ! isWriteLeftover (f); });
    std::sort (leftovers.begin(), leftovers.end(), [] (const juce::File& x, const juce::File& y)
               { return x.getLastModificationTime() > y.getLastModificationTime(); });
    int removed = 0;

    for (int i = keep; i < leftovers.size(); ++i)
        if (leftovers.getReference (i).getLastModificationTime() < newestWhole && leftovers.getReference (i).deleteFile())
            ++removed;

    return removed;
}

/** (31/12) Grava o texto inteiro no arquivo, sem deixar o que já estava lá: pela gravação conferida e, se a troca
    falhar, no próprio arquivo. A troca falha quando outro programa está com o arquivo aberto sem liberar a troca (o
    antivírus lendo, um editor): o JUCE tenta por 0,5 s e desiste calado, e o disco ficava com o texto velho.
    (25/12) Disco cheio no temporário não grava no lugar: o arquivo de antes fica. Devolve se o texto chegou ao arquivo. */
inline bool writeTextFile (const juce::File& file, const juce::String& text)
{
    const auto checked = writeTextChecked (file, text, 0, true);

    if (checked.wasOk())
        return true;

    if (checked.outcome == CheckedWrite::writeFailed)
        return false;

    // a troca não passou: grava no lugar. O temporário (ou o "(recuperado)") é a cópia boa até isso dar certo
    bool inPlace = false;
    {
        juce::FileOutputStream out (file);
        inPlace = out.openedOk() && out.setPosition (0) && out.truncate().wasOk() && out.writeText (text, false, false, nullptr);
        out.flush();
        inPlace = inPlace && out.getStatus().wasOk();
    }

    if (inPlace)
    {
        checked.recoveredAt.deleteFile();   // o texto já está no lugar: a cópia ao lado é só sobra
        return true;
    }

    // não deu: a cópia boa fica ao lado com nome claro (a do 1176 já está como "(recuperado)")
    if (checked.outcome == CheckedWrite::replaceFailed)
        moveWithoutReplacing (checked.recoveredAt, recoveredNameFor (file));

    return false;
}

} // namespace whynot
