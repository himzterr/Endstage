// Exercises the real plugin class without a DAW.
// Usage: endstage_plugin_tests [path.png]   (the path saves a picture of the editor)

#include "../plugin/PluginProcessor.h"

#include <cstdio>

namespace
{
int failures = 0;

void check (bool passed, const char* what)
{
    std::printf ("%s  %s\n", passed ? "pass" : "FAIL", what);
    failures += passed ? 0 : 1;
}

void setValue (EndstageProcessor& p, const char* id, float value)
{
    auto* parameter = p.state.getParameter (id);
    parameter->setValueNotifyingHost (parameter->convertTo0to1 (value));
}

float processConstant (EndstageProcessor& p)
{
    juce::AudioBuffer<float> buffer (2, 4096);
    for (int ch = 0; ch < 2; ++ch)
        juce::FloatVectorOperations::fill (buffer.getWritePointer (ch), 0.1f, buffer.getNumSamples());

    juce::MidiBuffer midi;
    p.processBlock (buffer, midi);
    return buffer.getSample (1, 4095);
}
} // namespace

int main (int argc, char** argv)
{
    const juce::ScopedJuceInitialiser_GUI juceRuntime;

    EndstageProcessor original;
    original.prepareToPlay (48000.0, 4096);
    check (juce::exactlyEqual (processConstant (original), 0.1f), "default settings leave quiet audio untouched");

    check (original.getLatencySamples() > 0, "latency is reported to the DAW");

    setValue (original, ParamID::input, 6.0f);
    setValue (original, ParamID::loudness, 3.0f);
    setValue (original, ParamID::softClip, 40.0f);
    setValue (original, ParamID::ceiling, -2.0f);
    check (std::abs (processConstant (original) - 0.1f * juce::Decibels::decibelsToGain (9.0f)) < 1.0e-4f,
           "input and loudness gain are applied");

    juce::MemoryBlock saved;
    original.getStateInformation (saved);

    EndstageProcessor restored;
    restored.setStateInformation (saved.getData(), static_cast<int> (saved.getSize()));
    check (std::abs (restored.state.getRawParameterValue (ParamID::input)->load() - 6.0f) < 0.01f
               && std::abs (restored.state.getRawParameterValue (ParamID::ceiling)->load() + 2.0f) < 0.01f
               && std::abs (restored.state.getRawParameterValue (ParamID::softClip)->load() - 40.0f) < 0.01f,
           "settings survive save and reload");

    restored.setStateInformation ("garbage", 7);
    check (std::abs (restored.state.getRawParameterValue (ParamID::input)->load() - 6.0f) < 0.01f,
           "damaged project data is ignored");

    setValue (original, ParamID::bypass, 1.0f);
    check (std::abs (processConstant (original) - 0.1f) < 1.0e-6f, "bypass returns the original audio");

    // Loud material, so the picture of the editor shows live meters.
    setValue (restored, ParamID::loudness, 8.0f);
    restored.prepareToPlay (48000.0, 512);
    juce::Random random (1);
    for (int block = 0; block < 400; ++block)
    {
        juce::AudioBuffer<float> buffer (2, 512);
        for (int ch = 0; ch < 2; ++ch)
            for (int i = 0; i < 512; ++i)
                buffer.setSample (ch, i, 0.4f * random.nextFloat() - 0.2f);
        juce::MidiBuffer midi;
        restored.processBlock (buffer, midi);
    }
    check (restored.getMeters().integrated.load() > -20.0f && restored.getMeters().truePeak.load() <= -2.0f,
           "meters read the output, which stays under the ceiling");

    const std::unique_ptr<juce::AudioProcessorEditor> editor (restored.createEditor());
    check (editor != nullptr && editor->getWidth() > 0, "editor opens");

    if (argc > 1)
    {
        const auto file = juce::File::getCurrentWorkingDirectory().getChildFile (argv[1]);
        file.deleteFile();
        juce::FileOutputStream stream (file);
        juce::PNGImageFormat().writeImageToStream (
            editor->createComponentSnapshot (editor->getLocalBounds(), true, 2.0f), stream);
    }

    std::printf ("%d failure(s)\n", failures);
    return failures == 0 ? 0 : 1;
}
