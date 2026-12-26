// Fluidez (N6, 24/12): soltar uma pasta de kit ou um beat para fatiar no channel rack sem parar a tela. Mede a tela
// parada do jeito antigo (o comando lê os sons na hora) e com background (a leitura numa thread), confere que os
// canais entram iguais, num Ctrl+Z só, e que abrir outro projeto no meio não deixa o kit cair nele. Meta: 50 ms.
// Dono: frente Fluidez do áudio (fluido-kit-fora-da-tela).

#include "SelfTestKit.h"
#include "../../commands/BackgroundRerun.h"
#include "../../common/ScreenWork.h"
#include <algorithm>
#include <set>
#include "../../ui/ChannelRack.h"
#include "../../ui/Theme.h"

namespace whynot::selftest
{

namespace
{
    constexpr double screenBudgetMs = 50.0;
    constexpr int kitSounds = 24;

    // (25/12) no Windows o relógio continua reprovando também (sem trabalho a volta é ~1 ms): pega o que a régua do
    // trabalho do app não vê (timers, layout, trabalho fora da entrega). No Mac do CI a máquina sozinha passa de 80 ms,
    // então lá o relógio só vai ao relatório.
#if JUCE_WINDOWS
    constexpr bool clockFails = true;
#else
    constexpr bool clockFails = false;
#endif

    double nowMs()   { return juce::Time::getMillisecondCounterHiRes(); }
    juce::String ms (double v)   { return juce::String (v, 1) + " ms"; }

    bool writeWav (const juce::File& file, const juce::AudioBuffer<float>& b, double rate)
    {
        file.deleteFile();
        std::unique_ptr<juce::OutputStream> out (file.createOutputStream().release());
        juce::WavAudioFormat wav;
        auto w = wav.createWriterFor (out, juce::AudioFormatWriterOptions{}.withSampleRate (rate).withNumChannels (b.getNumChannels()).withBitsPerSample (24));
        return w != nullptr && w->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
    }

    /** Um kit sem nome que diga o papel: cada som é um tom de 4 s caindo devagar (todos passam pela análise). */
    bool writeKit (const juce::File& kit)
    {
        constexpr double rate = 48000.0;
        const int n = (int) (rate * 4.0);

        for (int k = 0; k < kitSounds; ++k)
        {
            juce::AudioBuffer<float> b (1, n);
            const double hz = 55.0 * std::pow (2.0, k / 12.0);

            for (int i = 0; i < n; ++i)
                b.setSample (0, i, (float) (0.7 * std::sin (juce::MathConstants<double>::twoPi * hz * i / rate) * std::exp (-i / rate * 0.8)));

            if (! writeWav (kit.getChildFile ("som " + juce::String (k + 1).paddedLeft ('0', 2) + ".wav"), b, rate))
                return false;
        }

        return true;
    }

    /** Um beat de 60 s a 92 BPM (bumbo e caixa), sem o andamento no nome. */
    bool writeBeat (const juce::File& file)
    {
        constexpr double rate = 48000.0;
        const int n = (int) (rate * 60.0);
        const double beat = 60.0 / 92.0;
        juce::AudioBuffer<float> b (2, n);
        juce::Random rng (24);

        for (int i = 0; i < n; ++i)
        {
            const double t = i / rate;
            const int k = (int) (t / beat);
            const double in = t - k * beat;
            const double kick = std::sin (juce::MathConstants<double>::twoPi * (50.0 + 60.0 * std::exp (-in * 30.0)) * in) * std::exp (-in * 9.0);
            const double snare = k % 2 == 1 ? (rng.nextFloat() * 2.0f - 1.0f) * std::exp (-in * 25.0) * 0.5 : 0.0;
            b.setSample (0, i, (float) (0.6 * kick + snare));
            b.setSample (1, i, (float) (0.6 * kick + snare));
        }

        return writeWav (file, b, rate);
    }

