#pragma once

#include <JuceHeader.h>

#include "../audio/RtObjectSlot.h"
#include "../automation/AutomationMath.h"
#include "../dsp/Color.h"
#include "../dsp/FxCatalog.h"
#include "../dsp/FxHost.h"
#include "../model/Project.h"

#include <array>

namespace whynot
{

namespace te = tracktion;

/** Os efeitos nativos da WHYNOT (EQ, compressor, saturador...) como plugins internos do Tracktion.

    Uma classe só para todos: o tipo do Tracktion é "whynotFx." + o tipo do efeito ("whynotFx.eq").
    O processamento fica em dsp::FxHost (sem JUCE, testado à parte); aqui só ligamos os buffers.

    - Thread de mensagem: setValues(), setBypassed() (atomics), leitura dos medidores.
    - initialise(): o Tracktion chama na thread de mensagem, sem nenhum grafo usando o plugin.
    - applyToBuffer(): thread de áudio.

    Com sidechain ligado, o Tracktion entrega 4 canais: 0-1 o sinal, 2-3 o disparo.

    Automação (3.5): cada parâmetro visível vira um te::AutomatableParameter de 0 a 1 (a posição do
    knob, logarítmica nas frequências), com o id do parâmetro do efeito. Com a curva ativa, o
    applyToBuffer manda o valor dela ao efeito; quando a curva sai, volta o valor do Insert (o modelo
    é a fonte da verdade: o estado guardado no parâmetro do Tracktion nunca passa por cima dele). */
class WhynotFxPlugin : public te::Plugin,
                       private juce::Timer
{
public:
    static constexpr const char* typePrefix = "whynotFx.";

    WhynotFxPlugin (te::PluginCreationInfo, const juce::String& fxType);
    ~WhynotFxPlugin() override;

    /** Registra todos os tipos de efeito no motor (uma vez, ao abrir o app). */
    static void registerAll (te::Engine&);

    static juce::String pluginTypeFor (const juce::String& fxType)   { return typePrefix + fxType; }

    const juce::String& getFxType() const noexcept   { return fxType; }
    const dsp::FxInfo& getInfo() const noexcept      { return host.info(); }
    dsp::FxHost& getHost() noexcept                  { return host; }

    /** Aplica os valores do modelo (os ausentes voltam ao padrão) e o bypass. */
    void applyInsert (const Insert&, double projectBpm);

    /** Em que trilha e slot do modelo este plugin está (o editor manda os comandos por aqui). */
    void setOwner (const juce::String& mixerId, const juce::String& insertId)   { ownerTrack = mixerId; ownerInsert = insertId; }
    const juce::String& getOwnerTrack() const noexcept    { return ownerTrack; }
    const juce::String& getOwnerInsert() const noexcept   { return ownerInsert; }

    juce::String getName() const override;
    juce::String getPluginType() override                { return pluginType; }
    juce::String getVendor() override                    { return "WHYNOT LAB"; }
    juce::String getShortName (int) override;
    juce::String getSelectableDescription() override     { return getName(); }

    bool takesAudioInput() override                      { return true; }
    bool producesAudioWhenNoAudioInput() override        { return host.tailSeconds() > 0.0; }
    bool noTail() override                               { return host.tailSeconds() <= 0.0; }
    double getTailLength() const override                { return host.tailSeconds(); }
    double getLatencySeconds() override;
    int getNumOutputChannelsGivenInputs (int) override   { return 2; }
    BusLayout getBusses() const override                 { return BusLayout::singleStereoInOut(); }
    void getChannelNames (juce::StringArray* ins, juce::StringArray* outs) override;
    bool canBeAddedToClip() override                     { return false; }
    bool canBeAddedToRack() override                     { return false; }

    void initialise (const te::PluginInitialisationInfo&) override;
    void deinitialise() override                         {}
    void applyToBuffer (const te::PluginRenderContext&) override;

    /** Automação (3.5): o parâmetro (pela posição no FxInfo) está seguindo uma curva agora? */
    bool isAutomated (int paramIndex) const noexcept;

    /** Controlador de pico (12/12): um parâmetro deste efeito que segue o envelope de outro (o medidor 0 de um "peak"). */
    struct Modulation
    {
        te::Plugin::Ptr source;   // um WhynotFxPlugin do tipo "peak" na mesma trilha
        int index = 0;            // parâmetro deste efeito, no FxInfo
        float min = 0.0f, max = 1.0f;   // posição do knob com o envelope em 0 e em 1

        bool operator== (const Modulation& o) const noexcept { return source == o.source && index == o.index && min == o.min && max == o.max; }
    };

    /** Thread de mensagem (o Projector, a cada sync): troca a lista inteira. */
    void setModulations (const std::vector<Modulation>&);

    /** (28/12) Thread de mensagem: o mapa de tempo do Edit (a curva de andamento). Os efeitos presos à grade (Picote,
        gate, LFO, delay em notas) andam por ele, no andamento de cada trecho, em vez do BPM fixo do projeto. */
    void setTempoMap (const te::TempoSequence&);
    bool isModulated (int paramIndex) const noexcept;

private:
    static constexpr int maxAutomated = 64;   // o mesmo teto de parâmetros do FxHost

    struct AutoParam
    {
        int index = 0;                         // no FxInfo
        te::AutomatableParameter::Ptr param;
        automation::Range range;
    };

    void applyAutomation() noexcept;
    void applyModulation() noexcept;

    void timerCallback() override;

    // Controlador de pico: a lista inteira vai para a thread de áudio de uma vez, pelo RtObjectSlot (20/12). As fontes
    // ficam vivas pelas referências da própria lista, e a lista velha só é apagada (na thread de mensagem) depois que a
    // thread de áudio pegou a nova: nunca no meio de um bloco que ainda lê a fonte velha.
    static constexpr int maxModulations = 8;
    struct ModState
    {
        struct Link
        {
            WhynotFxPlugin* source = nullptr;
            int index = -1;
            float min = 0.0f, max = 1.0f;
        };
        std::array<Link, maxModulations> links {};
        int count = 0;
        std::vector<te::Plugin::Ptr> keep;   // segura as fontes; só é solto na thread de mensagem
    };
    audio::RtObjectSlot<ModState> modSlot;

    audio::RtObjectSlot<te::tempo::Sequence> tempoSlot;           // (28/12) o mapa de tempo, pela mesma fila
    std::unique_ptr<const te::tempo::Sequence> tempoPending;      // só a thread de mensagem
    size_t tempoHash = 0;                                         // só a thread de mensagem: o último mapa pedido

    // Controlador de fórmula (20/12): o programa compilado chega à thread de áudio pela mesma fila; o texto que não
    // compila (um .wnl editado à mão) fica na fórmula padrão.
    void setFormula (const juce::String&);
    dsp::FormulaControllerProcessor* formulaProc = nullptr;   // não nulo só no tipo "formula"
    audio::RtObjectSlot<dsp::formula::Program> formulaSlot;
    std::unique_ptr<const dsp::formula::Program> formulaPending;   // só a thread de mensagem
    juce::String formulaText;                                      // só a thread de mensagem
    bool formulaSent = false;
    std::unique_ptr<const ModState> modPending;   // só a thread de mensagem: o mais novo que ainda não entrou
    std::vector<Modulation> modPublished;          // só a thread de mensagem: a última lista pedida (para não repetir)
    std::array<bool, maxAutomated> wasModulated {};   // só a thread de áudio

    const juce::String fxType, pluginType;
    juce::String ownerTrack, ownerInsert;
    dsp::FxHost host;
    std::vector<AutoParam> autoParams;                          // montado no construtor; depois só lido
    std::array<std::atomic<float>, maxAutomated> modelValues;   // o valor do Insert de cada parâmetro
    std::array<bool, maxAutomated> wasAutomated {};             // só a thread de áudio
    double preparedRate = 0.0;
    int preparedBlock = 0;
    juce::AudioBuffer<float> monoScratch;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (WhynotFxPlugin)
};

} // namespace whynot
