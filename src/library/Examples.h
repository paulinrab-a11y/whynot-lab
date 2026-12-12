#pragma once

// Projetos de exemplo (12/12, a primeira hora no app): um beat de trap e um de funk que já tocam, montados a partir do
// template de fábrica do gênero e do WHYNOT Ideias com uma semente fixa. Nenhum arquivo novo, nenhum sample de fora.

#include <JuceHeader.h>

namespace whynot
{

class CommandRegistry;
class ProjectModel;

namespace examples
{

struct Example
{
    const char* id;          // trap, funk
    const char* title;       // no menu
    const char* templateName;
    const char* genre;       // do WHYNOT Ideias
    int seed;                // a ideia: a mesma semente dá sempre o mesmo beat
};

const std::vector<Example>& all();

/** Troca o projeto aberto pelo exemplo (o mesmo caminho do novo projeto: confirmar antes é da tela). Cada parte é um
    comando do app; o primeiro que falhar volta como erro. */
juce::Result open (CommandRegistry&, const ProjectModel&, const juce::String& id);

} // namespace examples
} // namespace whynot
