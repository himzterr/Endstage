// Exercises the real plugin class without a DAW.
// Usage: endstage_plugin_tests <assistant | basics> [path.png]   (the path saves a picture of the editor)

#include "../plugin/PluginEditor.h"

#include <CoreFoundation/CoreFoundation.h>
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
float valueOf (EndstageProcessor& p, const char* id) { return p.state.getRawParameterValue (id)->load(); }

bool isNear (float a, float b, float tolerance) { return std::abs (a - b) <= tolerance; }

/** Plays pulsing noise, letting timers run, until `done` or the time limit. */
template <typename Done>
bool playUntil (EndstageProcessor& p, Done&& done, bool silent = false)
{
    juce::Random random (5);
    float previous[2] {};
    const auto start = juce::Time::getMillisecondCounter();
    for (int block = 0; juce::Time::getMillisecondCounter() - start < 8000; ++block)
    {
        juce::AudioBuffer<float> buffer (2, 4096);
        for (int i = 0; i < 4096; ++i)
        {
            const auto t = static_cast<float> ((block * 4096 + i) % 24000) / 24000.0f;
            for (int ch = 0; ch < 2; ++ch)
            {
                previous[ch] = 0.9f * previous[ch] + 0.1f * (random.nextFloat() - 0.5f);
                buffer.setSample (ch, i, silent ? 0.0f : previous[ch] * (0.4f + std::exp (-6.0f * t)));
            }
        }
        juce::MidiBuffer midi;
        p.processBlock (buffer, midi);
        CFRunLoopRunInMode (kCFRunLoopDefaultMode, 0.002, false); // lets JUCE timers fire
        if (done())
            return true;
        if (silent && block > 100)
            return false;
    }
    return false;
}

void testAssistant()
{
    EndstageProcessor p;
    p.prepareToPlay (48000.0, 4096);
    auto& assistant = p.assistant;

    check (assistant.currentTemplate() == 0 && assistant.currentTarget() == 0 && ! assistant.canUndo(), "starts at Neutral and Streaming");

    size_t house = 0;
    while (juce::String (endstage::templates[house].name) != "House")
        ++house;
    setValue (p, ParamID::warmth, 77.0f);
    assistant.chooseTemplate (house);
    check (isNear (valueOf (p, ParamID::glue), 100.0f * endstage::templates[house].glue, 0.1f)
               && isNear (valueOf (p, ParamID::loudness), endstage::templates[house].loudnessDb, 0.1f) && assistant.currentTemplate() == house,
           "a template sets its starting point");
    assistant.undo();
    check (isNear (valueOf (p, ParamID::warmth), 77.0f, 0.1f) && assistant.currentTemplate() == 0, "undo brings back the user's own settings");
    assistant.undo();
    check (assistant.currentTemplate() == house, "pressing undo again redoes");

    assistant.toggleListening();
    check (! playUntil (p, [&] { return ! assistant.isListening(); }, true), "silence is not analysed");
    check (playUntil (p, [&] { return ! assistant.isBusy(); }), "Analyse finishes");
    std::printf ("      %s\n", assistant.message().toRawUTF8());
    std::printf ("      input %.1f, low %.1f, mid %.1f at %.0f Hz, high %.1f, loudness %.1f dB\n", static_cast<double> (valueOf (p, ParamID::input)),
                 static_cast<double> (valueOf (p, ParamID::low)), static_cast<double> (valueOf (p, ParamID::mid)),
                 static_cast<double> (valueOf (p, ParamID::midFreq)), static_cast<double> (valueOf (p, ParamID::high)), static_cast<double> (valueOf (p, ParamID::loudness)));

    const auto playedLoudness = [&]
    {
        p.requestMeterReset();
        int blocks = 0;
        playUntil (p, [&] { return ++blocks == 120; });
        return p.getMeters().integrated.load();
    };
    check (isNear (playedLoudness(), -14.0f, 0.5f), "playback then really measures -14 LUFS");

    const auto low = valueOf (p, ParamID::low);
    assistant.chooseTarget (2);
    assistant.chooseTarget (1); // changing your mind while it works must end on the last choice
    assistant.chooseTarget (2);
    check (playUntil (p, [&] { return ! assistant.isBusy(); }) && isNear (valueOf (p, ParamID::ceiling), -2.0f, 0.05f)
               && juce::exactlyEqual (low, valueOf (p, ParamID::low)),
           "a new target adjusts loudness and ceiling, and leaves the EQ alone");
    check (isNear (playedLoudness(), -9.0f, 0.5f), "playback then really measures -9 LUFS");

    const auto file = juce::File::createTempFile (".endstage");
    setValue (p, ParamID::tone, 1.5f);
    check (assistant.savePreset (file), "a preset can be saved");
    setValue (p, ParamID::tone, -3.0f);
    setValue (p, ParamID::bypass, 1.0f);
    assistant.chooseTarget (0);
    playUntil (p, [&] { return ! assistant.isBusy(); });
    check (assistant.loadPreset (file) && isNear (valueOf (p, ParamID::tone), 1.5f, 0.05f) && assistant.currentTarget() == 2
               && valueOf (p, ParamID::bypass) > 0.5f,
           "loading a preset restores settings and target, and leaves Bypass alone");
    file.replaceWithText ("not a preset");
    check (! assistant.loadPreset (file) && isNear (valueOf (p, ParamID::tone), 1.5f, 0.05f), "a damaged preset is ignored");
    file.deleteFile();

    // Project reload keeps the choices, and never the volume match.
    p.matchVolume = true;
    juce::MemoryBlock saved;
    p.getStateInformation (saved);
    EndstageProcessor reopened;
    reopened.setStateInformation (saved.getData(), static_cast<int> (saved.getSize()));
    check (reopened.assistant.currentTemplate() == house && reopened.assistant.currentTarget() == 2 && ! reopened.matchVolume.load(),
           "genre and target survive save and reload; volume match does not");

    // Closing the plugin at the worst moments must be safe.
    auto doomed = std::make_unique<EndstageProcessor>();
    doomed->prepareToPlay (48000.0, 4096);
    doomed->assistant.toggleListening();
    playUntil (*doomed, [&] { return ! doomed->assistant.isListening(); });
    check (doomed->assistant.isBusy(), "analysis is running in the background");
    doomed.reset();
    check (true, "closing during analysis is safe");
}
} // namespace

