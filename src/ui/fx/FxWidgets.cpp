#include "FxWidgets.h"
#include "../Theme.h"
#include "../NoteNames.h"
#include "../../dsp/PitchDetect.h"
#include "../../dsp/Scope.h"

namespace whynot
{

namespace fxui
{
    juce::String utf8 (const char* s)   { return juce::String::fromUTF8 (s); }

    juce::String caps (const juce::String& text)
    {
        auto upper = text.toUpperCase();
        const auto lower = juce::String::fromUTF8 ("áàâãéêíóôõúüç"), high = juce::String::fromUTF8 ("ÁÀÂÃÉÊÍÓÔÕÚÜÇ");

        for (int i = 0; i < lower.length(); ++i)
            upper = upper.replaceCharacter (lower[i], high[i]);

        return upper;
    }

    namespace
    {
        juce::String number (double v, int decimals)
        {
            // String (x, 0) no JUCE quer dizer "todas as casas": zero casas é arredondar.
            return decimals <= 0 ? juce::String (juce::roundToInt (v))
                                 : juce::String (v, decimals).replaceCharacter ('.', ',');
        }
    }

    juce::String formatValue (const dsp::ParamInfo& p, float v)
    {
        const juce::String unit = utf8 (p.unit);

        if (p.kind == dsp::ParamKind::toggle)
            return v >= 0.5f ? "Ligado" : "Desligado";

        if (p.kind == dsp::ParamKind::choice)
        {
            const int i = juce::jlimit (0, (int) p.choices.size() - 1, (int) std::round (v));
            return p.choices.empty() ? juce::String ((int) v) : utf8 (p.choices[(size_t) i]);
        }

        // Parâmetros em que 0 quer dizer "desligado" (proteger graves, grave mono).
        if (p.min == 0.0f && unit == "Hz" && v < 1.0f)
            return "Desligado";

        // Abaixo de 10 Hz com duas casas: a taxa do LFO do synth (0,02 a 30 Hz) aparecia "0 Hz" em 0,15 Hz.
        if (unit == "Hz")
            return v >= 1000.0f ? number (v / 1000.0, v >= 10000.0f ? 1 : 2) + " kHz" : number (v, v < 10.0f ? 2 : 0) + " Hz";

        if (unit == "dB" || unit == "dBTP")
        {
            const bool bipolar = p.min < 0.0f && p.max > 0.0f && unit == "dB";
            return (bipolar && v > 0.05f ? "+" : "") + number (v, 1) + " " + unit;
        }

        // Abaixo de 1 ms com duas casas: o ataque do FET (0,02 a 0,8 ms) e o do gate (0,05 ms).
        if (unit == "ms")
            return v >= 1000.0f ? number (v / 1000.0, 2) + " s" : number (v, v < 1.0f ? 2 : v < 10.0f ? 1 : 0) + " ms";

        if (unit == "%")
            return (p.min < 0.0f && v > 0.5f ? "+" : "") + number (v, 0) + "%";

        if (unit == ":1")
            return number (v, v < 10.0f ? 1 : 0) + ":1";

        if (unit == "Q")
            return "Q " + number (v, v < 10.0f ? 2 : 1);

        if (unit == "s")
            return number (v, v < 10.0f ? 2 : 1) + " s";

        if (unit == "LUFS")
            return number (v, 1) + " LUFS";

        if (unit == "st")   // semitons, com sinal e duas casas: 0,50 st = 50 cents
            return (v > 0.005f ? "+" : "") + number (v, std::abs (v) < 10.0f ? 2 : 1) + " st";

        return number (v, 1) + (unit.isNotEmpty() ? " " + unit : juce::String());
    }

