#pragma once

#include <endstage/MasteringChain.h>
#include <juce_audio_utils/juce_audio_utils.h>

/** Parameter IDs are saved in users' projects: never rename or reuse one. */
namespace ParamID
{
inline constexpr auto input      = "input";
inline constexpr auto eqOn       = "eqOn";
inline constexpr auto lowCut     = "lowCut";
inline constexpr auto tone       = "tone";
inline constexpr auto low        = "low";
inline constexpr auto mid        = "mid";
inline constexpr auto midFreq    = "midFreq";
inline constexpr auto high       = "high";
inline constexpr auto glueOn     = "glueOn";
inline constexpr auto glue       = "glue";
inline constexpr auto glueMix    = "glueMix";
inline constexpr auto warmthOn   = "warmthOn";
inline constexpr auto warmth     = "warmth";
inline constexpr auto warmthType = "warmthType";
inline constexpr auto widthOn    = "widthOn";
inline constexpr auto width      = "width";
inline constexpr auto monoBass   = "monoBass";
inline constexpr auto softClip   = "softClip";
inline constexpr auto loudness   = "loudness";
inline constexpr auto ceiling    = "ceiling";
inline constexpr auto bypass     = "bypass";
}

class EndstageProcessor final : public juce::AudioProcessor
{
public:
    EndstageProcessor();

    void prepareToPlay (double sampleRate, int maximumBlockSize) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout&) const override;

    using AudioProcessor::processBlock;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    juce::AudioProcessorParameter* getBypassParameter() const override { return bypassParam; }

    /** Written by the audio thread, read by the editor. */
    struct Meters
    {
        std::atomic<float> momentary { endstage::LoudnessMeter::silence },
                           shortTerm { endstage::LoudnessMeter::silence },
                           integrated { endstage::LoudnessMeter::silence },
                           truePeak { endstage::LoudnessMeter::silence };
    };

    const Meters& getMeters() const noexcept { return meters; }
    void requestMeterReset() noexcept { meterResetRequested = true; }

    /** The strongest limiting since the last call, as a gain of 1 or less. */
    float takeLimiterGain() noexcept { return lowestGain.exchange (1.0f); }

    /** The strongest glue compression since the last call, in dB. */
    float takeGlueReductionDb() noexcept { return strongestGlue.exchange (0.0f); }

    juce::AudioProcessorValueTreeState state;

private:
    endstage::Settings currentSettings() const noexcept;

    /** The live values, looked up once so the audio thread never searches by name. */
    struct Values
    {
        explicit Values (juce::AudioProcessorValueTreeState&);

        const std::atomic<float>&input, &eqOn, &lowCut, &tone, &low, &mid, &midFreq, &high, &glueOn, &glue, &glueMix,
            &warmthOn, &warmth, &warmthType, &widthOn, &width, &monoBass, &softClip, &loudness, &ceiling;
    };

    Values values;
    juce::AudioParameterBool* bypassParam;

    endstage::MasteringChain chain;
    Meters meters;
    std::atomic<float> lowestGain { 1.0f }, strongestGlue { 0.0f };
    std::atomic<bool> meterResetRequested { false };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (EndstageProcessor)
};
