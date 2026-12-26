#pragma once

#include "PluginProcessor.h"

/** Temporary working interface. The one-screen design replaces it in step 4. */
class EndstageEditor final : public juce::AudioProcessorEditor
{
public:
    explicit EndstageEditor (EndstageProcessor&);

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    struct Knob
    {
        Knob (juce::AudioProcessorValueTreeState&, const char* parameterID, const char* name);

        juce::Label label;
        juce::Slider slider;
        juce::AudioProcessorValueTreeState::SliderAttachment attachment;
    };

    Knob input, output;
    juce::ToggleButton bypass { "Bypass" };
    juce::AudioProcessorValueTreeState::ButtonAttachment bypassAttachment;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (EndstageEditor)
};