    juce::NormalisableRange<double> rangeFor (const dsp::ParamInfo& p)
    {
        if (p.kind != dsp::ParamKind::continuous)
            return { p.min, p.max, 1.0 };

        if (p.logScale && p.min > 0.0f)
        {
            const double lo = p.min, hi = p.max;
            return { lo, hi,
                     [] (double start, double end, double x) { return start * std::pow (end / start, x); },
                     [] (double start, double end, double v) { return std::log (v / start) / std::log (end / start); },
                     [] (double start, double end, double v) { return juce::jlimit (start, end, v); } };
        }

        return { p.min, p.max };
    }
}

//==============================================================================
ParamControl::ParamControl (const dsp::ParamInfo& p) : info (p)
{
    const auto help = fxui::utf8 (info.help);
    setTooltip (help.isNotEmpty() ? fxui::utf8 (info.name) + ": " + help : fxui::utf8 (info.name));

    switch (info.kind)
    {
        case dsp::ParamKind::continuous:
            knob.setNormalisableRange (fxui::rangeFor (info));
            knob.setDoubleClickReturnValue (true, info.def);
            knob.setRotaryParameters (juce::MathConstants<float>::pi * 1.25f, juce::MathConstants<float>::pi * 2.75f, true);
            knob.setTooltip (getTooltip() + " Duplo clique volta ao padrão."_t);
            knob.onDragStart = [this] { if (onGestureStart) onGestureStart(); };
            knob.onDragEnd = [this] { if (onGestureEnd) onGestureEnd(); };
            knob.onValueChange = [this] { changed ((float) knob.getValue()); };
            knob.onMenu = [this] { showMenu(); };
            knob.setWantsKeyboardFocus (false);
            addAndMakeVisible (knob);
            break;

        case dsp::ParamKind::toggle:
            toggle.setClickingTogglesState (false);
            toggle.setTooltip (getTooltip());
            toggle.onClick = [this] { changed (value >= 0.5f ? 0.0f : 1.0f); };
            toggle.setWantsKeyboardFocus (false);
            addAndMakeVisible (toggle);
            break;

        case dsp::ParamKind::choice:
            for (size_t i = 0; i < info.choices.size(); ++i)
                list.addItem (fxui::utf8 (info.choices[i]), (int) i + 1);

            theme::styleComboBox (list);
            list.setTooltip (getTooltip());
            list.onChange = [this] { if (list.getSelectedId() > 0) changed ((float) (list.getSelectedId() - 1)); };
            list.setWantsKeyboardFocus (false);
            addAndMakeVisible (list);
            break;
    }

    setValue (info.def);
}

void ParamControl::setValue (float v)
{
    value = v;

    switch (info.kind)
    {
        case dsp::ParamKind::continuous: knob.setValue (v, juce::dontSendNotification); break;
        case dsp::ParamKind::toggle:
            toggle.setToggleState (v >= 0.5f, juce::dontSendNotification);
            toggle.setButtonText (v >= 0.5f ? "Ligado" : "Desligado");
            break;
        case dsp::ParamKind::choice:     list.setSelectedId ((int) std::round (v) + 1, juce::dontSendNotification); break;
    }

    repaint();
}

void ParamControl::mouseDown (const juce::MouseEvent& e)
{
    if (e.mods.isPopupMenu())   // na legenda e no valor (o knob tem o próprio)
        showMenu();
}

void ParamControl::showMenu()
{
    if (onMenu)
    {
        onMenu();
        return;
    }

    juce::PopupMenu menu;
    menu.addSectionHeader (fxui::caps (fxui::utf8 (info.name)));
    menu.addItem (1, resetLabel(), value != info.def);
    juce::Component::SafePointer<ParamControl> safe (this);
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this), [safe] (int chosen)
    {
        if (safe != nullptr && chosen == 1)
            safe->resetToDefault();
    });
}

juce::String ParamControl::resetLabel() const
{
    return "Voltar ao padrão ("_t + fxui::formatValue (info, info.def) + ")";
}

void ParamControl::resetToDefault()
{
    if (onGestureStart)
        onGestureStart();

    setValue (info.def);
    value = info.def + 1.0f;   // força o aviso, mesmo numa lista ou num botão
    changed (info.def);

    if (onGestureEnd)
        onGestureEnd();
}

void ParamControl::setAccent (bool on)
{
    if ((bool) knob.getProperties()["accent"] != on)
    {
        knob.getProperties().set ("accent", on);
        knob.repaint();
    }
}

void ParamControl::changed (float v)
{
    v = info.clamp (v);

    if (v == value && info.kind != dsp::ParamKind::continuous)
        return;

    value = v;

    if (info.kind == dsp::ParamKind::toggle)
        setValue (v);

    repaint();

    if (onChange)
        onChange (v);
}

void ParamControl::paint (juce::Graphics& g)
{
    using namespace theme;
    auto r = getLocalBounds();

    g.setColour (colour::textFaint);
    g.setFont (captionFont());
    g.drawFittedText (caption.isNotEmpty() ? caption : fxui::caps (fxui::utf8 (info.name)), r.removeFromTop (14),
                      juce::Justification::centred, 1, 0.7f);

    if (info.kind == dsp::ParamKind::continuous)
    {
        g.setColour (colour::text);
        g.setFont (numberFont (type::small));
        g.drawFittedText (fxui::formatValue (info, value), r.removeFromBottom (16), juce::Justification::centred, 1, 0.8f);
    }
}

