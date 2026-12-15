#pragma once

#include <JuceHeader.h>

#include "../model/ProjectModel.h"

#include <functional>
#include <optional>

namespace whynot
{

class AppController;

/** Editor de eventos (20/12; docs/fl-x-whynot-2026-12.md, seção 3, Event editor): os pontos de uma curva de automação
    numa tabela, para digitar o número exato. Posição em compasso.tempo.tick (de 1), valor na unidade do parâmetro e a
    curva do trecho (-1 a 1). Duplo clique edita; Delete apaga as linhas escolhidas; "Novo ponto" põe um tempo depois do
    último. Tudo passa por automation.setPoints: Ctrl+Z, salvar e a IA veem o mesmo. Abre pelo botão direito no nome da
    curva (AutomationLanes::makeEventList). */
class EventList : public juce::Component,
                  private juce::TableListBoxModel,
                  private ProjectModel::Listener
{
public:
    struct Format
    {
        std::function<juce::String (float)> value;                          // posição do knob -> texto
        std::function<std::optional<float> (const juce::String&)> parse;    // texto -> posição do knob (nullopt = não entendi)
    };

    enum Column { position = 1, value, tension };

    EventList (AppController&, const juce::String& laneId, Format);
    ~EventList() override;

    /** O texto de uma célula (o mesmo que a tabela mostra). */
    juce::String cellText (int row, int column) const;
    /** Grava o texto digitado numa célula. Devolve false (e diz o porquê em getStatus) se não deu para ler. */
    bool setCell (int row, int column, const juce::String& text);
    bool addPoint();
    bool removeRows (const juce::SparseSet<int>&);
    int getNumRows() override;
    const juce::String& getStatus() const noexcept   { return status; }

    /** compasso.tempo.tick, de 1 (o tick fica de fora quando é 0). */
    static juce::String positionText (int ticks, int barTicks, int beatTicks);
    /** "3", "3.2", "3.2.240" (ou com ":"); nullopt se não for isso. */
    static std::optional<int> parsePosition (const juce::String&, int barTicks, int beatTicks);

    void resized() override;
    bool keyPressed (const juce::KeyPress&) override;

private:
    void paintRowBackground (juce::Graphics&, int row, int w, int h, bool selected) override;
    void paintCell (juce::Graphics&, int, int, int, int, bool) override {}
    juce::Component* refreshComponentForCell (int row, int column, bool selected, juce::Component* existing) override;
    void deleteKeyPressed (int lastRowSelected) override;
    void projectChanged (const ProjectModel&) override;
    bool commit (std::vector<juce::var> points);
    std::vector<juce::var> currentPoints() const;
    int beatTicks() const;   // o tempo do compasso (o denominador: 1/8 = meio tempo de 1/4)
    int barTicks() const;

    AppController& app;
    const juce::String laneId;
    const Format format;
    juce::TableListBox table { {}, this };
    juce::TextButton addButton { "Novo ponto" }, removeButton { "Apagar" };
    juce::Label statusLabel;
    juce::String status;
};

} // namespace whynot
