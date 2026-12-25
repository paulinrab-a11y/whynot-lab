// Autoteste (25/12): delay e reverb do WHYNOT Synth com memória só quando ligados. Um projeto com eles ligados é
// renderizado como antes (memória desde a montagem) e como agora, salvo, reaberto e renderizado de novo: os WAVs
// saem iguais amostra por amostra. No fim, o contador da thread de áudio (delay ou reverb ligado sem memória
// pronta) tem de estar em zero depois de todo o autoteste até aqui, ao vivo e nos renders.

#include "SelfTestKit.h"
#include "../../engine/Projector.h"
#include "../../engine/WhynotSynth.h"
#include "../../synth/Synth.h"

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

    app.run ("project.new");
}

} // namespace whynot::selftest