void ParamControl::resized()
{
    auto r = getLocalBounds();
    r.removeFromTop (16);

    switch (info.kind)
    {
        case dsp::ParamKind::continuous:
            r.removeFromBottom (16);
            knob.setBounds (r.withSizeKeepingCentre (juce::jmin (r.getWidth(), r.getHeight()), juce::jmin (r.getWidth(), r.getHeight())));
            break;

        case dsp::ParamKind::toggle:
            toggle.setBounds (r.withSizeKeepingCentre (juce::jmin (r.getWidth() - 4, 76), 26));
            break;

        case dsp::ParamKind::choice:
            list.setBounds (r.withSizeKeepingCentre (r.getWidth() - 4, 28));
            break;
    }
}

//==============================================================================
void ReductionMeter::setReduction (float db, double dt)
{
    // (23/12) no relógio, não no número de quadros: o pico fica 1,5 s e desce a 15 dB/s a 30, 60 ou 144 Hz
    db = juce::jlimit (0.0f, range, db);
    const float shownPeak = peakHold;

    if (db >= peakHold)
    {
        peakHold = db;
        holdLeft = 1.5;
    }
    else if ((holdLeft -= dt) <= 0.0)
    {
        peakHold = juce::jmax (db, peakHold - (float) (15.0 * dt));
    }

    // repinta só se a barra ou a marca do pico andaram
    if (std::abs (db - current) > 0.05f || peakHold != shownPeak)
    {
        current = db;
        repaint();
    }
}

void ReductionMeter::paint (juce::Graphics& g)
{
    using namespace theme;
    auto r = getLocalBounds().toFloat().reduced (0.0f, 7.0f);   // espaço para os números das pontas
    auto bar = r.removeFromLeft (10.0f);

    g.setColour (colour::raised);
    g.fillRoundedRectangle (bar, 3.0f);

    const float h = bar.getHeight() * current / range;
    g.setColour (colour::signal);
    g.fillRoundedRectangle (bar.withHeight (h), 3.0f);

    const float hy = bar.getY() + bar.getHeight() * peakHold / range;
    g.fillRect (bar.getX(), hy - 1.0f, bar.getWidth(), 2.0f);

    g.setFont (numberFont (type::small));

    for (float db : { 0.0f, 6.0f, 12.0f, 18.0f, 24.0f })
    {
        if (db > range)
            break;

        const float y = bar.getY() + bar.getHeight() * db / range;
        g.setColour (colour::textFaint);
        g.drawText (juce::String ((int) db), r.withY (y - 7.0f).withHeight (14.0f).reduced (4.0f, 0.0f), juce::Justification::centredLeft);
    }
}

bool ScopeView::setSignal (const float* left, const float* right)
{
    float peak = 0.0f;

    for (int i = 0; i < length; ++i)
        peak = juce::jmax (peak, std::abs (left[i]), std::abs (right[i]));

    const bool nowSilent = peak < 1.0e-6f;

    if ((nowSilent && silent) || (std::equal (left, left + length, l.begin()) && std::equal (right, right + length, r.begin())))
        return false;

    silent = nowSilent;
    std::copy (left, left + length, l.begin());
    std::copy (right, right + length, r.begin());
    dotsDirty = true;
    repaint();
    return true;
}

