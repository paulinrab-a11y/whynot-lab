#include "EventList.h"
#include "Theme.h"
#include "../app/AppController.h"
#include "../common/Text.h"

namespace whynot
{

namespace
{
    juce::var pointVar (int t, float v, float tension)
    {
        auto* o = new juce::DynamicObject();
        o->setProperty ("t", t);
        o->setProperty ("v", v);
        o->setProperty ("tension", tension);
        return juce::var (o);
    }

    juce::var argsOf (std::initializer_list<std::pair<const char*, juce::var>> items)
    {
        auto* o = new juce::DynamicObject();

        for (auto& [k, v] : items)
            o->setProperty (k, v);

        return juce::var (o);
    }
}

EventList::EventList (AppController& a, const juce::String& lane, Format f)
    : app (a), laneId (lane), format (std::move (f))
{
    auto& header = table.getHeader();
    header.addColumn ("Posição"_t, position, 110, 80, 200, juce::TableHeaderComponent::notSortable);
    header.addColumn ("Valor"_t, value, 120, 80, 240, juce::TableHeaderComponent::notSortable);
    header.addColumn ("Curva"_t, tension, 70, 50, 120, juce::TableHeaderComponent::notSortable);
    table.setMultipleSelectionEnabled (true);
    table.setRowHeight (24);
    table.setTooltip ("Duplo clique edita. Posição em compasso.tempo.tick (3.2 = compasso 3, tempo 2); valor na unidade do parâmetro; "_t
                      "curva de -1 a 1 (0 = reta). Delete apaga as linhas escolhidas."_t);
    addAndMakeVisible (table);

    addButton.setTooltip ("Um ponto um tempo depois do último, com o mesmo valor"_t);
    addButton.onClick = [this] { addPoint(); };
    removeButton.onClick = [this] { removeRows (table.getSelectedRows()); };
    addAndMakeVisible (addButton);
    addAndMakeVisible (removeButton);

    statusLabel.setColour (juce::Label::textColourId, theme::colour::textDim);
    addAndMakeVisible (statusLabel);

    app.getModel().addListener (this);
    table.updateContent();
    setSize (360, 380);
}

EventList::~EventList()
{
    app.getModel().removeListener (this);
}

int EventList::beatTicks() const
{
    return juce::jmax (1, 16 / juce::jmax (1, app.getModel().get().timeSigDen)) * ticksPerStep;   // como na AutomationLanes
}

int EventList::barTicks() const
{
    return beatTicks() * juce::jmax (1, app.getModel().get().timeSigNum);
}

juce::String EventList::positionText (int ticks, int bar, int beat)
{
    bar = juce::jmax (1, bar);
    beat = juce::jmax (1, beat);
    const int inBar = ticks % bar;
    auto text = juce::String (ticks / bar + 1) + "." + juce::String (inBar / beat + 1);
    return inBar % beat != 0 ? text + "." + juce::String (inBar % beat) : text;
}

std::optional<int> EventList::parsePosition (const juce::String& text, int bar, int beatLength)
{
    auto parts = juce::StringArray::fromTokens (text.trim().replaceCharacter (':', '.'), ".", {});
    parts.removeEmptyStrings();

    if (parts.isEmpty() || parts.size() > 3)
        return std::nullopt;

    for (auto& p : parts)
        if (! p.containsOnly ("0123456789"))
            return std::nullopt;

    const int b = parts[0].getIntValue(), beat = parts.size() > 1 ? parts[1].getIntValue() : 1, tick = parts.size() > 2 ? parts[2].getIntValue() : 0;
    beatLength = juce::jmax (1, beatLength);
    const int beats = juce::jmax (1, bar / beatLength);

    if (b < 1 || b > 10000 || beat < 1 || beat > beats || tick >= beatLength)
        return std::nullopt;

    return (b - 1) * bar + (beat - 1) * beatLength + tick;
}

int EventList::getNumRows()
{
    const auto* lane = app.getModel().get().findLane (laneId);
    return lane != nullptr ? (int) lane->points.size() : 0;
}

juce::String EventList::cellText (int row, int column) const
{
    const auto* lane = app.getModel().get().findLane (laneId);

    if (lane == nullptr || ! juce::isPositiveAndBelow (row, (int) lane->points.size()))
        return {};

    const auto& pt = lane->points[(size_t) row];

    if (column == position)   return positionText (pt.t, barTicks(), beatTicks());
    if (column == value)      return format.value != nullptr ? format.value (pt.v) : juce::String (pt.v, 3);
    return juce::String (pt.tension, 2).replaceCharacter ('.', ',');
}

std::vector<juce::var> EventList::currentPoints() const
{
    std::vector<juce::var> out;

    if (const auto* lane = app.getModel().get().findLane (laneId))
        for (auto& pt : lane->points)
            out.push_back (pointVar (pt.t, pt.v, pt.tension));

    return out;
}

bool EventList::commit (std::vector<juce::var> points)
{
    juce::Array<juce::var> list;

    for (auto& p : points)
        list.add (p);

    const auto result = app.run ("automation.setPoints", argsOf ({ { "lane", laneId }, { "points", list } }));
    status = result.ok ? juce::String() : result.error;
    statusLabel.setText (status, juce::dontSendNotification);
    return result.ok;
}

bool EventList::setCell (int row, int column, const juce::String& text)
{
    auto points = currentPoints();

    if (! juce::isPositiveAndBelow (row, (int) points.size()))
        return false;

    auto& pt = points[(size_t) row];

    if (column == position)
    {
        const auto t = parsePosition (text, barTicks(), beatTicks());

        if (! t.has_value())
        {
            status = "Posição não entendida: use compasso.tempo.tick, como 3.2 ou 3.2.240."_t;
            statusLabel.setText (status, juce::dontSendNotification);
            return false;
        }

        pt.getDynamicObject()->setProperty ("t", *t);
    }
    else if (column == value)
    {
        const auto v = format.parse != nullptr ? format.parse (text) : std::nullopt;

        if (! v.has_value())
        {
            status = "Valor não entendido: digite um número na unidade do parâmetro."_t;
            statusLabel.setText (status, juce::dontSendNotification);
            return false;
        }

        pt.getDynamicObject()->setProperty ("v", juce::jlimit (0.0f, 1.0f, *v));
    }
    else
    {
        const auto clean = text.trim().replaceCharacter (',', '.');

        if (! clean.containsAnyOf ("0123456789") || ! clean.containsOnly ("0123456789.-+"))
        {
            status = "Curva: um número de -1 a 1 (0 = reta)."_t;
            statusLabel.setText (status, juce::dontSendNotification);
            return false;
        }

        pt.getDynamicObject()->setProperty ("tension", juce::jlimit (-1.0, 1.0, clean.getDoubleValue()));
    }

    return commit (std::move (points));
}

bool EventList::addPoint()
{
    auto points = currentPoints();
    int t = 0;
    float v = 0.5f;

    if (! points.empty())
    {
        t = (int) points.back()["t"] + beatTicks();
        v = (float) points.back()["v"];
    }

    points.push_back (pointVar (t, v, 0.0f));
    return commit (std::move (points));
}

bool EventList::removeRows (const juce::SparseSet<int>& rows)
{
    if (rows.isEmpty())
        return false;

    auto points = currentPoints();
    std::vector<juce::var> kept;

    for (int i = 0; i < (int) points.size(); ++i)
        if (! rows.contains (i))
            kept.push_back (points[(size_t) i]);

    return commit (std::move (kept));
}

void EventList::resized()
{
    auto r = getLocalBounds().reduced (8);
    auto bottom = r.removeFromBottom (28);
    addButton.setBounds (bottom.removeFromLeft (110));
    bottom.removeFromLeft (6);
    removeButton.setBounds (bottom.removeFromLeft (80));
    r.removeFromBottom (4);
    statusLabel.setBounds (r.removeFromBottom (20));
    table.setBounds (r);
}

bool EventList::keyPressed (const juce::KeyPress& key)
{
    if (key == juce::KeyPress::deleteKey || key == juce::KeyPress::backspaceKey)
        return removeRows (table.getSelectedRows()) || true;

    return false;
}

void EventList::deleteKeyPressed (int)
{
    removeRows (table.getSelectedRows());
}

void EventList::paintRowBackground (juce::Graphics& g, int, int, int, bool selected)
{
    g.fillAll (selected ? theme::colour::raisedHigh : theme::colour::panel);
}

juce::Component* EventList::refreshComponentForCell (int row, int column, bool, juce::Component* existing)
{
    auto* label = dynamic_cast<juce::Label*> (existing);

    if (label == nullptr)
    {
        delete existing;
        label = new juce::Label();
        label->setEditable (false, true, false);
        label->setColour (juce::Label::textColourId, theme::colour::text);
    }

    label->getProperties().set ("row", row);
    label->getProperties().set ("column", column);
    label->setText (cellText (row, column), juce::dontSendNotification);
    label->onTextChange = [this, label]
    {
        const int r = label->getProperties()["row"], c = label->getProperties()["column"];

        if (! setCell (r, c, label->getText()))
            label->setText (cellText (r, c), juce::dontSendNotification);
    };
    return label;
}

void EventList::projectChanged (const ProjectModel&)
{
    table.updateContent();
    table.repaint();
}

} // namespace whynot
