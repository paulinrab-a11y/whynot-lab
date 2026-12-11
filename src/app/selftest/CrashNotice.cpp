// Autoteste do relatório de travamento (item 7 do lançamento, 09/12):
// - um registro forçado pelo caminho de teste (CrashReport::writeTestReport, sem derrubar o processo) deixa o .txt
//   com versão e commit, data, Windows, placa de áudio e as últimas 50 linhas do log, e um .dmp que é minidump;
// - a pasta guarda só os 10 mais novos;
// - na abertura seguinte (Session) o registro novo vira o aviso "fechou sozinha", com o .txt para "Abrir a pasta";
//   na outra abertura, não aparece de novo. A janela em si não abre aqui (roubaria o foco).

#include "SelfTestKit.h"
#include "../../app/CrashReport.h"
#include "../../app/Session.h"

namespace whynot::selftest
{

void runCrashNoticeSelfTest (SelfTestContext& ctx)
{
    auto& rep = ctx.rep;
    auto toPath = [] (const juce::File& f) { return std::filesystem::path (f.getFullPathName().toWideCharPointer()); };

    rep.section ("Relatório de travamento: o registro, os 10 guardados e o aviso na abertura seguinte"_t);

   #if ! JUCE_WINDOWS
    // o registro de queda (minidump e .txt) usa o tratador de exceções do Windows; no Mac o macOS guarda o relatório
    rep.lines.add ("  (pulado: o relatório de travamento próprio só existe no Windows)"_t);
    rep.flush();
    return;
   #endif

    const auto data = ctx.work.getChildFile ("travamento");
    const auto folder = data.getChildFile ("quedas");
    data.getChildFile ("sessoes").createDirectory();

    rep.check (CrashReport::isInstalled(), "o registro de queda está instalado no autoteste"_t);

    // um log de sessão com 60 linhas: só as 50 do fim entram no .txt
    const auto log = data.getChildFile ("sessao.log");
    juce::String lines;

    for (int i = 1; i <= 60; ++i)
        lines << "10:00:00.000 [teste] linha " << juce::String (i).paddedLeft ('0', 2) << "\n";

    log.replaceWithText (lines);
    CrashReport::setLogFile (toPath (log));
    CrashReport::setAudioDevice ("Placa de teste / Saída 1-2, 48000 Hz, buffer de 256 amostras");

    const auto txtPath = CrashReport::writeTestReport (toPath (folder));

    CrashReport::setLogFile ({});   // o autoteste não tem log; numa queda de verdade daqui não sai nada a mais
    CrashReport::setAudioDevice ({});

    const juce::File txt (juce::String (txtPath.wstring().c_str()));
    const auto text = txt.loadFileAsString();
    auto field = [&text] (const char* key) { return text.fromFirstOccurrenceOf ("\n" + juce::String (key) + ": ", false, false).upToFirstOccurrenceOf ("\n", false, false); };

    rep.check (txt.existsAsFile() && text.startsWith ("WHYNOT LAB - registro de queda"), "o .txt nasce na pasta de quedas"_t);
    rep.check (field ("versao").startsWith (juce::JUCEApplication::getInstance()->getApplicationVersion() + " (") && field ("versao").endsWith (")"),
               "o .txt traz a versão e o commit: "_t + field ("versao"));
    rep.check (field ("quando").length() == 19, "o .txt traz a data e a hora: "_t + field ("quando"));
    rep.check (field ("windows").startsWith ("Windows 10."), "o .txt traz o Windows: "_t + field ("windows"));
    rep.check (field ("audio").startsWith ("Placa de teste / "), "o .txt traz a placa de áudio em uso"_t);
    rep.check (text.contains ("log (ultimas linhas):") && text.contains ("linha 12") && text.contains ("linha 60")
                 && ! text.contains ("linha 11") && text.contains ("QUEDA:"),
               "o .txt termina com as últimas 50 linhas do log (a de QUEDA é a última)"_t);

    const auto dmp = txt.withFileExtension ("dmp");
    juce::MemoryBlock head;
    rep.check (dmp.existsAsFile() && dmp.getSize() > 0 && dmp.loadFileAsData (head) && head.getSize() > 4
                 && std::memcmp (head.getData(), "MDMP", 4) == 0,
               "o .dmp ao lado é um minidump ("_t + juce::String (dmp.getSize() / 1024) + " KB)");

    // 12 quedas mais velhas: com a nova são 13; ficam as 10 mais novas, a nova entre elas
    for (int day = 1; day <= 12; ++day)
    {
        const auto stem = "202601" + juce::String (day).paddedLeft ('0', 2) + "-100000-4";
        folder.getChildFile (stem + ".txt").replaceWithText ("codigo: 0xC0000005\ndescricao: acesso inválido à memória\n"_t);
        folder.getChildFile (stem + ".dmp").replaceWithText ("x");
    }

    CrashReport::prune (toPath (folder), 10);
    rep.check (folder.findChildFiles (juce::File::findFiles, false, "*.txt").size() == 10
                 && folder.findChildFiles (juce::File::findFiles, false, "*.dmp").size() == 10
                 && txt.existsAsFile() && ! folder.getChildFile ("20260103-100000-4.txt").exists()
                 && folder.getChildFile ("20260104-100000-4.txt").existsAsFile(),
               "a pasta guarda só os 10 registros mais novos"_t);

    // a abertura seguinte acha o registro novo e avisa; a outra, não
    Session::Recovery first, second;
    {
        Session session (data);
        first = session.takeRecovery();
    }
    {
        Session session (data);
        second = session.takeRecovery();
    }

    rep.check (first.crashReport == txt && first.crash.contains ("registro de teste"),
               "na abertura seguinte o aviso \"fechou sozinha\" aparece, com o .txt para abrir a pasta: "_t + first.crash);
    rep.check (second.crashReport == juce::File() && second.crash.isEmpty(), "na outra abertura o mesmo registro não avisa de novo"_t);
}

} // namespace whynot::selftest
