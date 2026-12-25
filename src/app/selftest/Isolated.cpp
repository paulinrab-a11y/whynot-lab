// Autoteste do plugin isolado (item 11): o WHYNOT Teste Ganho num processo filho, áudio pela memória
// compartilhada com um bloco de atraso, queda e trava de propósito sem derrubar o app, recarregar,
// e o mesmo plugin como insert do mixer, com o projeto salvando depois da queda.

#include "SelfTestKit.h"
#include "../../plugins/IsolatedPlugin.h"

#include <optional>

namespace whynot::selftest
{

namespace
{
    void pump (int ms)   { juce::MessageManager::getInstance()->runDispatchLoopUntil (ms); }

    /** Roda a fila de mensagens até `done` (o timer do plugin isolado percebe a queda ou a trava) ou `maxMs`;
        devolve o tempo que levou. Com a máquina carregada, o Windows leva segundos para encerrar o filho que caiu. */
    double pumpUntil (std::function<bool()> done, double maxMs)
    {
        const double t0 = juce::Time::getMillisecondCounterHiRes();

        while (! done() && juce::Time::getMillisecondCounterHiRes() - t0 < maxMs)
            pump (20);

        return juce::Time::getMillisecondCounterHiRes() - t0;
    }

    /** Um seno de 440 Hz em 0,5, contínuo entre blocos. */
    struct Sine
    {
        double phase = 0, rate = 48000;

        void fill (juce::AudioBuffer<float>& b)
        {
            for (int i = 0; i < b.getNumSamples(); ++i, phase += juce::MathConstants<double>::twoPi * 440.0 / rate)
                for (int ch = 0; ch < b.getNumChannels(); ++ch)
                    b.setSample (ch, i, (float) (0.5 * std::sin (phase)));
        }
    };

    /** Entrada e saída em sequência (canal 0) e o tempo de cada processBlock. */
    struct Run
    {
        std::vector<float> in, out;
        double msPerBlock = 0, maxMs = 0;
    };

    Run play (juce::AudioProcessor& p, int blocks, int block, Sine& sine, float firstSample = 0.0f)
    {
        Run r;
        juce::AudioBuffer<float> b (2, block);
        juce::MidiBuffer midi;

        for (int k = 0; k < blocks; ++k)
        {
            sine.fill (b);

            if (k == 0 && firstSample != 0.0f)
                b.setSample (0, 0, firstSample);

            r.in.insert (r.in.end(), b.getReadPointer (0), b.getReadPointer (0) + block);
            const double t0 = juce::Time::getMillisecondCounterHiRes();
            p.processBlock (b, midi);
            const double ms = juce::Time::getMillisecondCounterHiRes() - t0;
            r.msPerBlock += ms / blocks;
            r.maxMs = juce::jmax (r.maxMs, ms);
            r.out.insert (r.out.end(), b.getReadPointer (0), b.getReadPointer (0) + block);
        }

        return r;
    }

    /** Maior diferença entre a saída e a entrada atrasada de `delay` amostras. */
    float delayedDiff (const Run& r, int delay)
    {
        float worst = 0;

        for (size_t i = (size_t) delay; i < r.out.size(); ++i)
            worst = juce::jmax (worst, std::abs (r.out[i] - r.in[i - (size_t) delay]));

        return worst;
    }

