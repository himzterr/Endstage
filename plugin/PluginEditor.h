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
        Knob (juce::AudioProcessorValueTreeState&, const char* parameterID, const char* name);

        juce::Label label;
        juce::Slider slider;
        juce::AudioProcessorValueTreeState::SliderAttachment attachment;
    };

    /** A titled group of knobs, with an on/off switch if the section has one. */
    struct Section
    {
        juce::String title;
        std::vector<std::unique_ptr<Knob>> knobs {};
        std::unique_ptr<juce::ToggleButton> power {};
        std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> powerAttachment {};
        juce::Rectangle<int> bounds {};
    };

    struct Reading
    {
        const char* name;
        const char* unit;
        const std::atomic<float>& source;
        juce::String text {};
        juce::Rectangle<int> bounds {};
    };

    /** A bar showing how much a section is turning the music down. */
    struct Reduction
    {
        const char* name;
        float decibels = 0.0f;
        juce::Rectangle<int> bounds {};
    };

    struct KnobInfo { const char* parameterID; const char* name; };
    void addSection (const char* title, const char* powerID, std::initializer_list<KnobInfo>);
    void show (Reduction&, float decibels);

    EndstageProcessor& endstageProcessor;
    std::vector<Section> sections;
    juce::ComboBox warmthType;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> warmthTypeAttachment;
    std::array<Reading, 4> readings;
    Reduction glueReduction { "Glue" }, limiting { "Limiting" };
    juce::TextButton resetMeters { "Reset meters" };
    juce::ToggleButton bypass { "Bypass" };
    juce::AudioProcessorValueTreeState::ButtonAttachment bypassAttachment;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (EndstageEditor)
};
