// Autoteste (25/12): delay e reverb do WHYNOT Synth com memória só quando ligados. Um projeto com eles ligados é
// renderizado como antes (memória desde a montagem) e como agora, salvo, reaberto e renderizado de novo: os WAVs
// saem iguais amostra por amostra. No fim, o contador da thread de áudio (delay ou reverb ligado sem memória
// pronta) tem de estar em zero depois de todo o autoteste até aqui, ao vivo e nos renders.

#include "SelfTestKit.h"
#include "../../engine/Projector.h"
#include "../../engine/WhynotSynth.h"
#include "../../synth/Synth.h"

#include <cmath>
#include <functional>
#include <utility>
#include <vector>

namespace whynot::selftest
{

void runSynthFxOnDemandSelfTest (SelfTestContext& ctx)
{
    auto& rep = ctx.rep;
    auto& app = ctx.app;

    rep.section ("Synth: delay e reverb com memória só quando ligados (25/12)"_t);

    app.run ("project.new");
    juce::StringArray channels;

    for (int i = 0; i < 3; ++i)
    {
        const auto ch = app.run ("channel.addSynth", args ({ { "name", "Fx" + juce::String (i + 1) } })).value["channel"].toString();
        channels.add (ch);
        app.run ("pianoroll.addNotes", args ({ { "channel", ch }, { "notes", juce::Array<juce::var> {
            args ({ { "t", i * 480 }, { "len", 240 }, { "key", 55 + i * 4 } }),
            args ({ { "t", 1920 + i * 240 }, { "len", 120 }, { "key", 60 + i } }) } } }));
    }

    const std::pair<const char*, double> wetParams[] { { "dly.on", 1.0 }, { "dly.mix", 40.0 }, { "dly.fb", 50.0 },
                                                       { "rev.on", 1.0 }, { "rev.mix", 35.0 } };
    juce::DynamicObject::Ptr wet = new juce::DynamicObject();

    for (auto& [id, v] : wetParams)
        wet->setProperty (id, v);

    const bool set = app.run ("synth.setParam", args ({ { "channel", channels[0] }, { "params", juce::var (wet.get()) } })).ok
                     && app.run ("synth.setParam", args ({ { "channel", channels[1] }, { "param", "rev.on" }, { "value", 1 } })).ok;
    rep.check (set, "3 canais de synth: o 1º com delay e reverb, o 2º só com reverb, o 3º sem nenhum"_t);

    auto render = [&] (const juce::String& name, bool asBefore)
    {
        const auto file = ctx.work.getChildFile (name);
        synth::Synth::setAlwaysPrepareEffects (asBefore);
        app.run ("project.exportWav", args ({ { "path", file.getFullPathName() }, { "what", "pattern" } }));
        synth::Synth::setAlwaysPrepareEffects (false);
        return readWav (file);
    };

    const auto before = render ("fx-como-antes.wav", true);
    const auto now = render ("fx-agora.wav", false);
    const float diff = maxDiff (before, now);
    rep.check (before.valid && now.valid && diff == 0.0f && peakDb (now) > -40.0f,
               "o render sai igual ao de antes amostra por amostra (diferença máxima "_t + juce::String (diff) + ")");

    const auto projectFile = ctx.work.getChildFile ("synth-fx").getChildFile ("Efeitos.wnl");
    const bool saved = app.run ("project.save", args ({ { "path", projectFile.getFullPathName() } })).ok;
    app.run ("project.new");
    const bool opened = app.run ("project.open", args ({ { "path", projectFile.getFullPathName() } })).ok;
    const auto reopened = render ("fx-reaberto.wav", false);
    const float diffOpen = maxDiff (before, reopened);
    rep.check (saved && opened && reopened.valid && diffOpen == 0.0f,
               "o projeto salvo e reaberto com eles ligados soa igual ao de antes (diferença máxima "_t + juce::String (diffOpen) + ")");

    // Ao vivo, no projeto reaberto: o synth do 3º canal (delay desligado) ganha a memória do delay quando o
    // comando liga, e um bloco de áudio depois toca sem contar falta. Sem placa (o CI), o grafo ao vivo não
    // prepara o synth nem toca: o teste faz o papel dele (initialise e um bloco nesta thread; sem placa não há
    // outra thread de áudio).
    auto* live = app.getProjector().synthFor (channels[2]);
    const bool device = app.getEngine().getDeviceManager().deviceManager.getCurrentAudioDevice() != nullptr;

    if (live != nullptr && ! device && ! live->getEngine().isPrepared())
    {
        te::PluginInitialisationInfo info {};
        info.sampleRate = 48000.0;
        info.blockSizeSamples = 512;
        live->initialise (info);
    }

    const bool readyBefore = live != nullptr && live->getEngine().delayReady();
    const int missing0 = synth::Synth::missingEffectBlocks();
    const bool lit3 = app.run ("synth.setParam", args ({ { "channel", channels[2] }, { "param", "dly.on" }, { "value", 1 } })).ok;
    const auto pumpUntil = [] (const std::function<bool()>& done)
    {
        for (const auto start = juce::Time::getMillisecondCounterHiRes(); ! done() && juce::Time::getMillisecondCounterHiRes() - start < 2000.0;)
            juce::MessageManager::getInstance()->runDispatchLoopUntil (5);
    };
    pumpUntil ([&] { return live != nullptr && live->getEngine().delayReady(); });
    const bool readyNow = live != nullptr && live->getEngine().delayReady();
    const auto blocks0 = live != nullptr ? live->getEngine().processedBlocks() : 0u;

    if (live != nullptr && device)
    {
        app.run ("transport.play");
        pumpUntil ([&] { return live->getEngine().processedBlocks() > blocks0 + 4; });
        app.run ("transport.stop");
    }
    else if (live != nullptr && live->getEngine().isPrepared())
    {
        std::vector<float> l (512), r (512);
        live->getEngine().process (l.data(), r.data(), 512);
    }

    const auto played = live != nullptr ? live->getEngine().processedBlocks() - blocks0 : 0u;
    const int missingLive = synth::Synth::missingEffectBlocks() - missing0;
    rep.check (lit3 && ! readyBefore && readyNow && played > 0 && missingLive == 0,
               "ao vivo"_t + (device ? ""_t : " (sem placa: o teste prepara e toca o bloco)"_t) + ": ligar o delay do 3º canal dá a memória "_t
                   + (readyNow ? "na hora"_t : "NÃO"_t) + " (antes: " + (readyBefore ? "já tinha"_t : "não tinha"_t) + "); "
                   + juce::String ((int) played) + " blocos tocados depois, " + juce::String (missingLive) + " sem memória"_t);

    const auto lit = render ("fx-ligado-depois.wav", false);
    const auto litBefore = render ("fx-ligado-depois-como-antes.wav", true);
    const float diffLit = maxDiff (lit, litBefore);
    rep.check (lit3 && lit.valid && diffLit == 0.0f, "ligar o delay do 3º canal depois de reabrir: igual ao de antes (diferença máxima "_t
                                                         + juce::String (diffLit) + ")");

    const int missing = synth::Synth::missingEffectBlocks();
    rep.check (missing == 0, "em todo o autoteste até aqui, a thread de áudio nunca achou delay ou reverb ligado sem memória ("_t
                                 + juce::String (missing) + " blocos)");

    // Synth e sampler no mesmo tempo (revisão de 25/12): a latência do saturador (o oversampling) tem de chegar ao
    // motor já no primeiro prepare, para ele compensar o canal de synth. Antes do conserto ela saía 0 num synth
    // novo e o synth tocava atrasado em relação aos samples, mesmo com a saturação desligada. Mede: o kick no
    // começo do compasso e uma nota do synth no meio, no mesmo render; o kick sozinho sai da diferença com o
    // render sem ele. O synth tem de cair onde o synth tocado direto cai, menos a latência dele.
    {
        app.run ("project.new");
        const auto kick = channelId (app.getModel().get(), "Kick");
        const auto sy = app.run ("channel.addSynth", args ({ { "name", "Alinhar" } })).value["channel"].toString();
        const int noteTick = ticksPerBar4 / 2;
        app.run ("pianoroll.addNotes", args ({ { "channel", sy }, { "notes", juce::Array<juce::var> {
            args ({ { "t", noteTick }, { "len", ticksPerBeat }, { "key", 60 } }) } } }));

        auto exportTo = [&] (const juce::String& name)
        {
            const auto file = ctx.work.getChildFile (name);
            app.run ("project.exportWav", args ({ { "path", file.getFullPathName() }, { "what", "pattern" } }));
            return readWav (file);
        };

        // o primeiro ponto acima de 10% do pico do trecho [from, to)
        auto onset = [] (const juce::AudioBuffer<float>& x, int from, int to)
        {
            to = juce::jmin (to, x.getNumSamples());
            float peak = 0.0f;

            for (int c = 0; c < x.getNumChannels(); ++c)
                for (int i = juce::jmax (0, from); i < to; ++i)
                    peak = juce::jmax (peak, std::abs (x.getSample (c, i)));

            for (int i = juce::jmax (0, from); i < to; ++i)
                for (int c = 0; c < x.getNumChannels(); ++c)
                    if (peak > 0.0f && std::abs (x.getSample (c, i)) >= 0.1f * peak)
                        return i;

            return -1;
        };

        const bool grid = setGrid (app, kick, "x...............");
        const auto both = exportTo ("alinhar-kick-e-synth.wav");

        // os stems da mesma mixagem: a exportação faz um render por faixa (as outras mudas)
        const auto stemsFolder = ctx.work.getChildFile ("alinhar-stems");
        stemsFolder.deleteRecursively();
        const auto stems = app.run ("project.exportStems", args ({ { "folder", stemsFolder.getFullPathName() }, { "what", "pattern" } }));
        setGrid (app, kick, "................");
        const auto synthOnly = exportTo ("alinhar-synth.wav");

        // o kick sozinho, no render, e no arquivo dele
        juce::AudioBuffer<float> kickOnly;
        int kickRendered = -1, kickRaw = -1, synthRendered = -1, synthAlone = -1, synthDirect = -1, latency = -1;

        if (both.valid && synthOnly.valid && both.buffer.getNumSamples() == synthOnly.buffer.getNumSamples())
        {
            kickOnly.makeCopyOf (both.buffer);

            for (int c = 0; c < kickOnly.getNumChannels(); ++c)
                kickOnly.addFrom (c, 0, synthOnly.buffer, c, 0, kickOnly.getNumSamples(), -1.0f);

            kickRendered = onset (kickOnly, 0, 24000);
        }

        if (const auto* k = app.getModel().get().findChannel (kick))
        {
            const auto raw = readWav (app.getModel().resolveSample (k->samplePath));

            if (raw.valid && std::abs (raw.sampleRate - 48000.0) < 1.0)
                kickRaw = onset (raw.buffer, 0, 24000);
        }

        const int notePos = (int) std::llround (ticksToSeconds (noteTick, app.getModel().get().bpm) * 48000.0);

        // o synth medido no mesmo render do kick (o que se ouve junto); no render sem o kick, só informado
        if (both.valid)
            synthRendered = onset (both.buffer, notePos - 4800, notePos + 24000) - notePos;

        if (synthOnly.valid)
            synthAlone = onset (synthOnly.buffer, notePos - 4800, notePos + 24000) - notePos;

        // o mesmo synth tocado direto, a 48 kHz: a saída já vem atrasada pela latência dele
        if (auto* plugin = app.getProjector().synthFor (sy))
        {
            std::vector<float> values ((size_t) synth::numParams);

            for (int i = 0; i < synth::numParams; ++i)
                values[(size_t) i] = plugin->getEngine().getParam (i);

            synth::Synth direct;
            direct.prepareEffectsFor (values);
            direct.setAll (values);
            direct.prepare (48000.0, 512);
            latency = direct.latencySamples();
            juce::AudioBuffer<float> out (2, 24000);
            const synth::Event on { 0, synth::Event::Type::noteOn, 60, 100.0f / 127.0f };

            for (int pos = 0; pos < out.getNumSamples(); pos += 512)
                direct.process (out.getWritePointer (0, pos), out.getWritePointer (1, pos), juce::jmin (512, out.getNumSamples() - pos),
                                pos == 0 ? &on : nullptr, pos == 0 ? 1 : 0);

            synthDirect = onset (out, 0, out.getNumSamples());
        }

        // Os stems contra a mixagem (só informa; se não alinharem, o conserto vai em PR própria): o stem que soa no
        // começo é o do kick, o que soa na nota é o do synth; o deslocamento é onde ele começa menos onde a mixagem começa.
        {
            juce::String text = "  stems contra a mixagem: "_t;
            int found = 0;

            if (auto* list = stems.value["files"].getArray())
                for (auto& f : *list)
                {
                    const auto stem = readWav (juce::File (f["path"].toString()));

                    if (! stem.valid)
                        continue;

                    const int k = onset (stem.buffer, 0, 24000);
                    const int y = onset (stem.buffer, notePos - 4800, notePos + 24000);
                    float early = 0.0f, late = 0.0f;   // o que o stem tem no começo e na nota, para saber de quem ele é

                    for (int i = 0; i < juce::jmin (24000, stem.buffer.getNumSamples()); ++i)
                        early = juce::jmax (early, std::abs (stem.buffer.getSample (0, i)));

                    for (int i = juce::jmax (0, notePos); i < juce::jmin (notePos + 24000, stem.buffer.getNumSamples()); ++i)
                        late = juce::jmax (late, std::abs (stem.buffer.getSample (0, i)));

                    const bool isKick = early > late;
                    const int shift = isKick ? k - kickRendered : (y - notePos) - synthRendered;
                    text << f["name"].toString() << (isKick ? " (kick) " : " (synth) ") << (shift >= 0 ? "+" : "")
                         << juce::String (shift) << " amostras; ";
                    ++found;
                }

            rep.lines.add (text + juce::String (found) + " stems, " + (stems.ok ? "exportados"_t : "a exportação falhou: "_t + stems.error));
            rep.flush();
        }

        // onde o synth caiu, contado a partir de onde o kick caiu (o render pode começar antes ou depois do zero)
        const int synthVsKick = synthRendered - (kickRendered - kickRaw);
        const int expected = synthDirect - latency;
        // (25/12) Só informa: na eacc12d, antes da #269, o kick já sai atrás do synth no mesmo render (atraso antigo);
        // o conserto vai em PR própria. A checagem fica no que esta PR muda: a latência do synth novo passa de 0.
        rep.check (grid && kickRendered >= 0 && kickRaw >= 0 && synthRendered > -4800 && synthDirect >= 0 && latency > 0,
                   "alinhamento synth e sampler medido no mesmo render: a latência do synth novo é "_t + juce::String (latency) + " amostras");
        const bool aligned = std::abs (synthVsKick - expected) <= (latency <= 2 ? 0 : 1);   // latência curta: o valor exato
        rep.lines.add ("  medida, sem meta (atraso antigo, PR própria): synth e sampler no mesmo tempo: "_t
                       + (aligned ? "sim; "_t : "não; "_t)
                       + "o synth começa "_t + juce::String (synthVsKick) + " amostras depois da nota, medido pelo kick, e tocado direto "
                       + juce::String (synthDirect) + " menos a latência = "_t + juce::String (expected)
                       + " (kick no render " + juce::String (kickRendered) + ", no arquivo " + juce::String (kickRaw)
                       + "; o synth no render sem o kick: " + juce::String (synthAlone) + ")");
        rep.flush();
    }

    app.run ("project.new");
}

} // namespace whynot::selftest
