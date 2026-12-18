#include "WhynotFx.h"

#include "../automation/AutomationTarget.h"

#include "../audio/BlockSlices.h"

namespace whynot
{

namespace
{
    struct FxType : te::PluginManager::BuiltInType
    {
        explicit FxType (const juce::String& t) : BuiltInType (WhynotFxPlugin::pluginTypeFor (t)), fx (t) {}

        te::Plugin::Ptr create (te::PluginCreationInfo info) override   { return new WhynotFxPlugin (info, fx); }

        const juce::String fx;
    };

    std::unique_ptr<dsp::Processor> makeProcessor (const juce::String& fxType)
    {
        auto p = dsp::createProcessor (fxType.toStdString());
        jassert (p != nullptr);   // tipo registrado sem processador: erro de programação
        return p != nullptr ? std::move (p) : dsp::createProcessor ("meter");
    }
}

WhynotFxPlugin::WhynotFxPlugin (te::PluginCreationInfo info, const juce::String& type)
    : te::Plugin (info), fxType (type), pluginType (pluginTypeFor (type)), host (makeProcessor (type))
{
    formulaProc = dynamic_cast<dsp::FormulaControllerProcessor*> (&host.processor());

    // Automação (3.5): só os parâmetros visíveis; os escondidos (o BPM do delay) o app manda.
    const auto& fx = host.info();

    for (int i = 0; i < (int) fx.params.size() && i < maxAutomated; ++i)
    {
        const auto& param = fx.params[(size_t) i];
        modelValues[(size_t) i].store (param.def, std::memory_order_relaxed);

        if (param.hidden)
            continue;

        automation::Range range;
        range.min = param.min;
        range.max = param.max;
        range.scale = param.logScale && param.min > 0.0f ? automation::Range::Scale::log : automation::Range::Scale::linear;
        range.stepped = param.kind != dsp::ParamKind::continuous;

        te::AutomatableParameter::Ptr ap (new te::AutomatableParameter (param.id, juce::String::fromUTF8 (param.name), *this, { 0.0f, 1.0f }));
        ap->valueToStringFunction = [range, unit = juce::String::fromUTF8 (param.unit)] (float n)
        {
            return juce::String (range.fromNormalised (n), 2) + (unit.isNotEmpty() ? " " + unit : juce::String());
        };
        addAutomatableParameter (ap);
        autoParams.push_back ({ i, ap, range });
    }
}

WhynotFxPlugin::~WhynotFxPlugin()
{
    stopTimer();
    notifyListenersOfDeletion();
}

void WhynotFxPlugin::registerAll (te::Engine& engine)
{
    for (auto* e : dsp::allEffects())
        engine.getPluginManager().registerBuiltInType (std::make_unique<FxType> (e->type));
}

juce::String WhynotFxPlugin::getName() const
{
    return juce::String::fromUTF8 (host.info().name);
}

juce::String WhynotFxPlugin::getShortName (int)
{
    return juce::String::fromUTF8 (host.info().shortName);
}

double WhynotFxPlugin::getLatencySeconds()
{
    const double rate = preparedRate > 0.0 ? preparedRate : (sampleRate > 0.0 ? sampleRate : 48000.0);
    return host.isPrepared() ? host.latencySamples() / rate : 0.0;
}

void WhynotFxPlugin::getChannelNames (juce::StringArray* ins, juce::StringArray* outs)
{
    te::Plugin::getChannelNames (ins, outs);

    if (ins != nullptr && host.info().sidechain)
    {
        ins->add ("Sidechain L");
        ins->add ("Sidechain R");
    }
}

void WhynotFxPlugin::initialise (const te::PluginInitialisationInfo& info)
{
    // O Tracktion só chama initialise() sem nenhum grafo usando o plugin (e afirma isso),
    // então dá para alocar aqui. Mesma taxa e bloco: mantém o estado (caudas não cortam).
    if (info.sampleRate != preparedRate || info.blockSizeSamples > preparedBlock || ! host.isPrepared())
    {
        preparedRate = info.sampleRate;
        preparedBlock = juce::jmax (info.blockSizeSamples, 512);
        host.prepare (preparedRate, preparedBlock);
        monoScratch.setSize (1, preparedBlock);
    }

    setTempoMap (edit.tempoSequence);   // (28/12) o efeito novo já entra no mapa de tempo
}

void WhynotFxPlugin::applyInsert (const Insert& ins, double projectBpm)
{
    const auto& info = host.info();

    for (int i = 0; i < (int) info.params.size(); ++i)
    {
        const auto& param = info.params[(size_t) i];
        float value = param.def;

        if (std::string_view (param.id) == "bpm")
        {
            if (tempoHash != 0)
                continue;   // (28/12) com o mapa de tempo, quem dá o andamento é a thread de áudio, trecho a trecho

            value = (float) projectBpm;
        }
        else if (auto it = ins.params.find (param.id); it != ins.params.end())
            value = it->second;

        if (i < maxAutomated)
            modelValues[(size_t) i].store (param.clamp (value), std::memory_order_relaxed);

        // com curva de automação ou controlador de pico, quem manda é ele; este valor volta quando ele sair
        if (isAutomated (i) || isModulated (i))
            continue;

        if (host.getParam (i) != param.clamp (value))
            host.setParam (i, value);
    }

    host.setBypassed (ins.bypass);

    if (formulaProc != nullptr)
        setFormula (ins.formula);
}

void WhynotFxPlugin::setFormula (const juce::String& text)
{
    if (formulaSent && text == formulaText)
        return;

    formulaSent = true;
    formulaText = text;
    auto program = std::make_unique<dsp::formula::Program>();
    const auto source = text.trim().isEmpty() ? std::string (dsp::FormulaControllerProcessor::defaultFormula) : text.toStdString();

    if (! dsp::formula::compile (source, *program).empty())
        dsp::formula::compile (dsp::FormulaControllerProcessor::defaultFormula, *program);

    formulaPending = std::move (program);   // o mais novo vence
    timerCallback();

    if (formulaPending != nullptr && ! isTimerRunning())
        startTimer (100);
}

void WhynotFxPlugin::applyToBuffer (const te::PluginRenderContext& fc)
{
    if (fc.destBuffer == nullptr)
        return;

    juce::ScopedNoDenormals noDenormals;

    auto& buffer = *fc.destBuffer;
    const int start = fc.bufferStartSample;
    const int num = fc.bufferNumSamples;
    const int channels = buffer.getNumChannels();

    if (num <= 0 || channels == 0)
        return;

    applyAutomation();
    applyModulation();

    if (formulaProc != nullptr)
        formulaProc->setProgram (formulaSlot.current());

    // o Picote anda na grade da música; (28/12) pelo mapa de tempo, no andamento de cada trecho da curva
    if (const auto* tempo = tempoSlot.current(); tempo != nullptr)
        host.setTransportBeats (tempo->toBeats (fc.editTime.getStart()).inBeats(), tempo->getBpmAt (fc.editTime.getStart()), fc.isPlaying);
    else
        host.setTransport (fc.editTime.getStart().inSeconds(), fc.isPlaying);

    if (channels == 1)
    {
        // Trilha mono: processa como estéreo com uma cópia e devolve o canal esquerdo. O Tracktion pode mandar um
        // bloco maior que o do initialise(): em pedaços do tamanho do rascunho (sem alocar), no lugar de sair sem
        // processar, o que deixava o som seco e sem o atraso que o PDC já compensou. O bloco que cabe é um pedaço só.
        if (monoScratch.getNumChannels() == 0)
            return;   // ainda sem initialise(): o host também não está preparado

        float* left = buffer.getWritePointer (0, start);
        float* right = monoScratch.getWritePointer (0);

        audio::forEachSlice (num, monoScratch.getNumSamples(), [this, left, right] (int offset, int n)
        {
            std::copy (left + offset, left + offset + n, right);
            host.process (left + offset, right, n);
        });

        return;
    }

    const float* sideLeft = channels > 2 ? buffer.getReadPointer (2, start) : nullptr;
    const float* sideRight = channels > 3 ? buffer.getReadPointer (3, start) : sideLeft;

    host.process (buffer.getWritePointer (0, start), buffer.getWritePointer (1, start), num, sideLeft, sideRight);

    // Os canais de sidechain não seguem adiante.
    for (int c = 2; c < channels; ++c)
        buffer.clear (c, start, num);
}

bool WhynotFxPlugin::isAutomated (int index) const noexcept
{
    for (auto& ap : autoParams)
        if (ap.index == index)
            return ap.param->isAutomationActive();

    return false;
}

void WhynotFxPlugin::applyAutomation() noexcept
{
    // Thread de áudio. O Tracktion já pôs na curva o valor deste trecho (updateParameterStreams).
    const auto& fx = host.info();

    for (auto& ap : autoParams)
    {
        const bool active = ap.param->isAutomationActive();
        const auto i = (size_t) ap.index;

        if (active)
            host.setParam (ap.index, fx.params[i].clamp (ap.range.fromNormalised (ap.param->getCurrentValue())));
        else if (wasAutomated[i])
            host.setParam (ap.index, modelValues[i].load (std::memory_order_relaxed));   // a curva saiu: volta o valor do Insert

        wasAutomated[i] = active;
    }
}

void WhynotFxPlugin::setModulations (const std::vector<Modulation>& list)
{
    // O Projector chama a cada sync, quase sempre com a mesma lista (vazia): só publica o que mudou.
    if (list == modPublished)
        return;

    modPublished = list;
    const auto& fx = host.info();
    auto state = std::make_unique<ModState>();

    for (auto& m : list)
    {
        auto* src = dynamic_cast<WhynotFxPlugin*> (m.source.get());

        if (state->count >= maxModulations || src == nullptr || src == this || ! juce::isPositiveAndBelow (m.index, juce::jmin ((int) fx.params.size(), maxAutomated)))
            continue;

        state->links[(size_t) state->count++] = { src, m.index, m.min, m.max };
        state->keep.push_back (m.source);
    }

    modPending = std::move (state);   // o mais novo vence: um pendente mais velho é apagado aqui
    timerCallback();

    if (modPending != nullptr && ! isTimerRunning())
        startTimer (100);   // áudio parado: o Timer tenta de novo
}

void WhynotFxPlugin::setTempoMap (const te::TempoSequence& sequence)
{
    if (host.tempoParam() < 0)
        return;   // efeito sem grade

    (void) sequence.getBpmAt (te::TimePosition());   // as consultas refazem o mapa pendente; o getInternalSequence não
    const auto& tempo = sequence.getInternalSequence();

    if (tempo.hash() == tempoHash)
        return;   // o mesmo mapa

    tempoHash = tempo.hash();
    tempoPending = std::make_unique<const te::tempo::Sequence> (tempo);
    timerCallback();

    if (tempoPending != nullptr && ! isTimerRunning())
        startTimer (100);
}

void WhynotFxPlugin::timerCallback()
{
    modSlot.collectGarbage();
    formulaSlot.collectGarbage();
    tempoSlot.collectGarbage();

    if (tempoPending != nullptr)
        tempoSlot.publish (tempoPending);

    if (modPending != nullptr)
        modSlot.publish (modPending);   // esvazia modPending quando entrega

    if (formulaPending != nullptr)
        formulaSlot.publish (formulaPending);

    if (modPending == nullptr && formulaPending == nullptr && tempoPending == nullptr)
        stopTimer();
}

bool WhynotFxPlugin::isModulated (int index) const noexcept
{
    // thread de mensagem: a lista pedida manda, mesmo que o áudio ainda não a tenha pegado
    const int params = juce::jmin ((int) host.info().params.size(), maxAutomated);
    int n = 0;

    for (auto& m : modPublished)
        if (dynamic_cast<WhynotFxPlugin*> (m.source.get()) != nullptr && m.source.get() != this && juce::isPositiveAndBelow (m.index, params)
            && n++ < maxModulations && m.index == index)
            return true;

    return false;
}

void WhynotFxPlugin::applyModulation() noexcept
{
    // Thread de áudio, depois da automação: a curva ganha do controlador (o parâmetro com curva fica com ela).
    const auto& fx = host.info();
    std::array<bool, maxAutomated> now {};
    const auto* state = modSlot.current();
    const int n = state != nullptr ? state->count : 0;

    for (int i = 0; i < n; ++i)
    {
        const auto& link = state->links[(size_t) i];
        auto* src = link.source;
        const int index = link.index;

        if (src == nullptr || ! juce::isPositiveAndBelow (index, juce::jmin ((int) fx.params.size(), maxAutomated)) || isAutomated (index))
            continue;

        // controlador em bypass: envelope 0 (o parâmetro fica no começo da faixa, como sem som)
        const float env = src->host.isBypassed() ? 0.0f : juce::jlimit (0.0f, 1.0f, src->host.processor().meter (0));
        const float lo = link.min, hi = link.max;
        const auto& param = fx.params[(size_t) index];
        host.setParam (index, param.clamp (automation::rangeOf (param).fromNormalised (lo + (hi - lo) * env)));
        now[(size_t) index] = true;
    }

    for (size_t i = 0; i < now.size(); ++i)
    {
        if (wasModulated[i] && ! now[i] && ! isAutomated ((int) i))
            host.setParam ((int) i, modelValues[i].load (std::memory_order_relaxed));   // a ligação saiu: volta o valor do Insert

        wasModulated[i] = now[i];
    }
}

} // namespace whynot