    float peak (const std::vector<float>& v, size_t from = 0)
    {
        float m = 0;

        for (size_t i = from; i < v.size(); ++i)
            m = juce::jmax (m, std::abs (v[i]));

        return m;
    }
}

void runIsolatedSelfTest (SelfTestContext& ctx)
{
    auto& rep = ctx.rep;
    auto& app = ctx.app;

    rep.section ("Plugins VST3: rodar isolado (processo separado)");

   #if ! JUCE_WINDOWS
    // o isolamento usa memória compartilhada e eventos do Win32; fora do Windows o plugin abre no próprio app
    rep.lines.add ("  (pulado: rodar isolado só existe no Windows)"_t);
    rep.flush();
    juce::ignoreUnused (app);
    return;
   #endif

    std::optional<juce::PluginDescription> gain;

    for (auto& d : app.knownPlugins())
        if (d.name == "WHYNOT Teste Ganho")
            gain = d;

    if (! gain.has_value())
    {
        rep.check (false, "WHYNOT Teste Ganho no catálogo (o scan da seção Plugins VST3 precisa ter rodado)"_t);
        return;
    }

    constexpr int block = 512;
    constexpr double rate = 48000.0;
    juce::String error;
    auto iso = IsolatedPluginInstance::create (*gain, rate, block, error);
    rep.check (iso != nullptr && iso->childPid() != 0,
               "o plugin abre num processo filho (pid "_t + juce::String (iso != nullptr ? iso->childPid() : 0) + ")"
                   + (error.isNotEmpty() ? ": " + error : juce::String()));

    if (iso == nullptr)
        return;

    int failures = 0;
    iso->onFailure = [&failures] (IsolatedPluginInstance&) { ++failures; };
    iso->prepareToPlay (rate, block);
    rep.check (iso->getLatencySamples() == block && iso->extraLatency() == block,
               "a latência do isolamento (um bloco) vai para o PDC: "_t + juce::String (iso->getLatencySamples()) + " amostras ("
                   + juce::String (1000.0 * block / rate, 1) + " ms a 48 kHz)");

    // o mesmo plugin aberto aqui dentro, para comparar o custo
    Sine sineA, sineB;
    juce::VST3PluginFormat format;
    juce::String directError;
    auto direct = format.createInstanceFromDescription (*gain, rate, block, directError);
    Run inside;

    if (direct != nullptr)
    {
        direct->prepareToPlay (rate, block);
        inside = play (*direct, 4000, block, sineB);
    }

    const double cpuBefore = iso->childCpuMs();
    const auto run = play (*iso, 4000, block, sineA);
    const double childCpu = iso->childCpuMs() - cpuBefore;
    const auto st = iso->stats();
    const float diff = delayedDiff (run, block);
    rep.check (diff < 1.0e-6f && st.late == 0 && peak (run.out, block) > 0.45f,
               "o áudio vai e volta pela memória compartilhada: saída = entrada atrasada de 1 bloco (diferença máxima "_t
                   + juce::String (diff, 8) + ", " + juce::String (st.late) + " blocos atrasados de " + juce::String (st.blocks) + ")");

    const double budgetMs = 1000.0 * block / rate;
    auto us = [] (double ms) { return juce::String (juce::roundToInt (ms * 1000.0)); };
    rep.check (true, "custo medido (4000 blocos de 512): no app "_t + us (run.msPerBlock) + " us por bloco (máx " + juce::String (run.maxMs, 2)
                         + " ms), CPU do processo filho " + us (childCpu / 4000.0) + " us por bloco ("
                         + juce::String (100.0 * (run.msPerBlock + childCpu / 4000.0) / budgetMs, 2) + "% do bloco de " + juce::String (budgetMs, 1)
                         + " ms); o mesmo plugin dentro do app: " + us (inside.msPerBlock) + " us");

    juce::MemoryBlock state;
    iso->getStateInformation (state);
    rep.check (state.getSize() > 0, "o estado vem do processo filho ("_t + juce::String ((int) state.getSize()) + " bytes)");
    rep.check (iso->testChildEditor(), "a janela do plugin abre no processo filho (editor criado fora da tela e fechado)"_t);

    //--------------------------------------------------------------------------
    // queda de verdade: o plugin acessa memória inválida no processBlock
    const int crashedPid = iso->childPid();
    play (*iso, 2, block, sineA, 1234.5f);
    const double crashMs = pumpUntil ([&] { return failures > 0; }, 15000);
    const auto afterCrash = play (*iso, 20, block, sineA);
    rep.check (iso->health() == IsolatedPluginInstance::Health::crashed && failures == 1,
               "o plugin cai no processo filho e o app continua (percebido em "_t + juce::String (juce::roundToInt (crashMs)) + " ms): "
                   + iso->problem());
    // (25/12, revisão da #246) efeito parado deixa passar o som seco, sem latência (antes: a trilha ficava muda)
    float dryDiff = 0.0f;   // o primeiro bloco seco entra em rampa

    for (size_t i = (size_t) block; i < afterCrash.out.size(); ++i)
        dryDiff = juce::jmax (dryDiff, std::abs (afterCrash.out[i] - afterCrash.in[i]));

    rep.check (dryDiff < 1.0e-6f && iso->getLatencySamples() == 0,
               "depois da queda o som seco passa, sem latência"_t);

    juce::MemoryBlock stateAfterCrash;
    iso->getStateInformation (stateAfterCrash);
    rep.check (stateAfterCrash == state, "depois da queda o estado que sai é o último bom (projeto salvável)"_t);

    rep.check (iso->reload (error) && iso->childPid() != 0 && iso->childPid() != crashedPid,
               "Recarregar abre outro processo com o último estado"_t + (error.isNotEmpty() ? ": " + error : juce::String()));
    iso->prepareToPlay (rate, block);
    const auto afterReload = play (*iso, 50, block, sineA);
    // a troca do som seco para o do plugin é em rampa (1 bloco de atraso + 256 amostras): compara depois dela
    float reloadDiff = 0.0f;

    for (size_t i = (size_t) (2 * block + 256); i < afterReload.out.size(); ++i)
        reloadDiff = juce::jmax (reloadDiff, std::abs (afterReload.out[i] - afterReload.in[i - (size_t) block]));

    rep.check (reloadDiff < 1.0e-6f && peak (afterReload.out, (size_t) (2 * block + 256)) > 0.45f,
               "depois de recarregar o áudio volta igual"_t);

    //--------------------------------------------------------------------------
    // trava de verdade: o processBlock do plugin nunca volta (o pipe de controle continua respondendo)
    const double t0 = juce::Time::getMillisecondCounterHiRes();
    play (*iso, 2, block, sineA, 4321.5f);
    int blocksUntilMute = 0;

    while (iso->health() == IsolatedPluginInstance::Health::running && blocksUntilMute < 2000)
    {
        play (*iso, 1, block, sineA);
        ++blocksUntilMute;
    }

    pumpUntil ([&] { return failures >= 2 && iso->childPid() == 0; }, 15000);
    const double hangMs = juce::Time::getMillisecondCounterHiRes() - t0;
    rep.check (iso->health() == IsolatedPluginInstance::Health::hung && failures == 2 && iso->childPid() == 0,
               "o plugin trava no processo filho: o app desiste, mata o processo e avisa ("_t + juce::String (blocksUntilMute)
                   + " blocos, " + juce::String (hangMs / 1000.0, 1) + " s de relógio): " + iso->problem());
    rep.check (iso->reload (error), "Recarregar depois da trava"_t + (error.isNotEmpty() ? ": " + error : juce::String()));
    iso.reset();

    //--------------------------------------------------------------------------
    // no projeto: o insert do mixer abre isolado pelo Tracktion, cai, avisa e o projeto salva
    app.run ("project.new");
    const auto marked = app.run ("plugins.setIsolated", args ({ { "plugin", gain->createIdentifierString() }, { "isolated", true } }));
    rep.check (marked.ok && (bool) marked.value["isolated"], "plugins.setIsolated marca o plugin como isolado"_t);

    juce::String noticeText;
    std::function<void()> reloadAction;
    auto previous = app.onPluginFailure;
    app.onPluginFailure = [&] (const juce::String& text, std::function<void()> reload) { noticeText = text; reloadAction = std::move (reload); };

    const auto track = app.run ("mixer.addTrack", args ({ { "name", "Isolado" } }));
    const auto trackId = track.value["track"].toString();
    const auto added = app.run ("mixer.addPluginInsert", args ({ { "track", trackId }, { "plugin", gain->createIdentifierString() } }));
    auto* inProject = dynamic_cast<IsolatedPluginInstance*> (added.ok ? app.insertPluginInstance (trackId, added.value["insert"].toString()) : nullptr);

    // (25/12) efeito abrindo passa o som seco, com latência zero: a do isolamento entra quando ele abre
    if (inProject != nullptr)
        pumpUntil ([&] { return inProject->health() != IsolatedPluginInstance::Health::loading; }, 30000);

    rep.check (inProject != nullptr && inProject->extraLatency() > 0 && inProject->getLatencySamples() >= inProject->extraLatency(),
               "o insert do mixer abre isolado e o Tracktion recebe a latência ("_t
                   + juce::String (inProject != nullptr ? inProject->getLatencySamples() : -1) + " amostras)"
                   + (added.ok ? juce::String() : ": " + added.error + track.error));

    if (inProject != nullptr)
    {
        // (24/12) no projeto o plugin abre sem a tela esperar (createLoading): derruba depois que ele abriu
        pumpUntil ([&] { return inProject->health() != IsolatedPluginInstance::Health::loading; }, 30000);
        inProject->killChildForTest();
        pumpUntil ([&] { return noticeText.isNotEmpty(); }, 10000);   // 23/12: 500 ms fixos não bastaram com a máquina cheia
        rep.check (noticeText.contains ("WHYNOT Teste Ganho") && noticeText.contains ("caiu") && reloadAction != nullptr,
                   "a barra avisa qual plugin caiu e oferece Recarregar: "_t + noticeText);

        const auto file = ctx.work.getChildFile ("isolado.wnl");
        const auto saved = app.run ("project.save", args ({ { "path", file.getFullPathName() } }));
        rep.check (saved.ok && file.existsAsFile(), "com o plugin caído o projeto salva"_t + (saved.ok ? juce::String() : ": " + saved.error));

        if (reloadAction != nullptr)
            reloadAction();

        // (25/12) o Recarregar abre sem a tela esperar: o plugin volta quando o processo novo abrir
        pumpUntil ([&] { return inProject->health() != IsolatedPluginInstance::Health::loading; }, 30000);
        rep.check (inProject->health() == IsolatedPluginInstance::Health::running, "o Recarregar da barra volta o plugin"_t);
    }

    app.onPluginFailure = previous;
    app.run ("plugins.setIsolated", args ({ { "plugin", gain->createIdentifierString() }, { "isolated", false } }));
    app.run ("project.new");
}

} // namespace whynot::selftest
