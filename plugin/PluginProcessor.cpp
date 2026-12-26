#include "PluginProcessor.h"
#include "PluginEditor.h"

namespace
{
// Frequency knobs use their lowest position as "off".
constexpr float lowCutOff = 10.0f, monoBassOff = 20.0f;

juce::AudioProcessorValueTreeState::ParameterLayout createParameters()
{
    using Range = juce::NormalisableRange<float>;
    using Attributes = juce::AudioParameterFloatAttributes;

    const auto number = [] (const char* id, const char* name, float low, float high, float initial, const char* unit)
    {
        return std::make_unique<juce::AudioParameterFloat> (juce::ParameterID { id, 1 }, name, Range { low, high, 0.1f }, initial,
                                                            Attributes().withLabel (unit));
    };

    const auto frequency = [] (const char* id, const char* name, float low, float high, float centre, float initial, float off)
    {
        Range range { low, high, 1.0f };
        range.setSkewForCentre (centre);
        return std::make_unique<juce::AudioParameterFloat> (
            juce::ParameterID { id, 1 }, name, range, initial,
            Attributes()
                .withStringFromValueFunction ([off] (float v, int) { return v <= off ? juce::String ("Off") : juce::String (juce::roundToInt (v)) + " Hz"; })
                .withValueFromStringFunction ([off] (const juce::String& text) { return text.trim().equalsIgnoreCase ("off") ? off : text.getFloatValue(); }));
    };

    const auto onOff = [] (const char* id, const char* name, bool initial)
    {
        return std::make_unique<juce::AudioParameterBool> (juce::ParameterID { id, 1 }, name, initial);
    };

    juce::AudioProcessorValueTreeState::ParameterLayout layout;
    layout.add (number (ParamID::input, "Input", -24.0f, 24.0f, 0.0f, "dB"),
                onOff (ParamID::eqOn, "EQ On", true),
                frequency (ParamID::lowCut, "Low Cut", lowCutOff, 80.0f, 30.0f, lowCutOff, lowCutOff),
                number (ParamID::tone, "Tone", -6.0f, 6.0f, 0.0f, "dB"),
                number (ParamID::low, "Low", -6.0f, 6.0f, 0.0f, "dB"),
                number (ParamID::mid, "Mid", -6.0f, 6.0f, 0.0f, "dB"),
                frequency (ParamID::midFreq, "Mid Freq", 200.0f, 6000.0f, 1000.0f, 1000.0f, 0.0f),
                number (ParamID::high, "High", -6.0f, 6.0f, 0.0f, "dB"),
                onOff (ParamID::glueOn, "Glue On", true),
                number (ParamID::glue, "Glue", 0.0f, 100.0f, 0.0f, "%"),
                number (ParamID::glueMix, "Glue Mix", 0.0f, 100.0f, 100.0f, "%"),
                onOff (ParamID::warmthOn, "Warmth On", true),
                number (ParamID::warmth, "Warmth", 0.0f, 100.0f, 0.0f, "%"),
                std::make_unique<juce::AudioParameterChoice> (juce::ParameterID { ParamID::warmthType, 1 }, "Warmth Type",
                                                              juce::StringArray { "Tape", "Tube" }, 0),
                onOff (ParamID::widthOn, "Width On", true),
                number (ParamID::width, "Width", 0.0f, 200.0f, 100.0f, "%"),
                frequency (ParamID::monoBass, "Mono Bass", monoBassOff, 300.0f, 100.0f, monoBassOff, monoBassOff),
                number (ParamID::softClip, "Soft Clip", 0.0f, 100.0f, 0.0f, "%"),
                number (ParamID::loudness, "Loudness", 0.0f, 24.0f, 0.0f, "dB"),
                number (ParamID::ceiling, "Ceiling", -6.0f, 0.0f, -1.0f, "dB"),
                onOff (ParamID::bypass, "Bypass", false));
    return layout;
}
} // namespace

