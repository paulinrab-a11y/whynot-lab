// Autoteste (leva 46): subir o volume aparece na tela, não só no número. Queixa de um usuário real (Paulo): "você aumenta
// os decibéis e ele não aumenta visualmente, só mostra o númerozinho". Duas leituras: (a) o fader na tela segue o dB por
// todos os caminhos (arrastar, rolar, comando, desfazer e a curva de automação tocando); (b) o medidor da trilha e o do
// master ficam depois do fader: com um tom tocando, +6 dB no fader sobem 6 dB o som que os dois medidores leem.

#include "SelfTestKit.h"
#include "../../ui/MixerView.h"
#include "../../automation/AutomationTarget.h"
#include "../../engine/Projector.h"

namespace whynot::selftest
{

namespace
{
    constexpr double rate = 44100.0;

    bool writeTone (const juce::File& f, double seconds)
    {
        const int n = (int) (seconds * rate);
        juce::AudioBuffer<float> b (2, n);

        for (int i = 0; i < n; ++i)
            for (int ch = 0; ch < 2; ++ch)
                b.setSample (ch, i, (float) (0.1 * std::sin (juce::MathConstants<double>::twoPi * 440.0 * i / rate)));   // -20 dBFS

        f.getParentDirectory().createDirectory();
        f.deleteFile();
        juce::WavAudioFormat wav;
        std::unique_ptr<juce::OutputStream> stream (f.createOutputStream().release());

        if (stream == nullptr)
            return false;

        auto options = juce::AudioFormatWriterOptions().withSampleRate (rate).withNumChannels (2).withBitsPerSample (24);
        auto writer = wav.createWriterFor (stream, options);
        return writer != nullptr && writer->writeFromAudioSampleBuffer (b, 0, n);
    }

    /** O render do Exportar no Edit do app: o grafo passa pelos medidores das trilhas, como tocando. */
    bool renderEdit (te::Edit& edit, double seconds, const juce::File& out)
    {
        out.deleteFile();
        te::Renderer::Parameters params (edit);
        params.destFile = out;
        params.audioFormat = edit.engine.getAudioFileFormatManager().getWavFormat();
        params.bitDepth = 24;
        params.sampleRateForAudio = rate;
        params.blockSizeForAudio = 512;
        params.time = { te::TimePosition(), te::TimePosition::fromSeconds (seconds) };
        params.usePlugins = true;
        params.useMasterPlugins = true;
        params.canRenderInMono = false;
        params.checkNodesForAudio = false;
        params.ditheringEnabled = false;

        te::Edit::ScopedRenderStatus status (edit, true);
        std::atomic<float> progress { 0.0f };
        auto task = te::render_utils::createRenderTask (params, "Autoteste do medidor", &progress, nullptr);

        if (task == nullptr)
            return false;

        while (task->runJob() == juce::ThreadPoolJob::jobNeedsRunningAgain)
        {}

        const bool ok = task->errorMessage.isEmpty();
        task = nullptr;
        return ok;
    }

    juce::MouseEvent mouseAt (juce::Component& c, juce::Point<float> p, juce::Point<float> down, bool pressed = true)
    {
        const auto now = juce::Time::getCurrentTime();
        return { juce::Desktop::getInstance().getMainMouseSource(), p, juce::ModifierKeys (pressed ? juce::ModifierKeys::leftButtonModifier : 0),
                 juce::MouseInputSource::defaultPressure, juce::MouseInputSource::defaultOrientation,
                 juce::MouseInputSource::defaultRotation, juce::MouseInputSource::defaultTiltX, juce::MouseInputSource::defaultTiltY,
                 &c, &c, now, down, now, 1, p != down };
    }