void ScopeView::paint (juce::Graphics& g)
{
    using namespace theme;
    auto area = getLocalBounds().toFloat();
    auto vec = area.removeFromRight (juce::jmin (area.getHeight(), area.getWidth() * 0.45f));
    area.removeFromRight (8.0f);

    for (auto box : { area, vec })
    {
        g.setColour (colour::background.withAlpha (0.55f));
        g.fillRoundedRectangle (box, metric::radius);
    }

    // osciloscópio: o meio (L+R)/2, janela de 1024 a partir da subida por zero
    {
        std::array<float, length> mid {};

        for (int i = 0; i < length; ++i)
            mid[(size_t) i] = 0.5f * (l[(size_t) i] + r[(size_t) i]);

        const int start = dsp::scope::trigger (mid.data(), length, window);
        const auto box = area.reduced (6.0f);
        g.setColour (colour::line);
        g.drawHorizontalLine ((int) box.getCentreY(), box.getX(), box.getRight());

        juce::Path wave;

        for (int i = 0; i < window; ++i)
        {
            const float x = box.getX() + box.getWidth() * (float) i / (float) (window - 1);
            const float y = box.getCentreY() - juce::jlimit (-1.0f, 1.0f, mid[(size_t) (start + i)]) * box.getHeight() * 0.5f;
            i == 0 ? wave.startNewSubPath (x, y) : wave.lineTo (x, y);
        }

        g.setColour (colour::text);
        g.strokePath (wave, juce::PathStrokeType (1.4f));
    }

    // vetorscópio: um ponto por amostra; as linhas de mono (vertical) e de fase invertida (horizontal)
    {
        const auto box = vec.reduced (6.0f);
        const auto c = box.getCentre();
        g.setColour (colour::line);
        g.drawVerticalLine ((int) c.x, box.getY(), box.getBottom());
        g.drawHorizontalLine ((int) c.y, box.getX(), box.getRight());

        // (25/12) os pontos ficam numa imagem: 2048 fillRect a cada repintura (até as que vêm de outro lugar, como um
        // hover vizinho) viram um drawImage. A imagem fica na escala física da tela (nítida a 125/150/200%) e é refeita
        // com sinal novo, outro tamanho, outra escala ou outra cor do tema
        const float scale = g.getInternalContext().getPhysicalPixelScaleFactor();
        const int pw = juce::jmax (1, juce::roundToInt (box.getWidth() * scale)), ph = juce::jmax (1, juce::roundToInt (box.getHeight() * scale));
        const auto dotColour = colour::signal.withAlpha (0.55f);

        if (dotsDirty || dots.getWidth() != pw || dots.getHeight() != ph || dotsColour != dotColour)
        {
            dotsDirty = false;
            dotsColour = dotColour;
            dots = juce::Image (juce::Image::ARGB, pw, ph, true, juce::SoftwareImageType());
            juce::Graphics dg (dots);
            dg.setColour (dotColour);
            const float cx = (float) pw * 0.5f, cy = (float) ph * 0.5f, h = (float) pw * 0.5f;   // como antes: a escala da largura nos dois eixos
            const float dot = 1.5f * scale;

            if (! silent)
                for (int i = 0; i < length; ++i)
                {
                    const auto d = dsp::scope::vector (l[(size_t) i], r[(size_t) i]);
                    dg.fillRect (cx + juce::jlimit (-1.0f, 1.0f, d.x) * h - dot * 0.5f, cy - juce::jlimit (-1.0f, 1.0f, d.y) * h - dot * 0.5f, dot, dot);
                }
        }

        g.drawImage (dots, box);

        g.setColour (colour::textFaint);
        g.setFont (captionFont());
        g.drawText ("MONO", juce::Rectangle<float> (c.x + 4.0f, box.getY(), 40.0f, 12.0f), juce::Justification::centredLeft);
        g.drawText ("FASE", juce::Rectangle<float> (box.getRight() - 34.0f, c.y + 2.0f, 34.0f, 12.0f), juce::Justification::centredRight);
    }
}

void CorrelationMeter::paint (juce::Graphics& g)
{
    using namespace theme;
    auto r = getLocalBounds().toFloat();
    auto label = r.removeFromBottom (14.0f);
    auto bar = r.withSizeKeepingCentre (r.getWidth(), 8.0f);

    g.setColour (colour::raised);
    g.fillRoundedRectangle (bar, 4.0f);

    const float centre = bar.getCentreX();
    const float x = centre + value * bar.getWidth() * 0.5f;
    g.setColour (value < 0.0f ? colour::meterHigh : colour::textDim);
    g.fillRoundedRectangle (juce::Rectangle<float> (juce::jmin (centre, x), bar.getY(), std::abs (x - centre) + 2.0f, bar.getHeight()), 3.0f);

    g.setColour (colour::text);
    g.fillEllipse (juce::Rectangle<float> (10.0f, 10.0f).withCentre ({ x, bar.getCentreY() }));

    g.setFont (captionFont());
    g.setColour (colour::textFaint);
    g.drawText ("-1", label, juce::Justification::centredLeft);
    g.drawText ("CORRELAÇÃO "_t + juce::String (value, 2).replaceCharacter ('.', ','), label, juce::Justification::centred);
    g.drawText ("+1", label, juce::Justification::centredRight);
}

