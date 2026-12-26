#pragma once

#include "Limiter.h"
#include "LoudnessMeter.h"
#include "SmoothedGain.h"
#include "SoftClipper.h"

namespace endstage
{

struct Settings
{
    float inputDb = 0.0f;
    float softClip = 0.0f;   ///< 0 is off; 1 clips right at the ceiling
    float loudnessDb = 0.0f; ///< gain into the clipper and limiter
    float ceilingDb = -1.0f; ///< highest true peak allowed out
    bool bypassed = false;
};

/** The whole signal path. Knows nothing about plugins or JUCE. */
class MasteringChain
{
public:
    /** Allocates; everything else here is safe on the audio thread. */
    void prepare (double sampleRate, const Settings& settings)
    {
        clipper.prepare();
        limiter.prepare (sampleRate);
        meter.prepare (sampleRate);

        for (auto& d : dryDelays)
            d.prepare (latency());

        for (auto* g : { &input, &loudness, &ceiling, &clipLevel, &clipAmount, &wetMix })
            g->prepare (sampleRate);

        setTargets (settings);
        for (auto* g : { &input, &loudness, &ceiling, &clipLevel, &clipAmount, &wetMix })
            g->finish();
    }

    int latency() const noexcept { return SoftClipper::latency + limiter.latency(); }

    void process (float* const* io, int numChannels, int numSamples, const Settings& settings) noexcept
    {
        setTargets (settings);
        numChannels = std::min (numChannels, maxChannels);
        lowestGain = 1.0f;

        for (int start = 0; start < numSamples; start += chunkSize)
        {
            std::array<float*, maxChannels> chunk {};
            for (int ch = 0; ch < numChannels; ++ch)
                chunk[static_cast<size_t> (ch)] = io[ch] + start;

            processChunk (chunk.data(), numChannels, std::min (chunkSize, numSamples - start));
        }
    }

    void resetMeter() noexcept { meter.reset(); }

    const LoudnessMeter::Readings& loudnessReadings() const noexcept { return meter.get(); }

    /** The strongest limiting during the last process call, as a gain of 1 or less. */
    float limiterGain() const noexcept { return lowestGain; }

private:
    void setTargets (const Settings& s) noexcept
    {
        input.setTarget (decibelsToGain (s.inputDb));
        loudness.setTarget (decibelsToGain (s.loudnessDb));
        ceiling.setTarget (decibelsToGain (s.ceilingDb));
        clipLevel.setTarget (decibelsToGain (s.ceilingDb + 6.0f * (1.0f - s.softClip)));
        clipAmount.setTarget (s.softClip > 0.0f ? 1.0f : 0.0f);
        wetMix.setTarget (s.bypassed ? 0.0f : 1.0f);
    }

    void processChunk (float* const* io, int numChannels, int numSamples) noexcept
    {
        std::array<std::array<float, chunkSize>, maxChannels> dry;

        for (int ch = 0; ch < numChannels; ++ch)
        {
            // One bad sample from another plugin must not silence us until the next restart.
            for (int i = 0; i < numSamples; ++i)
                if (! std::isfinite (io[ch][i]))
                    io[ch][i] = 0.0f;

            auto& d = dry[static_cast<size_t> (ch)];
            std::copy_n (io[ch], numSamples, d.data());
            dryDelays[static_cast<size_t> (ch)].process (d.data(), numSamples);
        }

        input.process (io, numChannels, numSamples);
        loudness.process (io, numChannels, numSamples);
        clipper.process (io, numChannels, numSamples, clipLevel.skip (numSamples), clipAmount.skip (numSamples));
        lowestGain = std::min (lowestGain, limiter.process (io, numChannels, numSamples, ceiling.skip (numSamples)));

        // Bypass fades to the equally delayed original, so it never clicks or shifts in time.
        const auto from = wetMix.value();
        const auto to = wetMix.skip (numSamples);

        if (from < 1.0f || to < 1.0f)
            for (int ch = 0; ch < numChannels; ++ch)
                for (int i = 0; i < numSamples; ++i)
                {
                    const auto original = dry[static_cast<size_t> (ch)][static_cast<size_t> (i)];
                    const auto wet = from + (to - from) * static_cast<float> (i + 1) / static_cast<float> (numSamples);
                    io[ch][i] = original + wet * (io[ch][i] - original);
                }

        meter.process (io, numChannels, numSamples);
    }

    SmoothedGain input, loudness, ceiling, clipLevel, clipAmount, wetMix;
    SoftClipper clipper;
    Limiter limiter;
    LoudnessMeter meter;
    std::array<Delay, maxChannels> dryDelays;
    float lowestGain = 1.0f;
};

} // namespace endstage
