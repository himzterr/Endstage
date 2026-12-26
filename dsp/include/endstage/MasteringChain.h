#pragma once

#include "Equaliser.h"
#include "Glue.h"
#include "Limiter.h"
#include "LoudnessMeter.h"
#include "SoftClipper.h"
#include "VolumeMatch.h"
#include "Warmth.h"
#include "Width.h"

namespace endstage
{

/** In the order the audio meets them. The defaults change nothing. */
struct Settings
{
    float inputDb = 0.0f;
    Equaliser::Settings eq {};
    Glue::Settings glue {};
    Warmth::Settings warmth {};
    Width::Settings width {};
    float softClip = 0.0f;   ///< 0 is off; 1 clips right at the ceiling
    float loudnessDb = 0.0f; ///< gain into the clipper and limiter
    float ceilingDb = -1.0f; ///< highest true peak allowed out
    bool bypassed = false;
    bool matchVolume = false; ///< for comparing with bypass: turns the louder of the two down
};

/** The whole signal path. Knows nothing about plugins or JUCE. */
class MasteringChain
{
public:
    /** Allocates; everything else here is safe on the audio thread. */
    void prepare (double sampleRate, const Settings& settings)
    {
        equaliser.prepare (sampleRate, settings.eq);
        glue.prepare (sampleRate, settings.glue);
        warmth.prepare (sampleRate, settings.warmth);
        width.prepare (sampleRate, settings.width);
        clipper.prepare();
        limiter.prepare (sampleRate);
        meter.prepare (sampleRate);
        match.prepare (sampleRate);

        for (auto& d : dryDelays)
            d.prepare (latency());

        for (auto* g : { &input, &loudness, &ceiling, &clipLevel, &clipAmount, &wetMix })
            g->prepare (sampleRate);

        setTargets (settings);
        for (auto* g : { &input, &loudness, &ceiling, &clipLevel, &clipAmount, &wetMix })
            g->finish();
    }

    int latency() const noexcept { return Warmth::latency + SoftClipper::latency + limiter.latency(); }

    void process (float* const* io, int numChannels, int numSamples, const Settings& settings) noexcept
    {
        setTargets (settings);
        numChannels = std::min (numChannels, maxChannels);
        lowestGain = 1.0f;
        strongestGlue = 0.0f;

        for (int start = 0; start < numSamples; start += chunkSize)
        {
            std::array<float*, maxChannels> chunk {};
            for (int ch = 0; ch < numChannels; ++ch)
                chunk[static_cast<size_t> (ch)] = io[ch] + start;

            processChunk (chunk.data(), numChannels, std::min (chunkSize, numSamples - start), settings);
        }
    }

    void resetMeter() noexcept { meter.reset(); }

    const LoudnessMeter::Readings& loudnessReadings() const noexcept { return meter.get(); }

    /** The strongest limiting during the last process call, as a gain of 1 or less. */
    float limiterGain() const noexcept { return lowestGain; }

    /** The strongest glue compression during the last process call, in dB. */
    float glueReductionDb() const noexcept { return strongestGlue; }

private:
    void setTargets (const Settings& s) noexcept
    {
        equaliser.setTargets (s.eq);
        glue.setTargets (s.glue);
        warmth.setTargets (s.warmth);
        width.setTargets (s.width);
        input.setTarget (decibelsToGain (s.inputDb));
        loudness.setTarget (decibelsToGain (s.loudnessDb));
        ceiling.setTarget (decibelsToGain (s.ceilingDb));
        clipLevel.setTarget (decibelsToGain (s.ceilingDb + 6.0f * (1.0f - s.softClip)));
        clipAmount.setTarget (s.softClip > 0.0f ? 1.0f : 0.0f);
        wetMix.setTarget (s.bypassed ? 0.0f : 1.0f);
    }

    void processChunk (float* const* io, int numChannels, int numSamples, const Settings& settings) noexcept
    {
        std::array<std::array<float, chunkSize>, maxChannels> dry;
        std::array<float*, maxChannels> dryPointers { dry[0].data(), dry[1].data() };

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
        equaliser.process (io, numChannels, numSamples);
        strongestGlue = std::max (strongestGlue, glue.process (io, numChannels, numSamples));
        warmth.process (io, numChannels, numSamples);
        width.process (io, numChannels, numSamples);
        loudness.process (io, numChannels, numSamples);
        clipper.process (io, numChannels, numSamples, clipLevel.skip (numSamples), clipAmount.skip (numSamples));
        lowestGain = std::min (lowestGain, limiter.process (io, numChannels, numSamples, ceiling.skip (numSamples)));

        // Measured before volume matching, so the readings stay true during a comparison.
        if (! settings.bypassed)
            meter.process (io, numChannels, numSamples);
        else
            meter.process (dryPointers.data(), numChannels, numSamples);

        match.process (dryPointers.data(), io, numChannels, numSamples, settings.matchVolume);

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
    }

    SmoothedGain input, loudness, ceiling, clipLevel, clipAmount, wetMix;
    Equaliser equaliser;
    Glue glue;
    Warmth warmth;
    Width width;
    SoftClipper clipper;
    Limiter limiter;
    LoudnessMeter meter;
    VolumeMatch match;
    std::array<Delay, maxChannels> dryDelays;
    float lowestGain = 1.0f, strongestGlue = 0.0f;
};

} // namespace endstage