    /** Gira a fila de mensagens até a condição valer ou o prazo acabar; `longest` = a maior volta no relógio (a tela
        parada, com a máquina junto); `ours` = a maior soma, numa volta, do trabalho do app na tela (screenwork). */
    bool waitFor (const std::function<bool()>& done, int timeoutMs, double& longest, double* ours = nullptr)
    {
        const auto until = nowMs() + timeoutMs;
        longest = 0.0;
        screenwork::take();

        if (ours != nullptr)
            *ours = 0.0;

        while (! done() && nowMs() < until)
        {
            const auto t0 = nowMs();
            juce::MessageManager::getInstance()->runDispatchLoopUntil (10);
            longest = juce::jmax (longest, nowMs() - t0 - 10.0);
            const auto work = screenwork::take();

            if (ours != nullptr)
                *ours = juce::jmax (*ours, work);
        }

        return done();
    }

    /** A referência do mesmo run: 50 voltas de 10 ms sem trabalho nenhum (a máquina sozinha). Vai ao relatório, não reprova. */
    juce::String idleReference()
    {
        std::vector<double> v;

        for (int i = 0; i < 50; ++i)
        {
            const auto t0 = nowMs();
            juce::MessageManager::getInstance()->runDispatchLoopUntil (10);
            v.push_back (nowMs() - t0 - 10.0);
        }

        std::sort (v.begin(), v.end());
        return "sem trabalho, 50 voltas: mediana "_t + ms (v[25]) + ", pior " + ms (v.back());
    }

    /** A pintura e o layout do channel rack com o que está no projeto agora (um rack fora da tela, inteiro). */
    std::pair<double, double> rackPaintAndLayout (AppController& app)
    {
        theme::LookAndFeel laf;
        juce::Component host;   // fora da área de trabalho: não rouba o foco de ninguém
        host.setLookAndFeel (&laf);
        host.setSize (1200, 2000);
        auto t0 = nowMs();
        ChannelRack rack (app);
        host.addAndMakeVisible (rack);
        rack.setBounds (host.getLocalBounds());
        const double layout = nowMs() - t0;
        t0 = nowMs();
        rack.createComponentSnapshot (rack.getLocalBounds());
        const double paint = nowMs() - t0;
        host.removeChildComponent (&rack);
        host.setLookAndFeel (nullptr);
        return { paint, layout };
    }

    /** O retrato dos canais (nome, nota, mono, fatias), para comparar o jeito antigo com o de fundo. */
    juce::String channelsOf (const Project& p)
    {
        juce::StringArray s;

        for (auto& ch : p.channels)
            s.add (ch.name + ":" + juce::String (ch.rootKey) + ":" + juce::String ((int) ch.mono) + ":" + juce::String ((int) ch.slices.size()));

        return s.joinIntoString ("|");
    }

