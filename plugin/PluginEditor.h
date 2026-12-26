#pragma once

#include "PluginProcessor.h"

/** Temporary working interface. The one-screen design replaces it in step 4. */
class EndstageEditor final : public juce::AudioProcessorEditor,
                             private juce::Timer
{
public:
    explicit EndstageEditor (EndstageProcessor&);

    void paint (juce::Graphics&) override;
    void resized() override;

    /** Moves the meters on by one frame. */
    void timerCallback() override;

private:
    struct Knob
    {
        Knob (juce::AudioProcessorValueTreeState&, const char* parameterID, const char* name, const char* unit);

        juce::Label label;
        juce::Slider slider;
        juce::AudioProcessorValueTreeState::SliderAttachment attachment;
    };

    struct Reading
    {
        const char* name;
        const char* unit;
        const std::atomic<float>& source;
        juce::String text {};
        juce::Rectangle<int> bounds {};
    };

    EndstageProcessor& endstageProcessor;
    Knob input, softClip, loudness, ceiling;
    std::array<Reading, 4> readings;
    juce::TextButton resetMeters { "Reset meters" };
    float reductionDb = 0.0f;
    juce::Rectangle<int> reductionBounds;
    juce::ToggleButton bypass { "Bypass" };
    juce::AudioProcessorValueTreeState::ButtonAttachment bypassAttachment;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (EndstageEditor)
};