void TunerView::setSignal (const float* mid, int count, double sampleRate)
{
    // O YIN custa (período mais longo)²: decimado para ~24 kHz, o Mi grave do baixo (41 Hz) cabe em 600 amostras.
    const int factor = juce::jmax (1, juce::roundToInt (sampleRate / 24000.0));
    auto& x = decimated;   // (23/12) os buffers ficam na classe: nada de alocar 10 vezes por segundo na tela
    x.resize ((size_t) (count / factor));

    for (size_t i = 0; i < x.size(); ++i)
    {
        float sum = 0.0f;
        for (int k = 0; k < factor; ++k)
            sum += mid[i * (size_t) factor + (size_t) k];
        x[i] = sum / (float) factor;
    }

    dsp::PitchOptions options;
    options.minHz = 38.0;    // Mi 1 do baixo, com folga
    options.maxHz = 1400.0;  // a voz e a guitarra cabem; o chimbal não decide nota
    const auto e = dsp::detectFramePitch (x.data(), x.size(), sampleRate / factor, options);
    const int oldKey = key;
    const float oldCents = cents;

    if (e.found)
    {
        key = e.key;
        cents = (float) e.cents;
        misses = 0;
    }
    else if (++misses > 5)
    {
        key = -1;
    }

    if (key != oldKey || std::abs (cents - oldCents) > 0.2f)
        repaint();
}

void TunerView::setFromTaps (const dsp::SpectrumTap& left, const dsp::SpectrumTap& right, double sampleRate)
{
    const int count = juce::jmin (dsp::SpectrumTap::size, 4096 * juce::jmax (1, juce::roundToInt (sampleRate / 24000.0)));
    auto& l = tapLeft;
    auto& r = tapRight;
    l.resize ((size_t) count);
    r.resize ((size_t) count);
    left.read (l.data(), count);
    right.read (r.data(), count);

    for (size_t i = 0; i < l.size(); ++i)
        l[i] = 0.5f * (l[i] + r[i]);

    setSignal (l.data(), count, sampleRate);
}

void TunerView::paint (juce::Graphics& g)
{
    using namespace theme;
    auto r = getLocalBounds().toFloat();
    g.setColour (colour::background.withAlpha (0.55f));
    g.fillRoundedRectangle (r, metric::radius);
    r.reduce (8.0f, 4.0f);

    const bool inTune = hasNote() && std::abs (cents) <= inTuneCents;
    auto name = r.removeFromLeft (64.0f);
    g.setFont (numberFont (22.0f));
    g.setColour (hasNote() ? colour::text : colour::textFaint);
    g.drawText (hasNote() ? noteNamePt (key) : juce::String (juce::CharPointer_UTF8 ("\xe2\x80\x93")), name, juce::Justification::centredLeft);

    auto label = r.removeFromBottom (14.0f);
    auto bar = r.withSizeKeepingCentre (r.getWidth(), 8.0f);
    g.setColour (colour::raised);
    g.fillRoundedRectangle (bar, 4.0f);

    const float centre = bar.getCentreX();
    g.setColour (colour::signalTint);
    g.fillRect (juce::Rectangle<float> (bar.getWidth() * inTuneCents / 100.0f, bar.getHeight()).withCentre (bar.getCentre()));
    g.setColour (colour::textFaint);
    g.fillRect (centre - 0.5f, bar.getY() - 4.0f, 1.0f, bar.getHeight() + 8.0f);

    if (hasNote())
    {
        const float x = centre + juce::jlimit (-50.0f, 50.0f, cents) / 50.0f * bar.getWidth() * 0.5f;
        g.setColour (inTune ? colour::signal : colour::textDim);
        g.fillRoundedRectangle (juce::Rectangle<float> (4.0f, bar.getHeight() + 10.0f).withCentre ({ x, bar.getCentreY() }), 2.0f);
    }

    g.setFont (captionFont());
    g.setColour (colour::textFaint);
    g.drawText ("-50", label, juce::Justification::centredLeft);
    g.drawText (hasNote() ? "AFINADOR "_t + (cents >= 0.0f ? "+" : "") + juce::String (juce::roundToInt (cents)) + " cents"
                          : "AFINADOR"_t, label, juce::Justification::centred);
    g.drawText ("+50", label, juce::Justification::centredRight);
}

} // namespace whynot
