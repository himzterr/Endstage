#pragma once

#include "Look.h"
#include "PluginProcessor.h"

/** The whole plugin on one screen. */
class EndstageEditor final : public juce::AudioProcessorEditor,
                             private juce::Timer
{
public:
    explicit EndstageEditor (EndstageProcessor&);
    ~EndstageEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

    /** Moves the meters on by one frame. */
    void timerCallback() override;

private:
    enum class Size { big, small };
    static constexpr size_t numPoints = 96; // across the spectrum

    struct Knob
    {
        Knob (juce::AudioProcessorValueTreeState&, const char* parameterID, const char* name, const char* tip, Size, bool fromMiddle);

        juce::Label label;
        juce::Slider slider;
        juce::AudioProcessorValueTreeState::SliderAttachment attachment;
    };

    /** A titled panel, with an on/off switch if the section has one. */
    struct Section
    {
        juce::String title;
        juce::ToggleButton power {};
        std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> powerAttachment {};
        std::vector<juce::Component*> contents {};
        juce::Rectangle<int> bounds {};
    };

    struct Reading
    {
        const char* name;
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

    void setUpSection (Section&, const char* title, const char* powerID, std::initializer_list<juce::Component*>);
    void show (Reduction&, float decibels);
    void showChoices();
    void showPresets();
    void updateSpectrum();
    void paintSpectrum (juce::Graphics&);
    juce::Path spectrumPath (const std::array<double, numPoints>&) const;
    void renderBackdrop (float scale);
    float spectrumX (double frequency) const;

    EndstageProcessor& endstageProcessor;
    Assistant& assistant;
    Look look;
    juce::TooltipWindow tooltips { this, 600 };

    juce::ComboBox genre, target;
    juce::Slider customLufs;
    juce::TextButton analyse { "Analyse" }, presets { "Presets" }, undo { "Undo" }, resetMeters { "Reset" };
    juce::ToggleButton match { "Match volume" }, bypass { "Bypass" };
    juce::AudioProcessorValueTreeState::ButtonAttachment bypassAttachment;
    juce::String message, shownChoice;
    juce::Rectangle<int> messageBounds;

    Knob input, tone, low, mid, high, glue, warmth, width, loudness;
    Knob lowCut, midFreq, glueMix, monoBass, softClip, ceiling;
    juce::ComboBox warmthType;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> warmthTypeAttachment;
    Section inputSection, eqSection, glueSection, warmthSection, widthSection, loudnessSection;

    std::array<Reading, 4> readings;
    Reduction glueReduction { "Glue" }, limiting { "Limiter" };
    juce::Rectangle<int> spectrumBounds, meterBounds;

    std::unique_ptr<endstage::Spectrum> spectrum;
    double spectrumRate = 0.0;
    std::vector<float> latestLeft, latestRight;
    std::vector<double> power, runningTotal;
    std::array<double, numPoints> pointPower {};
    juce::Image backdrop;
    float backdropScale = 0.0f;
    size_t backdropTemplate = 0;
    size_t lastSeen = 0;
    int frame = 0;
    std::unique_ptr<juce::FileChooser> chooser;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (EndstageEditor)
};
