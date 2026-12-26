#include "PluginEditor.h"

namespace
{
const juce::Colour background { 0xff17181a };
const juce::Colour track      { 0xff34363a };
const juce::Colour accent     { 0xffe0a458 };
const juce::Colour text       { 0xffe8e6e1 };
const juce::Colour quietText  { 0xffa3a19c };

constexpr float reductionRange = 12.0f; // dB shown by the limiting bar
}

EndstageEditor::Knob::Knob (juce::AudioProcessorValueTreeState& state, const char* parameterID, const char* name, const char* unit)
    : label ({}, name),
      slider (juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::TextBoxBelow),
      attachment (state, parameterID, slider)
{
    label.setJustificationType (juce::Justification::centred);
    label.setColour (juce::Label::textColourId, text);

    slider.setTitle (name);
    slider.setTextValueSuffix (juce::String (" ") + unit);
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
      input (p.state, ParamID::input, "Input", "dB"),
      softClip (p.state, ParamID::softClip, "Soft Clip", "%"),
      loudness (p.state, ParamID::loudness, "Loudness", "dB"),
      ceiling (p.state, ParamID::ceiling, "Ceiling", "dB"),
      readings { { { "Integrated", "LUFS", p.getMeters().integrated },
                   { "Short-term", "LUFS", p.getMeters().shortTerm },
                   { "Momentary", "LUFS", p.getMeters().momentary },
                   { "True peak max", "dBTP", p.getMeters().truePeak } } },
      bypassAttachment (p.state, ParamID::bypass, bypass)
{
    for (auto* knob : { &input, &softClip, &loudness, &ceiling })
    {
        addAndMakeVisible (knob->label);
        addAndMakeVisible (knob->slider);
    }

    bypass.setColour (juce::ToggleButton::textColourId, text);
    bypass.setColour (juce::ToggleButton::tickColourId, accent);
    addAndMakeVisible (bypass);

    resetMeters.setColour (juce::TextButton::buttonColourId, track);
    resetMeters.setColour (juce::TextButton::textColourOffId, text);
    resetMeters.onClick = [this] { endstageProcessor.requestMeterReset(); };
    addAndMakeVisible (resetMeters);

    setOpaque (true);
    setSize (620, 380);
    timerCallback();
    startTimerHz (30); // stops with the editor, so a closed window costs nothing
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

    const auto now = -endstage::gainToDecibels (endstageProcessor.takeLimiterGain());
    const auto next = std::max (now, reductionDb - 0.5f);

    if (std::abs (next - reductionDb) > 0.01f)
    {
        reductionDb = std::max (0.0f, next);
        repaint (reductionBounds);
    }
}

void EndstageEditor::paint (juce::Graphics& g)
{
    g.fillAll (background);
    g.setColour (text);
    g.setFont (juce::FontOptions { 22.0f });
    g.drawText ("Endstage", getLocalBounds().reduced (20).removeFromTop (28),
                juce::Justification::centredLeft);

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

    auto row = reductionBounds;
    g.setFont (juce::FontOptions { 14.0f });
    g.setColour (quietText);
    g.drawText ("Limiting", row.removeFromLeft (70), juce::Justification::centredLeft);
    g.drawText (juce::String (reductionDb, 1) + " dB", row.removeFromRight (70), juce::Justification::centredRight);

    const auto bar = row.withSizeKeepingCentre (row.getWidth(), 8).toFloat();
    g.setColour (track);
    g.fillRoundedRectangle (bar, 4.0f);
    g.setColour (accent);
    g.fillRoundedRectangle (bar.withWidth (bar.getWidth() * std::min (1.0f, reductionDb / reductionRange)), 4.0f);
}

void EndstageEditor::resized()
{
    auto area = getLocalBounds().reduced (20);
    auto header = area.removeFromTop (28);
    bypass.setBounds (header.removeFromRight (90));
    resetMeters.setBounds (header.removeFromRight (110).reduced (0, 1));
    area.removeFromTop (16);

    auto knobs = area.removeFromTop (170);
    const auto width = area.getWidth() / 4;

    for (auto* knob : { &input, &softClip, &loudness, &ceiling })
    {
        auto bounds = knobs.removeFromLeft (width);
        knob->label.setBounds (bounds.removeFromTop (22));
        knob->slider.setBounds (bounds);
    }

    area.removeFromTop (16);
    reductionBounds = area.removeFromTop (20);
    area.removeFromTop (12);

    for (auto& r : readings)
        r.bounds = area.removeFromLeft (width);
}