EndstageProcessor::Values::Values (juce::AudioProcessorValueTreeState& s)
    : input (*s.getRawParameterValue (ParamID::input)),
      eqOn (*s.getRawParameterValue (ParamID::eqOn)),
      lowCut (*s.getRawParameterValue (ParamID::lowCut)),
      tone (*s.getRawParameterValue (ParamID::tone)),
      low (*s.getRawParameterValue (ParamID::low)),
      mid (*s.getRawParameterValue (ParamID::mid)),
      midFreq (*s.getRawParameterValue (ParamID::midFreq)),
      high (*s.getRawParameterValue (ParamID::high)),
      glueOn (*s.getRawParameterValue (ParamID::glueOn)),
      glue (*s.getRawParameterValue (ParamID::glue)),
      glueMix (*s.getRawParameterValue (ParamID::glueMix)),
      warmthOn (*s.getRawParameterValue (ParamID::warmthOn)),
      warmth (*s.getRawParameterValue (ParamID::warmth)),
      warmthType (*s.getRawParameterValue (ParamID::warmthType)),
      widthOn (*s.getRawParameterValue (ParamID::widthOn)),
      width (*s.getRawParameterValue (ParamID::width)),
      monoBass (*s.getRawParameterValue (ParamID::monoBass)),
      softClip (*s.getRawParameterValue (ParamID::softClip)),
      loudness (*s.getRawParameterValue (ParamID::loudness)),
      ceiling (*s.getRawParameterValue (ParamID::ceiling))
{
}

EndstageProcessor::EndstageProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput ("Input", juce::AudioChannelSet::stereo())
                          .withOutput ("Output", juce::AudioChannelSet::stereo())),
      state (*this, nullptr, "Endstage", createParameters()),
      assistant (state, [this] { return currentSettings(); }),
      values (state),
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
    // JUCE can store a knob's 0.0 as 0.0000002. Rounding to the knob's step gives a true zero,
    // which is what lets an unused section switch itself off.
    const auto get = [] (const std::atomic<float>& v) { return std::round (v.load (std::memory_order_relaxed) * 10.0f) / 10.0f; };
    const auto percent = [&] (const std::atomic<float>& v) { return get (v) / 100.0f; };
    const auto isOn = [&] (const std::atomic<float>& v) { return get (v) > 0.5f; };
    const auto orOff = [&] (const std::atomic<float>& v, float off) { return get (v) <= off ? 0.0f : get (v); };

    return { .inputDb = get (values.input),
             .eq = { .on = isOn (values.eqOn),
                     .lowCutHz = orOff (values.lowCut, lowCutOff),
                     .toneDb = get (values.tone),
                     .lowDb = get (values.low),
                     .midDb = get (values.mid),
                     .highDb = get (values.high),
                     .midHz = get (values.midFreq) },
             .glue = { .on = isOn (values.glueOn), .amount = percent (values.glue), .mix = percent (values.glueMix) },
             .warmth = { .on = isOn (values.warmthOn),
                         .amount = percent (values.warmth),
                         .type = isOn (values.warmthType) ? endstage::Warmth::Type::tube : endstage::Warmth::Type::tape },
             .width = { .on = isOn (values.widthOn),
                        .width = percent (values.width),
                        .monoBassHz = orOff (values.monoBass, monoBassOff) },
             .softClip = percent (values.softClip),
             .loudnessDb = get (values.loudness),
             .ceilingDb = get (values.ceiling),
             .bypassed = bypassParam->get(),
             .matchVolume = matchVolume.load (std::memory_order_relaxed) && ! isNonRealtime() };
}

void EndstageProcessor::prepareToPlay (double sampleRate, int)
{
    chain.prepare (sampleRate, currentSettings());
    setLatencySamples (chain.latency());
    assistant.prepare (sampleRate);
}

void EndstageProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    const juce::ScopedNoDenormals noDenormals;

    if (meterResetRequested.exchange (false))
        chain.resetMeter();

    assistant.capture (buffer.getArrayOfReadPointers(), buffer.getNumChannels(), buffer.getNumSamples());
    chain.process (buffer.getArrayOfWritePointers(), buffer.getNumChannels(), buffer.getNumSamples(), currentSettings());
    output.write (buffer.getArrayOfReadPointers(), buffer.getNumChannels(), buffer.getNumSamples());

    const auto& r = chain.loudnessReadings();
    meters.momentary.store (r.momentary, std::memory_order_relaxed);
    meters.shortTerm.store (r.shortTerm, std::memory_order_relaxed);
    meters.integrated.store (r.integrated, std::memory_order_relaxed);
    meters.truePeak.store (r.truePeak, std::memory_order_relaxed);

    auto previous = lowestGain.load();
    while (chain.limiterGain() < previous && ! lowestGain.compare_exchange_weak (previous, chain.limiterGain())) {}

    previous = strongestGlue.load();
    while (chain.glueReductionDb() > previous && ! strongestGlue.compare_exchange_weak (previous, chain.glueReductionDb())) {}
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
