#pragma once

#include <endstage/Analysis.h>
#include <juce_audio_utils/juce_audio_utils.h>

#include <mutex>

/** Analyse, genre templates, streaming targets, presets and undo: everything that moves knobs for the user.

    Apart from prepare() and capture(), call this only on the message thread.
*/
class Assistant final : private juce::Timer
{
public:
    Assistant (juce::AudioProcessorValueTreeState&, std::function<endstage::Settings()> currentSettings);
    ~Assistant() override;

    static constexpr double secondsNeeded = 10.0;

    void prepare (double sampleRate);

    /** Audio thread. Remembers the incoming audio while listening; skips silence. */
    void capture (const float* const* input, int numChannels, int numSamples) noexcept;

    /** Starts listening, or stops if already listening. */
    void toggleListening();
    bool isListening() const noexcept { return status == Status::listening; }
    bool isBusy() const noexcept { return isListening() || status == Status::working; }
    juce::String message() const;

    size_t currentTemplate() const;
    void chooseTemplate (size_t index);

    size_t currentTarget() const;
    void chooseTarget (size_t index);
    float targetLufs() const;
    void setCustomLufs (float);

    bool canUndo() const noexcept { return previous.isValid(); }
    void undo();

    static juce::File presetFolder();
    bool savePreset (const juce::File&) const;
    bool loadPreset (const juce::File&);

private:
    enum class Status { ready, listening, working, done };
    enum class Recording { idle, active, full };

    struct Result
    {
        bool toneIncluded = false;
        endstage::analysis::ToneSuggestion tone;
        float inputDb = 0.0f;
        endstage::analysis::LoudnessSuggestion loudness;
    };

    void timerCallback() override;
    void solve (bool includeTone);
    void apply (const Result&);
    void set (const char* parameterID, float value);
    void rememberForUndo();
    void replaceSettings (juce::ValueTree);

    juce::AudioProcessorValueTreeState& state;
    std::function<endstage::Settings()> settings;

    std::mutex bufferLock; // never taken on the audio thread
    std::vector<float> left, right;
    double rate = 48000.0;
    std::atomic<Recording> recording { Recording::idle };
    std::atomic<size_t> recorded { 0 };
    std::atomic<int> recordedChannels { 2 };

    std::shared_ptr<const endstage::analysis::Audio> heard;
    Status status = Status::ready;
    Result result;
    bool solveAgain = false, toneAgain = false;
    std::atomic<bool> finished { false }, cancelled { false };
    juce::ValueTree previous;
    juce::ThreadPool worker { juce::ThreadPoolOptions{}.withNumberOfThreads (1) };
};
