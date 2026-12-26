#include "Assistant.h"
#include "ParameterIDs.h"

namespace
{
// Saved in projects and presets, by name so that lists can be reordered.
const juce::Identifier templateKey { "template" }, targetKey { "target" }, customLufsKey { "customLufs" };

template <typename List>
size_t indexOf (const List& list, const juce::String& name)
{
    for (size_t i = 0; i < list.size(); ++i)
        if (name == list[i].name)
            return i;
    return 0;
}
} // namespace

Assistant::Assistant (juce::AudioProcessorValueTreeState& s, std::function<endstage::Settings()> currentSettings)
    : state (s), settings (std::move (currentSettings))
{
}

Assistant::~Assistant()
{
    stopTimer();
    cancelled = true;
    worker.removeAllJobs (true, -1);
}

void Assistant::prepare (double sampleRate)
{
    const std::lock_guard lock (bufferLock);
    recording = Recording::idle;
    rate = sampleRate;
    left.assign (static_cast<size_t> (rate * secondsNeeded), 0.0f);
    right.assign (left.size(), 0.0f);
}

void Assistant::capture (const float* const* input, int numChannels, int numSamples) noexcept
{
    if (recording.load (std::memory_order_acquire) != Recording::active || numChannels < 1)
        return;

    float loudest = 0.0f;
    for (int ch = 0; ch < numChannels; ++ch)
        for (int i = 0; i < numSamples; ++i)
            loudest = std::max (loudest, std::abs (input[ch][i]));

    if (! (loudest > 0.003f && std::isfinite (loudest)))
        return;

    const auto start = recorded.load (std::memory_order_relaxed);
    const auto count = std::min (static_cast<size_t> (numSamples), left.size() - std::min (start, left.size()));
    for (size_t i = 0; i < count; ++i)
    {
        const auto l = input[0][i], r = input[numChannels > 1 ? 1 : 0][i];
        left[start + i] = std::isfinite (l) ? l : 0.0f;
        right[start + i] = std::isfinite (r) ? r : 0.0f;
    }

    recordedChannels.store (std::min (numChannels, 2), std::memory_order_relaxed);
    recorded.store (start + count, std::memory_order_relaxed);

    if (start + count >= left.size())
    {
        auto expected = Recording::active;
        recording.compare_exchange_strong (expected, Recording::full, std::memory_order_release);
    }
}

void Assistant::toggleListening()
{
    if (status == Status::working)
        return;

    if (isListening())
    {
        recording = Recording::idle;
        status = Status::ready;
        stopTimer();
        return;
    }

    recorded = 0;
    recording = Recording::active;
    status = Status::listening;
    startTimerHz (15);
}

void Assistant::timerCallback()
{
    if (isListening())
    {
        const auto now = recording.load (std::memory_order_acquire);

        if (now == Recording::active)
            return;

        if (now == Recording::idle) // the audio settings changed while listening
        {
            status = Status::ready;
            stopTimer();
            return;
        }

        {
            const std::lock_guard lock (bufferLock);
            heard = std::make_shared<const endstage::analysis::Audio> (
                endstage::analysis::Audio { left, right, rate, recordedChannels.load() });
            recording = Recording::idle;
        }

        rememberForUndo();
        solve (true);
        return;
    }

    if (status == Status::working && finished.load (std::memory_order_acquire))
    {
        if (std::exchange (solveAgain, false))
        {
            status = Status::ready;
            solve (std::exchange (toneAgain, false) || result.toneIncluded);
            return;
        }

        apply (result);
        status = Status::done;
        stopTimer();
    }
}

void Assistant::solve (bool includeTone)
{
    if (status == Status::working) // something changed meanwhile: finish, then start over
    {
        solveAgain = true;
        toneAgain = toneAgain || includeTone;
        return;
    }

    if (heard == nullptr)
        return;

    status = Status::working;
    finished = false;
    startTimerHz (15);

    worker.addJob ([this, includeTone, audio = heard, now = settings(), wanted = endstage::templates[currentTemplate()], lufs = targetLufs()]() mutable
    {
        namespace analysis = endstage::analysis;
        Result r { .toneIncluded = includeTone };
        r.inputDb = now.inputDb = analysis::suggestInput (analysis::measureLoudness (*audio));

        if (includeTone)
        {
            r.tone = analysis::suggestTone (analysis::measureTone (*audio), wanted);
            now.eq.on = true;
            now.eq.lowDb = r.tone.lowDb;
            now.eq.midDb = r.tone.midDb;
            now.eq.midHz = r.tone.midHz;
            now.eq.highDb = r.tone.highDb;
        }

        r.loudness = analysis::suggestLoudness (*audio, now, lufs, [this] { return cancelled.load(); });
        result = r;
        finished.store (true, std::memory_order_release);
    });
}

