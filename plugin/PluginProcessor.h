#pragma once

#include <endstage/SmoothedGain.h>
#include <juce_audio_utils/juce_audio_utils.h>

/** Parameter IDs are saved in users' projects: never rename or reuse one. */
namespace ParamID
{
inline constexpr auto input  = "input";
inline constexpr auto output = "output";
inline constexpr auto bypass = "bypass";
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

    juce::AudioProcessorValueTreeState state;

private:
    float targetGain (const std::atomic<float>& decibels) const noexcept;

    std::atomic<float>& inputDb;
    std::atomic<float>& outputDb;
    juce::AudioParameterBool* bypassParam;

    endstage::SmoothedGain inputGain, outputGain;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (EndstageProcessor)
};
