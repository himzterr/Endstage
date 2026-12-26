#include "PluginEditor.h"

namespace
{
const juce::Colour background { 0xff17181a };
const juce::Colour track      { 0xff34363a };
const juce::Colour accent     { 0xffe0a458 };
const juce::Colour text       { 0xffe8e6e1 };
const juce::Colour quietText  { 0xffa3a19c };

const juce::Colour panel      { 0xff1f2023 };

constexpr float reductionRange = 12.0f; // dB shown by the reduction bars
}

EndstageEditor::Knob::Knob (juce::AudioProcessorValueTreeState& state, const char* parameterID, const char* name)
    : label ({}, name),
      slider (juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::TextBoxBelow),
      attachment (state, parameterID, slider)
{
    label.setJustificationType (juce::Justification::centred);
    label.setColour (juce::Label::textColourId, text);

    slider.setTitle (name);
    slider.setTextValueSuffix (state.getParameter (parameterID)->getLabel().isEmpty() ? juce::String()
                                                                                      : " " + state.getParameter (parameterID)->getLabel());
    slider.setDoubleClickReturnValue (true, state.getParameterRange (parameterID).convertFrom0to1 (
                                                state.getParameter (parameterID)->getDefaultValue()));
    slider.setColour (juce::Slider::rotarySliderFillColourId, accent);
    slider.setColour (juce::Slider::rotarySliderOutlineColourId, track);
    slider.setColour (juce::Slider::thumbColourId, text);
    slider.setColour (juce::Slider::textBoxTextColourId, text);
    slider.setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
}

EndstageEditor::EndstageEditor (EndstageProcessor& p)
    : AudioProcessorEditor (p),
      endstageProcessor (p),
      readings { { { "Integrated", "LUFS", p.getMeters().integrated },
                   { "Short-term", "LUFS", p.getMeters().shortTerm },
                   { "Momentary", "LUFS", p.getMeters().momentary },
                   { "True peak max", "dBTP", p.getMeters().truePeak } } },
      bypassAttachment (p.state, ParamID::bypass, bypass)
{
    addSection ("Input", nullptr, { { ParamID::input, "Input" } });
    addSection ("EQ", ParamID::eqOn, { { ParamID::lowCut, "Low Cut" }, { ParamID::tone, "Tone" }, { ParamID::low, "Low" },
                                       { ParamID::mid, "Mid" }, { ParamID::midFreq, "Mid Freq" }, { ParamID::high, "High" } });
    addSection ("Glue", ParamID::glueOn, { { ParamID::glue, "Glue" }, { ParamID::glueMix, "Mix" } });
    addSection ("Warmth", ParamID::warmthOn, { { ParamID::warmth, "Warmth" } });
    addSection ("Width", ParamID::widthOn, { { ParamID::width, "Width" }, { ParamID::monoBass, "Mono Bass" } });
    addSection ("Loudness", nullptr, { { ParamID::softClip, "Soft Clip" }, { ParamID::loudness, "Loudness" }, { ParamID::ceiling, "Ceiling" } });

    warmthType.addItemList ({ "Tape", "Tube" }, 1);
    warmthType.setTitle ("Warmth type");
    warmthType.setColour (juce::ComboBox::backgroundColourId, track);
    warmthType.setColour (juce::ComboBox::textColourId, text);
    warmthType.setColour (juce::ComboBox::outlineColourId, juce::Colours::transparentBlack);
    addAndMakeVisible (warmthType);
    warmthTypeAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (p.state, ParamID::warmthType, warmthType);

    bypass.setColour (juce::ToggleButton::textColourId, text);
    bypass.setColour (juce::ToggleButton::tickColourId, accent);
    addAndMakeVisible (bypass);

    resetMeters.setColour (juce::TextButton::buttonColourId, track);
    resetMeters.setColour (juce::TextButton::textColourOffId, text);
    resetMeters.onClick = [this] { endstageProcessor.requestMeterReset(); };
    addAndMakeVisible (resetMeters);

    setOpaque (true);
    setSize (840, 570);
    timerCallback();
    startTimerHz (30); // stops with the editor, so a closed window costs nothing
}

void EndstageEditor::addSection (const char* title, const char* powerID, std::initializer_list<KnobInfo> knobs)
{
    auto& state = endstageProcessor.state;
    Section section { title };

    for (const auto& k : knobs)
    {
        auto knob = std::make_unique<Knob> (state, k.parameterID, k.name);
        addAndMakeVisible (knob->label);
        addAndMakeVisible (knob->slider);
        section.knobs.push_back (std::move (knob));
    }

    if (powerID != nullptr)
    {
        section.power = std::make_unique<juce::ToggleButton>();
        section.power->setTitle (section.title + " on");
        section.power->setColour (juce::ToggleButton::tickColourId, accent);
        addAndMakeVisible (*section.power);
        section.powerAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (state, powerID, *section.power);
    }

    sections.push_back (std::move (section));
}

