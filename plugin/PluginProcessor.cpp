#include "PluginProcessor.h"
#include "PluginEditor.h"

namespace
{
juce::AudioProcessorValueTreeState::ParameterLayout createParameters()
{
    const auto number = [] (const char* id, const char* name, float low, float high, float initial, const char* unit)
    {
        return std::make_unique<juce::AudioParameterFloat> (
            juce::ParameterID { id, 1 }, name, juce::NormalisableRange<float> { low, high, 0.1f }, initial,
            juce::AudioParameterFloatAttributes().withLabel (unit));
    };

    juce::AudioProcessorValueTreeState::ParameterLayout layout;
    layout.add (number (ParamID::input, "Input", -24.0f, 24.0f, 0.0f, "dB"),
                number (ParamID::softClip, "Soft Clip", 0.0f, 100.0f, 0.0f, "%"),
                number (ParamID::loudness, "Loudness", 0.0f, 24.0f, 0.0f, "dB"),
                number (ParamID::ceiling, "Ceiling", -6.0f, 0.0f, -1.0f, "dB"),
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
      softClipPercent (*state.getRawParameterValue (ParamID::softClip)),
      loudnessDb (*state.getRawParameterValue (ParamID::loudness)),
      ceilingDb (*state.getRawParameterValue (ParamID::ceiling)),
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

endstage::Settings EndstageProcessor::currentSettings() const noexcept
{
    return { .inputDb = inputDb.load (std::memory_order_relaxed),
             .softClip = 0.01f * softClipPercent.load (std::memory_order_relaxed),
             .loudnessDb = loudnessDb.load (std::memory_order_relaxed),
             .ceilingDb = ceilingDb.load (std::memory_order_relaxed),
             .bypassed = bypassParam->get() };
}

void EndstageProcessor::prepareToPlay (double sampleRate, int)
{
    chain.prepare (sampleRate, currentSettings());
    setLatencySamples (chain.latency());
}

void EndstageProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    const juce::ScopedNoDenormals noDenormals;

    if (meterResetRequested.exchange (false))
        chain.resetMeter();

    chain.process (buffer.getArrayOfWritePointers(), buffer.getNumChannels(), buffer.getNumSamples(), currentSettings());

    const auto& r = chain.loudnessReadings();
    meters.momentary.store (r.momentary, std::memory_order_relaxed);
    meters.shortTerm.store (r.shortTerm, std::memory_order_relaxed);
    meters.integrated.store (r.integrated, std::memory_order_relaxed);
    meters.truePeak.store (r.truePeak, std::memory_order_relaxed);

    auto previous = lowestGain.load();
    while (chain.limiterGain() < previous && ! lowestGain.compare_exchange_weak (previous, chain.limiterGain())) {}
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