    /** Roda o comando do jeito antigo com `syncPath` e com background com `bgPath` (uma cópia: nada já lido), cada um
        num projeto novo, e confere tela parada, resultado e Ctrl+Z. */
    void measure (SelfTestContext& ctx, const juce::String& what, const juce::String& command, const char* key,
                  const juce::File& syncPath, const juce::File& bgPath, int expectAtLeast)
    {
        auto& rep = ctx.rep;
        auto& app = ctx.app;
        auto& model = ctx.model;

        app.run ("project.new");
        const auto before = model.get().channels.size();
        auto t0 = nowMs();
        const auto sync = app.run (command, args ({ { key, syncPath.getFullPathName() } }));
        const double syncMs = nowMs() - t0;
        const auto expected = channelsOf (model.get());
        const auto added = model.get().channels.size() - before;
        rep.check (sync.ok && (int) added >= expectAtLeast, what + ": do jeito antigo entram "_t + juce::String ((int) added) + " canais");

        app.run ("project.new");
        const auto idle = idleReference();
        t0 = nowMs();
        const auto pending = app.run (command, args ({ { key, bgPath.getFullPathName() }, { "background", true } }));
        const double frozen = nowMs() - t0;
        double longest = 0.0, ours = 0.0;
        const bool arrived = waitFor ([&] { return model.get().channels.size() >= before + added; }, 60000, longest, &ours);
        const auto [paint, layout] = rackPaintAndLayout (app);

        // (25/12) a régua dos 50 ms vale para o trabalho do app em cada volta (o comando, os lotes, o projetor, o
        // aviso, o sample que chega) e para pintar o rack com o que entrou. A maior espera no relógio vai ao relatório,
        // ao lado da referência sem trabalho do mesmo run, mas não reprova: no Mac do CI a máquina sozinha passa de 80 ms.
        rep.lines.add ("  "_t + what + ": tela parada do jeito antigo " + ms (syncMs) + "; em segundo plano " + ms (frozen)
                       + " no comando, " + ms (ours) + " de trabalho do app na pior volta, pintar o rack " + ms (paint) + " (montar "
                       + ms (layout) + "); no relógio " + ms (longest) + " na maior espera (referência " + idle + ")");
        rep.check (pending.ok && (bool) pending.value["pending"], what + ": com background o comando volta na hora (pending)"_t);
        rep.check (frozen < screenBudgetMs && ours < screenBudgetMs && paint < screenBudgetMs && (! clockFails || longest < screenBudgetMs),
                   what + ": em segundo plano o app ocupa a tela menos de 50 ms por volta (comando "_t + ms (frozen) + ", pior volta "
                       + ms (ours) + ", pintar o rack " + ms (paint) + (clockFails ? ", relógio "_t + ms (longest) : juce::String()) + ")");
        rep.check (arrived && channelsOf (model.get()) == expected, what + ": os canais entram iguais aos do jeito antigo"_t);

        app.run ("edit.undo");
        rep.check (model.get().channels.size() == before, what + ": um Ctrl+Z tira tudo o que entrou"_t);
    }
}

void runKitOffUiSelfTest (SelfTestContext& ctx)
{
    auto& rep = ctx.rep;
    auto& app = ctx.app;
    auto& model = ctx.model;
    rep.section ("Fluidez: kit e beat para fatiar no channel rack sem parar a tela (N6, 24/12)"_t);

    const auto folder = ctx.work.getChildFile ("fluidez-kit");
    folder.deleteRecursively();
    const auto kit = folder.getChildFile ("a").getChildFile ("kit sem nomes");
    const auto beat = folder.getChildFile ("a").getChildFile ("beat para fatiar.wav");
    kit.createDirectory();
    bool made = writeKit (kit) && writeBeat (beat);

    // as cópias com os mesmos nomes em outra pasta: o que a primeira leitura guardou não vale para elas
    const auto kitCopy = folder.getChildFile ("b").getChildFile ("kit sem nomes");
    const auto beatCopy = folder.getChildFile ("b").getChildFile ("beat para fatiar.wav");
    const auto kitLate = folder.getChildFile ("c").getChildFile ("kit sem nomes");
    made = made && kit.copyDirectoryTo (kitCopy) && kit.copyDirectoryTo (kitLate) && beat.copyFileTo (beatCopy);
    rep.check (made, "kit de "_t + juce::String (kitSounds) + " sons sem nome que diga o papel e beat de 60 s");

    if (! made)
        return;

    // como no app com janela: os samples dos canais novos carregam numa thread (sem janela o autoteste decodifica na hora)
    app.getProjector().setAsyncSampleLoads (true);

    measure (ctx, "Kit"_t, "channel.addKit", "folder", kit, kitCopy, kitSounds);

    // (25/12) a régua pega o problema: o kit inteiro (ler os sons e pôr os 24) numa volta da tela, como era antes do
    // fundo, tem de passar de 50 ms de trabalho do app (no Windows e no Mac)
    {
        const auto whole = folder.getChildFile ("regua").getChildFile ("kit sem nomes");
        kit.copyDirectoryTo (whole);
        app.run ("project.new");
        const auto before = model.get().channels.size();
        bool ran = false;

        app.onScreenSoon ([&] { app.run ("channel.addKit", args ({ { "folder", whole.getFullPathName() } })); ran = true; });

        double longest = 0.0, ours = 0.0;
        waitFor ([&] { return ran; }, 60000, longest, &ours);
        rep.check (ran && model.get().channels.size() == before + (size_t) kitSounds && ours >= screenBudgetMs,
                   "a régua pega o jeito antigo: o kit inteiro numa volta conta "_t + ms (ours) + " de trabalho do app (acima de 50 ms reprova)");
        app.run ("edit.undo");
    }
    measure (ctx, "Beat para fatiar"_t, "channel.addSlicer", "path", beat, beatCopy, 1);

    // (fluidez no Mac, 25/12) o kit que volta do fundo entra em lotes de 4, uma volta da tela por lote, e é um passo só
    // de desfazer: antes, os 24 canais entravam numa volta só (147 ms no Mac do CI)
    {
        const auto lots = folder.getChildFile ("lotes").getChildFile ("kit sem nomes");
        kit.copyDirectoryTo (lots);
        app.run ("project.new");
        const auto before = model.get().channels.size();
        juce::String told;
        const auto keepNotice = app.onNotice;
        app.onNotice = [&told] (const juce::String& text, bool) { told = text; };
        app.run ("channel.addKit", args ({ { "folder", lots.getFullPathName() }, { "background", true } }));
        std::set<size_t> sizes;
        const auto until = nowMs() + 60000.0;

        while (model.get().channels.size() < before + (size_t) kitSounds && nowMs() < until)
        {
            juce::MessageManager::getInstance()->runDispatchLoopUntil (5);
            sizes.insert (model.get().channels.size());
        }

        for (int i = 0; i < 20; ++i)   // o aviso sai na volta do último lote
            juce::MessageManager::getInstance()->runDispatchLoopUntil (5);

        app.onNotice = keepNotice;
        const auto added = model.get().channels.size() - before;
        rep.check (sizes.size() >= 3 && (int) added == kitSounds && told.contains (juce::String (kitSounds) + " canais"),
                   "kit em segundo plano: entra em lotes ("_t + juce::String ((int) sizes.size() - 1) + " voltas da tela com canais novos), "
                       + juce::String ((int) added) + " canais, e o aviso conta todos (\"" + told + "\")");
        app.run ("edit.undo");
        rep.check (model.get().channels.size() == before, "kit em lotes: um Ctrl+Z tira o kit inteiro"_t);
    }

    // (revisão da #289) duas pastas soltas juntas: um kit de cada vez (todos os de A, depois todos os de B) e um Ctrl+Z
    // por kit. Antes, os lotes se intercalavam (A0, B0, A1...) e cada lote virava um passo de desfazer.
    {
        const auto a = folder.getChildFile ("juntos-a").getChildFile ("kit sem nomes");
        const auto b = folder.getChildFile ("juntos-b").getChildFile ("kit sem nomes");
        kit.copyDirectoryTo (a);
        kit.copyDirectoryTo (b);
        app.run ("project.new");
        const auto before = model.get().channels.size();
        // (fila, 25/12) a leitura do B fica parada: o A tem de entrar inteiro mesmo assim (antes, o 2º lote do A
        // esperava na fila do fundo atrás dela). Sem depender de quanto a leitura ou a tela demoram.
        holdKitReadForTest (b);
        app.run ("channel.addKit", args ({ { "folder", a.getFullPathName() }, { "background", true } }));
        app.run ("channel.addKit", args ({ { "folder", b.getFullPathName() }, { "background", true } }));
        double longest = 0.0;
        const bool aWhole = waitFor ([&] { return model.get().channels.size() >= before + (size_t) kitSounds; }, 20000, longest);
        const auto withHeld = model.get().channels.size() - before;
        holdKitReadForTest ({});
        rep.check (aWhole && withHeld == (size_t) kitSounds,
                   "duas pastas juntas: com a leitura do B parada, o A entra inteiro ("_t + juce::String ((int) withHeld) + " canais)");
        waitFor ([&] { return model.get().channels.size() >= before + 2 * (size_t) kitSounds; }, 60000, longest);

        bool inOrder = model.get().channels.size() == before + 2 * (size_t) kitSounds;

        for (size_t i = 0; inOrder && i < 2 * (size_t) kitSounds; ++i)
            inOrder = model.get().channels[before + i].samplePath.contains (i < (size_t) kitSounds ? "juntos-a" : "juntos-b");

        rep.check (inOrder, "duas pastas soltas juntas: os 24 sons de uma, depois os 24 da outra ("_t
                                + juce::String ((int) (model.get().channels.size() - before)) + " canais)");
        app.run ("edit.undo");
        const auto afterOne = model.get().channels.size();
        app.run ("edit.undo");
        rep.check (afterOne == before + (size_t) kitSounds && model.get().channels.size() == before,
                   "duas pastas juntas: um Ctrl+Z tira um kit inteiro (sobraram "_t + juce::String ((int) (afterOne - before))
                       + "), o segundo tira o outro");
    }

    // (revisão da #289) Ctrl+Z entre dois lotes: o kit para (o resto não entra, o refazer fica) e o aviso diz isso
    {
        const auto k = folder.getChildFile ("desfazer").getChildFile ("kit sem nomes");
        kit.copyDirectoryTo (k);
        app.run ("project.new");
        const auto before = model.get().channels.size();
        juce::String told;
        const auto keepNotice = app.onNotice;
        app.onNotice = [&told] (const juce::String& text, bool) { told = text; };
        app.run ("channel.addKit", args ({ { "folder", k.getFullPathName() }, { "background", true } }));
        size_t atUndo = 0;
        const auto until = nowMs() + 60000.0;

        while (atUndo == 0 && nowMs() < until)
        {
            juce::MessageManager::getInstance()->runDispatchLoopUntil (1);

            if (model.get().channels.size() > before)
            {
                atUndo = model.get().channels.size();
                app.run ("edit.undo");
            }
        }

        for (int i = 0; i < 60; ++i)   // os lotes que sobravam teriam entrado aqui
            juce::MessageManager::getInstance()->runDispatchLoopUntil (5);

        app.onNotice = keepNotice;
        rep.check (atUndo > before && atUndo < before + (size_t) kitSounds && model.get().channels.size() == before
                       && app.getCommands().canRedo() && told.contains ("Ctrl+Z"),
                   "Ctrl+Z entre dois lotes: o kit para ("_t + juce::String ((int) (atUndo - before)) + " canais no Ctrl+Z, "
                       + juce::String ((int) (model.get().channels.size() - before)) + " depois), o refazer fica e o aviso diz (\"" + told + "\")");
    }

    // (revisão da #289) cancelar no meio: os sons que já entraram ficam e o aviso conta quantos de quantos
    {
        const auto k = folder.getChildFile ("cancelar").getChildFile ("kit sem nomes");
        kit.copyDirectoryTo (k);
        app.run ("project.new");
        const auto before = model.get().channels.size();
        juce::String told;
        const auto keepNotice = app.onNotice;
        app.onNotice = [&told] (const juce::String& text, bool) { told = text; };
        app.run ("channel.addKit", args ({ { "folder", k.getFullPathName() }, { "background", true } }));
        size_t atCancel = 0;
        const auto until = nowMs() + 60000.0;

        while (atCancel == 0 && nowMs() < until)
        {
            juce::MessageManager::getInstance()->runDispatchLoopUntil (1);

            if (model.get().channels.size() > before)
            {
                atCancel = model.get().channels.size();
                app.run ("audio.cancelBackground");
            }
        }

        for (int i = 0; i < 60; ++i)
            juce::MessageManager::getInstance()->runDispatchLoopUntil (5);

        app.onNotice = keepNotice;
        const auto kept = model.get().channels.size() - before;
        rep.check (atCancel > before && kept == atCancel - before && (int) kept < kitSounds
                       && told.contains ("entraram " + juce::String ((int) kept) + " de " + juce::String (kitSounds)),
                   "cancelar o kit no meio: ficam os "_t + juce::String ((int) kept) + " que entraram e o aviso conta (\"" + told + "\")");
    }

    // (revisão 2 da #289) a lista, o lote e o "rerun" não vêm dos argumentos: um cliente que manda uma pasta permitida
    // e um "plan" com um som de fora não faz o app abrir esse som, nem corta o kit com lotFrom/lotCount
    {
        const auto inside = folder.getChildFile ("dentro").getChildFile ("kit sem nomes");
        const auto outside = folder.getChildFile ("fora").getChildFile ("kit sem nomes");
        kit.copyDirectoryTo (inside);
        kit.copyDirectoryTo (outside);
        juce::Array<juce::var> plan;

        for (auto& f : outside.findChildFiles (juce::File::findFiles, true))
        {
            auto item = new juce::DynamicObject();
            item->setProperty ("path", f.getFullPathName());
            item->setProperty ("role", 0);
            plan.add (juce::var (item));
        }

        app.run ("project.new");
        const auto before = model.get().channels.size();
        app.run ("channel.addKit", args ({ { "folder", inside.getFullPathName() }, { "plan", plan }, { "lotFrom", 20 },
                                           { "lotCount", 1 }, { "rerun", true } }));
        int fromOutside = 0;

        for (size_t i = before; i < model.get().channels.size(); ++i)
            fromOutside += model.get().channels[i].samplePath.contains ("/fora/") ? 1 : 0;

        rep.check (! plan.isEmpty() && fromOutside == 0 && (int) (model.get().channels.size() - before) == kitSounds,
                   "um \"plan\", lotFrom e lotCount vindos de fora não valem: "_t + juce::String ((int) (model.get().channels.size() - before))
                       + " canais da pasta pedida, " + juce::String (fromOutside) + " de fora");
    }

    // (revisão 2) kit A entrando e kit B na fila: o Ctrl+Z no A também descarta o B (senão o B apagava o refazer)
    // e o cancelar descarta o B com aviso
    for (const bool undo : { true, false })
    {
        const auto a = folder.getChildFile (undo ? "fila-z-a" : "fila-c-a").getChildFile ("kit A");
        const auto b = folder.getChildFile (undo ? "fila-z-b" : "fila-c-b").getChildFile ("kit B");
        kit.copyDirectoryTo (a);
        kit.copyDirectoryTo (b);
        app.run ("project.new");
        const auto before = model.get().channels.size();
        juce::String told;
        const auto keepNotice = app.onNotice;
        app.onNotice = [&told] (const juce::String& text, bool) { told = text; };
        app.run ("channel.addKit", args ({ { "folder", a.getFullPathName() }, { "background", true } }));
        app.run ("channel.addKit", args ({ { "folder", b.getFullPathName() }, { "background", true } }));
        size_t atStop = 0;
        const auto until = nowMs() + 60000.0;

        while (atStop == 0 && nowMs() < until)
        {
            juce::MessageManager::getInstance()->runDispatchLoopUntil (1);

            if (model.get().channels.size() > before)
            {
                atStop = model.get().channels.size();
                app.run (undo ? "edit.undo" : "audio.cancelBackground");
            }
        }

        // o aviso sai na volta do próximo lote do A, que a fila do fundo (uma tarefa por vez) só entrega depois de ler
        // a pasta do B: numa máquina lenta isso passa de 1,5 s (#236, run 51815045571). Espera o aviso, com folga (30 s).
        const auto noticeUntil = nowMs() + 30000.0;

        while (told.isEmpty() && nowMs() < noticeUntil)
            juce::MessageManager::getInstance()->runDispatchLoopUntil (5);

        for (int i = 0; i < 300; ++i)   // o B teria entrado aqui
            juce::MessageManager::getInstance()->runDispatchLoopUntil (5);

        app.onNotice = keepNotice;
        int fromB = 0;

        for (size_t i = before; i < model.get().channels.size(); ++i)
            fromB += model.get().channels[i].samplePath.contains ("/kit B/") ? 1 : 0;

        const bool kept = undo ? model.get().channels.size() == before && app.getCommands().canRedo()
                               : model.get().channels.size() == atStop;
        rep.check (atStop > before && fromB == 0 && kept && told.contains ("kit B na fila"),
                   (undo ? "Ctrl+Z no kit A com o B na fila: o B não entra, o refazer fica"_t
                         : "cancelar com o kit B na fila: o B não entra"_t)
                       + " e o aviso diz (\"" + told + "\")");
    }

    // (revisão 2) a pasta some no meio: os sons que faltavam não entram e o aviso diz "entraram X de Y"
    {
        const auto k = folder.getChildFile ("some").getChildFile ("kit sem nomes");
        kit.copyDirectoryTo (k);
        app.run ("project.new");
        const auto before = model.get().channels.size();
        juce::String told;
        const auto keepNotice = app.onNotice;
        app.onNotice = [&told] (const juce::String& text, bool) { told = text; };
        app.run ("channel.addKit", args ({ { "folder", k.getFullPathName() }, { "background", true } }));
        bool gone = false;
        const auto until = nowMs() + 60000.0;

        while (! gone && nowMs() < until)
        {
            juce::MessageManager::getInstance()->runDispatchLoopUntil (1);

            if (model.get().channels.size() > before)
            {
                for (auto& f : k.findChildFiles (juce::File::findFiles, true))
                    f.deleteFile();   // os que já entraram podem estar abertos; os outros somem

                gone = true;
            }
        }

        for (int i = 0; i < 300; ++i)
            juce::MessageManager::getInstance()->runDispatchLoopUntil (5);

        app.onNotice = keepNotice;
        const int added = (int) (model.get().channels.size() - before);
        rep.check (gone && added < kitSounds && told.contains ("entraram " + juce::String (added) + " de " + juce::String (kitSounds))
                       && told.contains ("sumiram"),
                   "a pasta some no meio: "_t + juce::String (added) + " canais e o aviso conta (\"" + told + "\")");
    }

    // um som avulso no rack (channel.addSampler) usa a análise guardada pela leitura do kit: os sons do kit já lido
    // entram sem ler o disco de novo; os de uma cópia nova (outro caminho) ainda são lidos
    {
        const auto kitFresh = folder.getChildFile ("e").getChildFile ("kit sem nomes");
        kit.copyDirectoryTo (kitFresh);
        auto addAll = [&] (const juce::File& from)
        {
            app.run ("project.new");
            const auto t0 = nowMs();

            for (auto& f : from.findChildFiles (juce::File::findFiles, false, "*.wav"))
                app.run ("channel.addSampler", args ({ { "path", f.getFullPathName() } }));

            return nowMs() - t0;
        };
        const double fresh = addAll (kitFresh);
        const double known = addAll (kit);
        rep.check (known < fresh * 0.5,
                   "som avulso no rack: com a análise guardada pelo kit "_t + juce::String (known, 1) + " ms, lendo de novo "
                       + juce::String (fresh, 1) + " ms (" + juce::String (kitSounds) + " sons)");
    }

    // o fatiador pelo rack, em segundo plano: o canal novo fica selecionado quando chega, como no fatiar na hora
    {
        const auto beatLate = folder.getChildFile ("d").getChildFile ("beat para fatiar.wav");
        beatLate.getParentDirectory().createDirectory();
        beat.copyFileTo (beatLate);
        theme::LookAndFeel laf;
        juce::Component host;   // fora da área de trabalho: não rouba o foco de ninguém
        host.setLookAndFeel (&laf);
        host.setSize (1200, 500);
        ChannelRack rack (app);
        host.addAndMakeVisible (rack);
        rack.setBounds (host.getLocalBounds());

        app.run ("project.new");
        const auto count = model.get().channels.size();
        app.run ("channel.addSlicer", args ({ { "path", beatLate.getFullPathName() }, { "background", true } }));
        double longest = 0.0;
        const bool arrived = waitFor ([&] { return model.get().channels.size() > count; }, 60000, longest);
        rep.check (arrived && rack.getSelectedChannel() == model.get().channels.back().id,
                   "fatiar em segundo plano: o canal novo fica selecionado no rack quando chega"_t);

        // (revisão da #247) a pessoa escolhe outro canal enquanto o rack fatia: a escolha dela fica
        {
            const auto other = model.get().channels.front().id;
            const auto beatMoved = folder.getChildFile ("f").getChildFile ("beat para fatiar.wav");
            beatMoved.getParentDirectory().createDirectory();
            beat.copyFileTo (beatMoved);
            const auto before = model.get().channels.size();
            rack.sliceInBackground (beatMoved);
            rack.setSelectedChannel (other);
            const bool came = waitFor ([&] { return model.get().channels.size() > before; }, 60000, longest);
            rep.check (came && rack.getSelectedChannel() == other,
                       "fatiar pelo rack e escolher outro canal enquanto lê: a escolha da pessoa fica"_t);
        }

        host.removeChildComponent (&rack);
        host.setLookAndFeel (nullptr);
    }

    // abrir outro projeto durante a leitura: o kit não entra no projeto novo
    app.run ("project.new");
    const auto empty = model.get().channels.size();
    app.run ("channel.addKit", args ({ { "folder", kitLate.getFullPathName() }, { "background", true } }));
    app.run ("project.new");
    double longest = 0.0;
    waitFor ([] { return false; }, 3000, longest);
    rep.check (model.get().channels.size() == empty, "abrir outro projeto durante a leitura do kit: nada cai no projeto novo"_t);

    // (revisão da #247) a leitura que falhou não fica guardada: com o arquivo ilegível falha, liberado (mesmo caminho,
    // tamanho e data) dá certo sem reiniciar
    {
        const auto locked = folder.getChildFile ("g").getChildFile ("beat preso.wav");
        locked.getParentDirectory().createDirectory();
        beat.copyFileTo (locked);
        juce::MemoryBlock good;
        locked.loadFileAsData (good);
        const auto when = locked.getLastModificationTime();
        juce::MemoryBlock junk (good.getSize(), true);   // o mesmo tamanho, sem cabeçalho de áudio: a leitura falha
        locked.replaceWithData (junk.getData(), junk.getSize());
        locked.setLastModificationTime (when);
        app.run ("project.new");
        const auto failed = app.run ("channel.addSlicer", args ({ { "path", locked.getFullPathName() } }));
        locked.replaceWithData (good.getData(), good.getSize());
        locked.setLastModificationTime (when);
        const auto worked = app.run ("channel.addSlicer", args ({ { "path", locked.getFullPathName() } }));
        rep.check (! failed.ok && worked.ok, "fatiar um arquivo ilegível falha; liberado, o mesmo arquivo fatia sem reiniciar o app ("_t
                                                 + (worked.ok ? juce::String ("ok") : worked.error) + ")");
    }

    // (revisão da #247) fatiar na hora para um padrão que não existe falha; o kit de fundo avisa os sons que ficaram de fora
    {
        app.run ("project.new");
        const auto missing = app.run ("channel.addSlicer", args ({ { "path", beat.getFullPathName() }, { "pattern", "nao-existe" } }));
        rep.check (! missing.ok, "fatiar na hora para um padrão que não existe: falha com o motivo ("_t + missing.error + ")");

        juce::String lastNotice;
        const auto keepNotice = app.onNotice;
        app.onNotice = [&lastNotice] (const juce::String& text, bool) { lastNotice = text; };
        app.run ("channel.addKit", args ({ { "folder", kit.getFullPathName() }, { "max", 2 }, { "background", true } }));
        double kitLongest = 0.0;
        waitFor ([&] { return lastNotice.startsWith ("Kit "); }, 60000, kitLongest);
        app.onNotice = keepNotice;
        rep.check (lastNotice.contains ("ficaram de fora"), "kit em segundo plano com limite: o aviso diz quantos sons ficaram de fora (\""_t
                                                              + lastNotice + "\")");
    }

    app.getProjector().setAsyncSampleLoads (false);
    folder.deleteRecursively();
}

} // namespace whynot::selftest