void EndstageEditor::show (Reduction& r, float now)
{
    const auto next = std::max ({ 0.0f, now, r.decibels - 0.5f });

    if (std::abs (next - r.decibels) > 0.01f)
    {
        r.decibels = next;
        repaint (r.bounds);
    }
}

void EndstageEditor::timerCallback()
{
    // Repaint only what changed.
    for (auto& r : readings)
    {
        const auto value = r.source.load (std::memory_order_relaxed);
        const auto shown = value <= endstage::LoudnessMeter::silence ? juce::String ("--") : juce::String (value, 1);

        if (shown != r.text)
        {
            r.text = shown;
            repaint (r.bounds);
        }
    }

    show (glueReduction, endstageProcessor.takeGlueReductionDb());
    show (limiting, -endstage::gainToDecibels (endstageProcessor.takeLimiterGain()));
}

void EndstageEditor::paint (juce::Graphics& g)
{
    g.fillAll (background);
    g.setColour (text);
    g.setFont (juce::FontOptions { 22.0f });
    g.drawText ("Endstage", getLocalBounds().reduced (20).removeFromTop (28),
                juce::Justification::centredLeft);

    for (const auto& s : sections)
    {
        g.setColour (panel);
        g.fillRoundedRectangle (s.bounds.toFloat(), 6.0f);
        g.setColour (text);
        g.setFont (juce::FontOptions { 15.0f });
        g.drawText (s.title, s.bounds.reduced (12, 8).removeFromTop (22), juce::Justification::centredLeft);
    }

    for (const auto& r : readings)
    {
        auto area = r.bounds;
        g.setColour (quietText);
        g.setFont (juce::FontOptions { 14.0f });
        g.drawText (r.name, area.removeFromTop (18), juce::Justification::centred);
        g.drawText (r.unit, area.removeFromBottom (18), juce::Justification::centred);
        g.setColour (text);
        g.setFont (juce::FontOptions { 26.0f });
        g.drawText (r.text, area, juce::Justification::centred);
    }

    for (const auto* r : { &glueReduction, &limiting })
    {
        auto row = r->bounds;
        g.setFont (juce::FontOptions { 14.0f });
        g.setColour (quietText);
        g.drawText (r->name, row.removeFromLeft (64), juce::Justification::centredLeft);
        g.drawText (juce::String (r->decibels, 1) + " dB", row.removeFromRight (60), juce::Justification::centredRight);

        const auto bar = row.withSizeKeepingCentre (row.getWidth(), 8).toFloat();
        g.setColour (track);
        g.fillRoundedRectangle (bar, 4.0f);
        g.setColour (accent);
        g.fillRoundedRectangle (bar.withWidth (bar.getWidth() * std::min (1.0f, r->decibels / reductionRange)), 4.0f);
    }
}

void EndstageEditor::resized()
{
    constexpr int gap = 10, sectionHeight = 172;

    auto area = getLocalBounds().reduced (20);
    auto header = area.removeFromTop (28);
    bypass.setBounds (header.removeFromRight (90));
    resetMeters.setBounds (header.removeFromRight (110).reduced (0, 1));

    // Two rows of sections, each section as wide as its number of knobs.
    const auto layOutRow = [&] (size_t first, size_t last)
    {
        area.removeFromTop (gap + 4);
        auto row = area.removeFromTop (sectionHeight);
        int knobs = 0;
        for (auto i = first; i < last; ++i)
            knobs += static_cast<int> (sections[i].knobs.size());
        const auto knobWidth = (row.getWidth() - gap * static_cast<int> (last - first - 1)) / knobs;

        for (auto i = first; i < last; ++i)
        {
            auto& s = sections[i];
            s.bounds = i + 1 == last ? row : row.removeFromLeft (knobWidth * static_cast<int> (s.knobs.size()));
            row.removeFromLeft (gap);

            auto inside = s.bounds.reduced (4, 8);
            auto top = inside.removeFromTop (22);
            if (s.power != nullptr)
                s.power->setBounds (top.removeFromRight (28));
            inside.removeFromTop (4);

            const auto width = inside.getWidth() / static_cast<int> (s.knobs.size());
            for (auto& k : s.knobs)
            {
                auto cell = inside.removeFromLeft (width);
                auto label = cell.removeFromTop (22);
                if (s.title == "Warmth")
                    warmthType.setBounds (label.withSizeKeepingCentre (72, 22)); // the section title already names the knob
                else
                    k->label.setBounds (label);
                k->slider.setBounds (cell);
            }
        }
    };

    layOutRow (0, 2);
    layOutRow (2, 6);
    area.removeFromTop (gap + 6);

    auto bars = area.removeFromTop (20);
    glueReduction.bounds = bars.removeFromLeft (bars.getWidth() / 2 - gap);
    limiting.bounds = bars.withTrimmedLeft (2 * gap);
    area.removeFromTop (gap);

    const auto width = area.getWidth() / static_cast<int> (readings.size());
    for (auto& r : readings)
        r.bounds = area.removeFromLeft (width);
}
