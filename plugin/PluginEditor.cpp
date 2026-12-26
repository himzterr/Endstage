#include "PluginEditor.h"

namespace
{
const juce::Colour background { 0xff17181a };
const juce::Colour track      { 0xff34363a };
const juce::Colour accent     { 0xffe0a458 };
const juce::Colour text       { 0xffe8e6e1 };
}

EndstageEditor::Knob::Knob (juce::AudioProcessorValueTreeState& state, const char* parameterID, const char* name)
    : label ({}, name),
      slider (juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::TextBoxBelow),
      attachment (state, parameterID, slider)
{
    label.setJustificationType (juce::Justification::centred);
    label.setColour (juce::Label::textColourId, text);

    slider.setTitle (name);
    slider.setTextValueSuffix (" dB");
    slider.setDoubleClickReturnValue (true, 0.0);
    slider.setColour (juce::Slider::rotarySliderFillColourId, accent);
    slider.setColour (juce::Slider::rotarySliderOutlineColourId, track);
    slider.setColour (juce::Slider::thumbColourId, text);
    slider.setColour (juce::Slider::textBoxTextColourId, text);
    slider.setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
}

EndstageEditor::EndstageEditor (EndstageProcessor& p)
    : AudioProcessorEditor (p),
      input (p.state, ParamID::input, "Input"),
      output (p.state, ParamID::output, "Output"),
      bypassAttachment (p.state, ParamID::bypass, bypass)
{
    for (auto* knob : { &input, &output })
    {
        addAndMakeVisible (knob->label);
        addAndMakeVisible (knob->slider);
    }

    bypass.setColour (juce::ToggleButton::textColourId, text);
    bypass.setColour (juce::ToggleButton::tickColourId, accent);
    addAndMakeVisible (bypass);

    setOpaque (true);
    setSize (420, 260);
}

void EndstageEditor::paint (juce::Graphics& g)
{
    g.fillAll (background);
    g.setColour (text);
    g.setFont (juce::FontOptions { 22.0f });
    g.drawText ("Endstage", getLocalBounds().reduced (20).removeFromTop (28),
                juce::Justification::centredLeft);
}

void EndstageEditor::resized()
{
    auto area = getLocalBounds().reduced (20);
    bypass.setBounds (area.removeFromTop (28).removeFromRight (90));
    area.removeFromTop (16);

    const auto place = [] (Knob& knob, juce::Rectangle<int> bounds)
    {
        knob.label.setBounds (bounds.removeFromTop (22));
        knob.slider.setBounds (bounds);
    };

    place (input, area.removeFromLeft (area.getWidth() / 2));
    place (output, area);
}
