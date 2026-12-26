#include "PluginProcessor.h"
#include "PluginEditor.h"

namespace
{
juce::AudioProcessorValueTreeState::ParameterLayout createParameters()
{
    const auto gain = [] (const char* id, const char* name)
    {
        return std::make_unique<juce::AudioParameterFloat> (
            juce::ParameterID { id, 1 }, name,
            juce::NormalisableRange<float> { -24.0f, 24.0f, 0.1f }, 0.0f,
            juce::AudioParameterFloatAttributes().withLabel ("dB"));
    };

    juce::AudioProcessorValueTreeState::ParameterLayout layout;
    layout.add (gain (ParamID::input, "Input"),
                gain (ParamID::output, "Output"),
                std::make_unique<juce::AudioParameterBool> (
                    juce::ParameterID { ParamID::bypass, 1 }, "Bypass", false));
    return layout;
}
} // namespace

EndstageProcessor::EndstageProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput ("Input", juce::AudioChannelSet::stereo())
                          .withOutput ("Output", juce::AudioChannelSet::stereo())),
      state (*this, nullptr, "Endstage", createParameters()),
      inputDb (*state.getRawParameterValue (ParamID::input)),
      outputDb (*state.getRawParameterValue (ParamID::output)),
      bypassParam (dynamic_cast<juce::AudioParameterBool*> (state.getParameter (ParamID::bypass)))
{
    jassert (bypassParam != nullptr);
}

bool EndstageProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto& out = layouts.getMainOutputChannelSet();

    return layouts.getMainInputChannelSet() == out
        && (out == juce::AudioChannelSet::mono() || out == juce::AudioChannelSet::stereo());
}

float EndstageProcessor::targetGain (const std::atomic<float>& decibels) const noexcept
{
    // Bypass glides to unity rather than switching, so toggling it never clicks.
    return bypassParam->get() ? 1.0f
                              : endstage::decibelsToGain (decibels.load (std::memory_order_relaxed));
}

void EndstageProcessor::prepareToPlay (double sampleRate, int)
{
    inputGain.prepare (sampleRate);
    outputGain.prepare (sampleRate);
    inputGain.reset (targetGain (inputDb));
    outputGain.reset (targetGain (outputDb));
}

void EndstageProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    const juce::ScopedNoDenormals noDenormals;

    inputGain.setTarget (targetGain (inputDb));
    outputGain.setTarget (targetGain (outputDb));

    auto* const* channels = buffer.getArrayOfWritePointers();
    inputGain.process (channels, buffer.getNumChannels(), buffer.getNumSamples());
    outputGain.process (channels, buffer.getNumChannels(), buffer.getNumSamples());
}

void EndstageProcessor::getStateInformation (juce::MemoryBlock& destination)
{
    if (const auto xml = state.copyState().createXml())
        copyXmlToBinary (*xml, destination);
}

void EndstageProcessor::setStateInformation (const void* data, int size)
{
    if (const auto xml = getXmlFromBinary (data, size))
        if (xml->hasTagName (state.state.getType()))
            state.replaceState (juce::ValueTree::fromXml (*xml));
}

juce::AudioProcessorEditor* EndstageProcessor::createEditor()
{
    return new EndstageEditor (*this);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new EndstageProcessor();
}
