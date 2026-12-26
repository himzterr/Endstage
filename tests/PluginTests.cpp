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
    check (juce::exactlyEqual (processConstant (original), 0.1f), "default settings leave audio untouched");

    setValue (original, ParamID::input, 6.0f);
    setValue (original, ParamID::output, -12.0f);
    check (std::abs (processConstant (original) - 0.1f * juce::Decibels::decibelsToGain (-6.0f)) < 1.0e-5f,
           "input and output gain are applied");

    juce::MemoryBlock saved;
    original.getStateInformation (saved);

    EndstageProcessor restored;
    restored.setStateInformation (saved.getData(), static_cast<int> (saved.getSize()));
    check (std::abs (restored.state.getRawParameterValue (ParamID::input)->load() - 6.0f) < 0.01f
               && std::abs (restored.state.getRawParameterValue (ParamID::output)->load() + 12.0f) < 0.01f,
           "settings survive save and reload");

    restored.setStateInformation ("garbage", 7);
    check (std::abs (restored.state.getRawParameterValue (ParamID::input)->load() - 6.0f) < 0.01f,
           "damaged project data is ignored");

    setValue (original, ParamID::bypass, 1.0f);
    check (std::abs (processConstant (original) - 0.1f) < 1.0e-6f, "bypass returns the original audio");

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