void Assistant::apply (const Result& r)
{
    set (ParamID::input, r.inputDb);
    set (ParamID::loudness, r.loudness.loudnessDb);

    if (r.toneIncluded)
    {
        set (ParamID::eqOn, 1.0f);
        set (ParamID::low, r.tone.lowDb);
        set (ParamID::mid, r.tone.midDb);
        set (ParamID::midFreq, r.tone.midHz);
        set (ParamID::high, r.tone.highDb);
    }
}

juce::String Assistant::message() const
{
    if (isListening())
    {
        const auto percent = left.empty() ? 0 : juce::roundToInt (100.0 * static_cast<double> (recorded.load()) / static_cast<double> (left.size()));
        return percent == 0 ? juce::String ("Play the loudest part of your track.") : "Listening: " + juce::String (percent) + "%. Keep playing.";
    }

    if (status == Status::working)
        return "Working out the settings.";

    if (status == Status::done)
    {
        const auto got = juce::String (result.loudness.lufs, 1);
        if (result.loudness.lufs < targetLufs() - 0.5f)
            return "This part only reaches " + got + " LUFS at full Loudness. Try more Soft Clip, or a quieter target.";
        if (result.loudness.lufs > targetLufs() + 0.5f)
            return "This part is " + got + " LUFS, already louder than the target. Turn Input down if you want it quieter.";
        return "Set to " + got + " LUFS for that part. Play the whole song to read its final loudness.";
    }

    return "Choose a genre and where it is going, then press Analyse and play the loudest part.";
}

size_t Assistant::currentTemplate() const { return indexOf (endstage::templates, state.state[templateKey].toString()); }
size_t Assistant::currentTarget() const { return indexOf (endstage::targets, state.state[targetKey].toString()); }

void Assistant::chooseTemplate (size_t index)
{
    rememberForUndo();
    const auto& t = endstage::templates[index];
    state.state.setProperty (templateKey, t.name, nullptr);

    set (ParamID::glueOn, 1.0f);
    set (ParamID::glue, 100.0f * t.glue);
    set (ParamID::glueMix, 100.0f);
    set (ParamID::warmthOn, 1.0f);
    set (ParamID::warmth, 100.0f * t.warmth);
    set (ParamID::warmthType, t.type == endstage::Warmth::Type::tube ? 1.0f : 0.0f);
    set (ParamID::widthOn, 1.0f);
    set (ParamID::width, 100.0f * t.width);
    set (ParamID::monoBass, t.monoBassHz); // 0 lands on the knob's lowest position, which is "off"
    set (ParamID::lowCut, t.lowCutHz);
    set (ParamID::softClip, 100.0f * t.softClip);

    if (heard == nullptr)
        set (ParamID::loudness, t.loudnessDb);
    else
        solve (true);
}

void Assistant::chooseTarget (size_t index)
{
    rememberForUndo();
    state.state.setProperty (targetKey, endstage::targets[index].name, nullptr);

    if (index != endstage::customTarget)
        set (ParamID::ceiling, endstage::targets[index].ceilingDb);

    solve (false);
}

float Assistant::targetLufs() const
{
    const auto index = currentTarget();
    return index == endstage::customTarget ? static_cast<float> (state.state.getProperty (customLufsKey, endstage::targets[index].lufs))
                                           : endstage::targets[index].lufs;
}

void Assistant::setCustomLufs (float lufs)
{
    state.state.setProperty (customLufsKey, juce::jlimit (-24.0f, -6.0f, lufs), nullptr);
    solve (false);
}

void Assistant::set (const char* parameterID, float value)
{
    auto* p = state.getParameter (parameterID);
    p->beginChangeGesture();
    p->setValueNotifyingHost (p->convertTo0to1 (value));
    p->endChangeGesture();
}

void Assistant::rememberForUndo() { previous = state.copyState(); }

/** Swaps in a whole set of settings, but leaves Bypass as the user has it. */
void Assistant::replaceSettings (juce::ValueTree tree)
{
    if (auto child = tree.getChildWithProperty ("id", ParamID::bypass); child.isValid())
        child.setProperty ("value", state.getRawParameterValue (ParamID::bypass)->load(), nullptr);

    state.replaceState (tree);

    if (status == Status::done)
        status = Status::ready;
}

void Assistant::undo()
{
    if (! canUndo() || isBusy())
        return;

    const auto now = state.copyState(); // so pressing it again redoes
    replaceSettings (previous);
    previous = now;
}

juce::File Assistant::presetFolder()
{
    auto base = juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory);
   #if JUCE_MAC
    base = base.getChildFile ("Application Support");
   #endif
    return base.getChildFile ("Endstage/Presets");
}

bool Assistant::savePreset (const juce::File& file) const
{
    const auto xml = state.copyState().createXml();
    return xml != nullptr && file.getParentDirectory().createDirectory() && xml->writeTo (file);
}

bool Assistant::loadPreset (const juce::File& file)
{
    const auto xml = juce::parseXML (file);
    if (xml == nullptr || ! xml->hasTagName (state.state.getType()) || isBusy())
        return false;

    rememberForUndo();
    replaceSettings (juce::ValueTree::fromXml (*xml));
    return true;
}
