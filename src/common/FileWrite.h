#pragma once

#include <juce_core/juce_core.h>

#include <functional>

namespace whynot
{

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
    - num temporário ao lado ("<nome> (gravando XXXXXXXX).<ext>", com um trecho aleatório para duas janelas não
      escolherem o mesmo), conferindo abrir, escrever, flush e o estado do stream, fechado antes da troca. O
      replaceWithText do JUCE ignora o erro da escrita (disco cheio) e trocava o arquivo bom por um pela metade;
    - troca de nome tentada por 0,5 s (como o JUCE), ou até insistMs;
    - o ReplaceFile sem cópia pode falhar (erro 1176) depois de já ter tirado o arquivo antigo: aí o temporário é o
      único que sobra, e fica como "<nome> (recuperado).<ext>" (ou como está, se nem isso der). Nunca é apagado.
    keepTemp: na troca que não passa com o arquivo antigo no lugar, o temporário fica (em recoveredAt) para quem vai
    gravar no lugar e só o apaga depois que der certo. */
inline CheckedWrite writeFileChecked (const juce::File& file, const void* data, size_t size, int insistMs = 0, bool keepTemp = false)
{
    CheckedWrite result;
    const auto temp = file.getSiblingFile (file.getFileNameWithoutExtension() + " (gravando "
                                           + juce::Uuid().toString().substring (0, 8) + ")" + file.getFileExtension())
                          .getNonexistentSibling (false);
    bool wrote = false;

    {
        juce::FileOutputStream out (temp);

        if (out.openedOk())
        {
            const bool cut = stopWritingAtForTest >= 0 && (size_t) stopWritingAtForTest < size;
            wrote = out.write (data, cut ? (size_t) stopWritingAtForTest : size) && ! cut;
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
        const auto kept = file.getSiblingFile (file.getFileNameWithoutExtension() + " (recuperado)" + file.getFileExtension())
                              .getNonexistentSibling (false);
        result.outcome = CheckedWrite::recovered;
        result.recoveredAt = temp.moveFileTo (kept) ? kept : temp;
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

/** (25/12) A sobra de uma gravação interrompida (queda de energia, app morto entre gravar e trocar):
    "<nome> (gravando XXXXXXXX).<ext>", com um número no fim se o nome já existia. As listas do app não a mostram. */
inline bool isWriteLeftover (const juce::File& f)
{
    const auto name = f.getFileNameWithoutExtension();
    const auto at = name.lastIndexOf (" (gravando ");

    if (at < 0)
        return false;

    const auto tail = name.substring (at + 11);   // "XXXXXXXX)" e talvez dígitos
    return tail.length() >= 9 && tail.substring (0, 8).containsOnly ("0123456789abcdefABCDEF") && tail[8] == ')'
        && tail.substring (9).containsOnly ("0123456789");
}

/** (25/12) Uma sobra inteira (isComplete diz) pode ser a única cópia do trabalho mais novo: a gravação terminou e a
    troca não chegou a acontecer. Ela vai para o lado do arquivo como "<nome> (recuperado).<ext>", que as listas mostram.
    Só se for mais velha que minAge (mais nova, pode ser a gravação de outra janela em andamento). A que não está
    inteira fica onde está, escondida das listas: nunca se apaga sozinha. Devolve o recuperado, ou File(). */
inline juce::File recoverWriteLeftover (const juce::File& leftover, const std::function<bool (const juce::File&)>& isComplete,
                                        juce::RelativeTime minAge = juce::RelativeTime::minutes (10))
{
    if (! isWriteLeftover (leftover) || juce::Time::getCurrentTime() - leftover.getLastModificationTime() < minAge
        || ! isComplete (leftover))
        return {};

    const auto name = leftover.getFileNameWithoutExtension();
    const auto kept = leftover.getSiblingFile (name.substring (0, name.lastIndexOf (" (gravando ")) + " (recuperado)"
                                               + leftover.getFileExtension()).getNonexistentSibling (false);
    return leftover.moveFileTo (kept) ? kept : juce::File();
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
        checked.recoveredAt.moveFileTo (file.getSiblingFile (file.getFileNameWithoutExtension() + " (recuperado)"
                                                             + file.getFileExtension()).getNonexistentSibling (false));

    return false;
}

} // namespace whynot
