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
    static constexpr size_t numPoints = 96;         // across the spectrum
    static constexpr size_t framesPerRidge = 30;    // each ridge further away shows the sound two seconds earlier
    using Levels = std::array<double, numPoints>;   // dB around their own average

    struct Knob
    {
        Knob (juce::AudioProcessorValueTreeState&, const char* parameterID, const char* name, const char* tip, Size, bool fromMiddle);

        juce::Label label;
        juce::Slider slider;
        juce::AudioProcessorValueTreeState::SliderAttachment attachment;
    };

    /** A point on the front ridge that can be dragged: up and down for gain and, for Mid, sideways for frequency. */
    class Handle final : public juce::Component,
                         public juce::SettableTooltipClient
    {
    public:
        Handle (juce::AudioProcessorValueTreeState&, const char* gainID, const char* frequencyID, double fixedFrequency, const char* tip);

        double frequency() const { return hertz; }
        std::function<void()> onMove;

        void paint (juce::Graphics&) override;
        void mouseEnter (const juce::MouseEvent&) override { repaint(); }
        void mouseExit (const juce::MouseEvent&) override { repaint(); }
        void mouseDown (const juce::MouseEvent&) override;
        void mouseDrag (const juce::MouseEvent&) override;
        void mouseUp (const juce::MouseEvent&) override;
        void mouseDoubleClick (const juce::MouseEvent&) override;

    private:
        juce::RangedAudioParameter& gain;
        juce::RangedAudioParameter* pitch;
        juce::ParameterAttachment gainAttachment;
        std::unique_ptr<juce::ParameterAttachment> pitchAttachment;
        double hertz;
        float decibels = 0.0f, startDecibels = 0.0f;
        double startHertz = 0.0;
    };

    /** Controls that share an on/off switch. */
    struct Section
    {
        juce::ToggleButton power {};
        std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> powerAttachment {};
        std::vector<juce::Component*> contents {};
    };

    struct Reading
    {
        const char* name;
        const std::atomic<float>& source;
        juce::String text {};
        juce::Rectangle<int> bounds {};
    };

    /** How much a section is turning the music down. */
    struct Reduction
    {
        const char* name;
        float decibels = 0.0f;
        juce::Rectangle<int> bounds {};
    };

    void setUpSection (Section&, const char* name, const char* powerID, std::initializer_list<juce::Component*>);
    void show (Reduction&, float decibels);
    void showChoices();
    void showPresets();
    void updateSpectrum();
    void updateSun();
    void placeHandles();
    const Levels& levelsAgo (size_t frames) const { return history[(newest + history.size() - frames) % history.size()]; }
    juce::Path ridge (const Levels&, float top) const;
    void renderSky (float scale);
    void paintLandscape (juce::Graphics&);
    void paintReadings (juce::Graphics&);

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
    Handle lowHandle, midHandle, highHandle;
    juce::ComboBox warmthType;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> warmthTypeAttachment;
    Section inputSection, eqSection, glueSection, warmthSection, widthSection, loudnessSection;

    std::array<Reading, 4> readings;
    Reduction glueReduction { "Glue reduction" }, limiting { "Limiter reduction" };

    std::unique_ptr<endstage::Spectrum> spectrum;
    double spectrumRate = 0.0;
    std::vector<float> latestLeft, latestRight;
    std::vector<double> power, runningTotal;
    std::array<double, numPoints> pointPower {};
    std::array<Levels, 4 * framesPerRidge + 1> history; // what the ridges draw
    size_t newest = 0, quietFrames = 0;
    double presence = 0.0;          // 0 in silence, when the ridges lie flat, to 1
    float sunOffset = 22.0f;        // below the target line, in pixels
    float sunInFront = 0.0f;        // 1 while a ridge would cover the loudness reading
    juce::Path aimDots;
    juce::Image sky;
    float skyScale = 0.0f;
    size_t lastSeen = 0;
    int frame = 0;
    std::unique_ptr<juce::FileChooser> chooser;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (EndstageEditor)
};