int main (int argc, char** argv)
{
    const juce::ScopedJuceInitialiser_GUI juceRuntime;

    if (argc > 1 && juce::String (argv[1]) == "assistant")
    {
        testAssistant();
        std::printf ("%d failure(s)\n", failures);
        return failures == 0 ? 0 : 1;
    }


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

    setValue (original, ParamID::warmth, 35.0f);
    setValue (original, ParamID::warmthType, 1.0f);
    setValue (original, ParamID::monoBass, 120.0f);
    setValue (original, ParamID::eqOn, 0.0f);

    juce::MemoryBlock saved;
    original.getStateInformation (saved);

    EndstageProcessor restored;
    restored.setStateInformation (saved.getData(), static_cast<int> (saved.getSize()));
    check (std::abs (restored.state.getRawParameterValue (ParamID::input)->load() - 6.0f) < 0.01f
               && std::abs (restored.state.getRawParameterValue (ParamID::ceiling)->load() + 2.0f) < 0.01f
               && std::abs (restored.state.getRawParameterValue (ParamID::softClip)->load() - 40.0f) < 0.01f,
           "settings survive save and reload");
    check (std::abs (restored.state.getRawParameterValue (ParamID::warmth)->load() - 35.0f) < 0.01f
               && restored.state.getRawParameterValue (ParamID::warmthType)->load() > 0.5f
               && std::abs (restored.state.getRawParameterValue (ParamID::monoBass)->load() - 120.0f) < 0.5f
               && restored.state.getRawParameterValue (ParamID::eqOn)->load() < 0.5f,
           "section settings and switches survive save and reload");

    auto* lowCut = restored.state.getParameter (ParamID::lowCut);
    check (lowCut->getCurrentValueAsText() == "Off" && std::abs (lowCut->convertFrom0to1 (lowCut->getValueForText ("40 Hz")) - 40.0f) < 0.6f,
           "low cut reads Off at its lowest setting and accepts typed values");

    // Every knob must reach the sound, and every switch must take its section back out.
    struct Route { const char* id; float value; const char* power; };
    for (const auto& r : { Route { ParamID::lowCut, 60.0f, ParamID::eqOn }, { ParamID::tone, 4.0f, ParamID::eqOn }, { ParamID::low, 4.0f, ParamID::eqOn },
                           { ParamID::mid, 4.0f, ParamID::eqOn }, { ParamID::high, 4.0f, ParamID::eqOn }, { ParamID::glue, 100.0f, ParamID::glueOn },
                           { ParamID::warmth, 100.0f, ParamID::warmthOn }, { ParamID::width, 0.0f, ParamID::widthOn }, { ParamID::monoBass, 300.0f, ParamID::widthOn } })
    {
        const auto play = [&] (bool changed, bool on)
        {
            EndstageProcessor p;
            if (changed)
                setValue (p, r.id, r.value);
            setValue (p, r.power, on ? 1.0f : 0.0f);
            p.prepareToPlay (48000.0, 4096);

            juce::Random random (7);
            juce::AudioBuffer<float> buffer (2, 4096);
            for (int ch = 0; ch < 2; ++ch)
                for (int i = 0; i < 4096; ++i)
                    buffer.setSample (ch, i, 0.8f * random.nextFloat() - 0.4f);
            juce::MidiBuffer midi;
            p.processBlock (buffer, midi);
            return buffer;
        };
        const auto difference = [] (const juce::AudioBuffer<float>& a, const juce::AudioBuffer<float>& b)
        {
            float largest = 0.0f;
            for (int i = 0; i < a.getNumSamples(); ++i)
                largest = std::max (largest, std::abs (a.getSample (0, i) - b.getSample (0, i)));
            return largest;
        };
        const auto neutral = play (false, true);
        const auto on = difference (play (true, true), neutral), off = difference (play (true, false), neutral);
        check (on > 0.001f && juce::exactlyEqual (off, 0.0f), r.id);
    }

    restored.setStateInformation ("garbage", 7);
    check (std::abs (restored.state.getRawParameterValue (ParamID::input)->load() - 6.0f) < 0.01f,
           "damaged project data is ignored");

    setValue (original, ParamID::bypass, 1.0f);
    check (std::abs (processConstant (original) - 0.1f) < 1.0e-6f, "bypass returns the original audio");

    // A mono track must work too.
    EndstageProcessor mono;
    check (mono.setBusesLayout ({ { juce::AudioChannelSet::mono() }, { juce::AudioChannelSet::mono() } }), "mono is supported");
    for (const auto* id : { ParamID::warmth, ParamID::glue, ParamID::width, ParamID::monoBass })
        setValue (mono, id, 150.0f);
    mono.prepareToPlay (48000.0, 512);
    juce::AudioBuffer<float> single (1, 512);
    single.clear();
    single.setSample (0, 0, 0.5f);
    juce::MidiBuffer noMidi;
    mono.processBlock (single, noMidi);
    check (single.getMagnitude (0, 512) > 0.1f && single.getMagnitude (0, 512) < 1.0f, "every section works in mono");

    setValue (restored, ParamID::glue, 60.0f);
    setValue (restored, ParamID::eqOn, 1.0f);

    // Loud material, so the picture of the editor shows live meters.
    setValue (restored, ParamID::loudness, 8.0f);
    restored.setRateAndBufferSizeDetails (48000.0, 512); // a DAW does this before preparing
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

    restored.assistant.chooseTemplate (5);
    const std::unique_ptr<juce::AudioProcessorEditor> editor (restored.createEditor());
    check (editor != nullptr && editor->getWidth() > 0, "editor opens");
    playUntil (restored, [n = 0]() mutable { return ++n == 200; });
    check (restored.output.wanted.load(), "the spectrum is fed only while the window is open");

    if (argc > 2)
    {
        const auto file = juce::File::getCurrentWorkingDirectory().getChildFile (argv[2]);
        file.deleteFile();
        juce::FileOutputStream stream (file);
        juce::PNGImageFormat().writeImageToStream (
            editor->createComponentSnapshot (editor->getLocalBounds(), true, 2.0f), stream);
    }

    // What the open window costs: the spectrum (15 times a second) is by far its biggest job.
    {
        const auto area = editor->getLocalBounds().withTrimmedTop (330).withTrimmedRight (310);
        const auto now = [] { return juce::Time::getMillisecondCounterHiRes(); };
        juce::Image canvas (juce::Image::ARGB, 2 * area.getWidth(), 2 * area.getHeight(), true);
        double working = 0.0, drawing = 0.0;
        for (int i = 0; i < 30; ++i)
        {
            processConstant (restored);
            const auto start = now();
            static_cast<EndstageEditor*> (editor.get())->timerCallback();
            static_cast<EndstageEditor*> (editor.get())->timerCallback();
            const auto middle = now();
            {
                juce::Graphics g (canvas);
                g.addTransform (juce::AffineTransform::translation (-area.getPosition().toFloat()).scaled (2.0f));
                g.reduceClipRegion (area);
                editor->paint (g);
            }
            working += (middle - start) / 30.0;
            drawing += (now() - middle) / 30.0;
        }
        std::printf ("      window, per spectrum frame: %.2f ms working, %.2f ms drawing: %.1f%% of one core\n", working, drawing, (working + drawing) * 1.5);
        check (working + drawing < 20.0, "the open window keeps up easily");
    }

    std::printf ("%d failure(s)\n", failures);
    return failures == 0 ? 0 : 1;
}