    MixerStrip* findStrip (juce::Component& root, const juce::String& id)
    {
        for (auto* c : root.getChildren())
        {
            if (auto* s = dynamic_cast<MixerStrip*> (c); s != nullptr && s->getTrackId() == id)
                return s;

            if (auto* s = findStrip (*c, id))
                return s;
        }

        return nullptr;
    }
}

void runMixerVolumeShownSelfTest (SelfTestContext& ctx)
{
    auto& rep = ctx.rep;
    auto& app = ctx.app;
    auto& model = ctx.model;

    rep.section ("Mixer: subir o volume aparece no fader e no medidor (leva 46)"_t);

    app.run ("project.new");
    app.run ("transport.setSongMode", args ({ { "on", true } }));
    const auto toneFile = ctx.work.getChildFile ("tom-medidor.wav");
    const auto added = writeTone (toneFile, 4.0)
                           ? app.run ("playlist.addItem", args ({ { "path", toneFile.getFullPathName() }, { "track", 1 }, { "start", 0 },
                                                                  { "length", 2 }, { "unit", "bars" } }))
                           : CommandResult::fail ("sem o WAV");
    const auto* ch = model.get().findChannel (added.value["ref"].toString());
    const auto mx = ch != nullptr ? ch->output : juce::String();

    if (! added.ok || mx.isEmpty())
    {
        rep.check (false, "um tom de 440 Hz na playlist, na trilha do mixer dele"_t);
        return;
    }

    //--------------------------------------------------------------------------
    // (b) o medidor fica depois do volume, na trilha e no master, e o som ali sobe os 6 dB do fader. O render offline
    // não alimenta o LevelMeasurer (a leitura volta vazia), então a prova é a ordem da cadeia mais o pico do WAV.
    auto renderPeak = [&] (float db)
    {
        app.run ("mixer.setVolume", args ({ { "track", mx }, { "db", db } }));
        juce::MessageManager::getInstance()->runDispatchLoopUntil (200);   // o clipe novo carrega
        Projector::readCompressedClipsDirectly (app.getEdit());
        const auto wav = ctx.work.getChildFile ("medidor.wav");
        return renderEdit (app.getEdit(), 1.5, wav) ? peakDb (readWav (wav)) : -200.0f;
    };

    const float low = renderPeak (-12.0f), high = renderPeak (-6.0f);
    bool trackAfter = false;

    if (auto* vol = app.getProjector().volumeFor (mx))
        if (auto* t = dynamic_cast<te::AudioTrack*> (vol->getOwnerTrack()))
            trackAfter = t->getLevelMeterPlugin() == app.getProjector().meterFor (mx)
                         && t->pluginList.indexOf (t->getLevelMeterPlugin()) > t->pluginList.indexOf (vol);

    auto& masterList = app.getEdit().getMasterPluginList();
    const bool masterAfter = masterList.indexOf (app.getProjector().meterFor (masterTrackId))
                             > masterList.indexOf (app.getProjector().volumeFor (masterTrackId));
    rep.check (trackAfter && masterAfter && low > -60.0f && std::abs (high - low - 6.0f) < 0.5f,
               "o medidor da trilha e o do master vêm depois do volume ("_t + (trackAfter ? "trilha sim" : "trilha não"_t)
                   + (masterAfter ? ", master sim" : ", master não"_t) + "); com um tom tocando, o fader de -12 para -6 dB sobe o som que eles medem "
                   + juce::String (high - low, 2) + " dB (" + juce::String (low, 1) + " → " + juce::String (high, 1) + " dBFS)");

    //--------------------------------------------------------------------------
    // (a) o fader desenhado: a posição do valor do fader contra a posição do dB que vale
    juce::Component host;
    host.setSize (1400, 720);
    MixerView view (app);
    host.addAndMakeVisible (view);
    view.setBounds (host.getLocalBounds());
    view.refresh (model.get());

    auto* strip = findStrip (view, mx);
    juce::Slider* fader = nullptr;

    if (strip != nullptr)
        for (auto* c : strip->getChildren())
            if (auto* s = dynamic_cast<juce::Slider*> (c); s != nullptr && s->getSliderStyle() == juce::Slider::LinearVertical)
                fader = s;

    if (fader == nullptr || fader->getHeight() < 100)
    {
        rep.check (false, "o mixer mostra a faixa da trilha com o fader"_t);
        return;
    }

    auto modelDb = [&] { const auto* m = model.get().findMixer (mx); return m != nullptr ? m->volumeDb : -200.0f; };
    juce::StringArray report;
    bool allOk = true;

    // o caminho mexe; a tela se refaz como no app (refresh do mixer e um quadro); a capa tem de estar onde o dB está
    auto expect = [&] (const juce::String& path, double db)
    {
        view.refresh (model.get());
        view.tick();
        const double drawn = fader->getPositionOfValue (fader->getValue()), wanted = fader->getPositionOfValue (db);
        const bool ok = std::abs (drawn - wanted) < 1.0;
        allOk = allOk && ok;
        report.add (path + " " + juce::String (db, 1) + " dB" + (ok ? "" : " (a capa ficou " + juce::String (wanted - drawn, 0) + " px fora)"));
    };

    const auto thumb = juce::Point<float> (fader->getWidth() * 0.5f, (float) fader->getPositionOfValue (fader->getValue()));
    fader->mouseDown (mouseAt (*fader, thumb, thumb));
    fader->mouseDrag (mouseAt (*fader, thumb.translated (0.0f, -40.0f), thumb));
    fader->mouseUp (mouseAt (*fader, thumb.translated (0.0f, -40.0f), thumb));
    const float dragged = modelDb();
    allOk = allOk && dragged > -5.9f;
    expect ("arrastar:", dragged);

    juce::MouseWheelDetails wheel { 0.0f, 0.25f, false, false, false };
    fader->mouseWheelMove (mouseAt (*fader, thumb, thumb, false), wheel);   // o Slider ignora a roda com botão apertado
    const float rolled = modelDb();
    allOk = allOk && std::abs (rolled - dragged) > 0.1f;
    expect ("rolar:", rolled);

    app.run ("mixer.setVolume", args ({ { "track", mx }, { "db", 3.0 } }));
    expect ("comando (digitar):", 3.0);

    app.run ("edit.undo");
    expect ("desfazer:", modelDb());

    // a curva de volume tocando: -30 dB no começo, 0 dB no compasso 2; a agulha no compasso 1 ouve o meio do caminho
    const auto lane = app.run ("automation.addLane", args ({ { "target", args ({ { "kind", "mixer" }, { "track", mx }, { "param", "volume" } }) } }))
                          .value["lane"].toString();
    auto point = [] (double bar, double v) { return args ({ { "t", bar }, { "value", v } }); };
    app.run ("automation.setPoints", args ({ { "lane", lane }, { "unit", "bars" }, { "points", juce::Array<juce::var> { point (0, -30), point (2, 0) } } }));
    app.getEdit().getTransport().setPosition (te::TimePosition::fromSeconds (ticksToSeconds (ticksPerBar4, 140.0)));
    const automation::Range range { -100.0f, 6.0f, automation::Range::Scale::fader };
    const auto* l = model.get().findLane (lane);
    const double heard = l != nullptr ? automation::valueAt (automation::pointsOf (*l), range, ticksPerBar4, 0.0f) : 0.0;
    allOk = allOk && l != nullptr && std::abs (heard - modelDb()) > 3.0;
    expect ("curva de automação:"_t, heard);
    app.getEdit().getTransport().setPosition (te::TimePosition());

    rep.check (allOk, "a capa do fader fica no dB que vale por todos os caminhos: "_t + report.joinIntoString ("; "));
}

} // namespace whynot::selftest
