#pragma once

#include "Filters.h"

namespace endstage
{

/** A gentle stereo-linked bus compressor.

    It listens to the mix with the deep bass turned down, so kicks do not pump everything else.
    The level is examined every 8 samples and the gain drawn as straight lines in between, which
    saves most of the work and is far finer than its fastest reaction time.
*/
class Glue
{
public:
    struct Settings
    {
        bool on = true;
        float amount = 0.0f; ///< 0 to 1: lowers the threshold and raises the ratio, up to 2:1
        float mix = 1.0f;    ///< 1 is fully compressed; less blends in the original
    };

    void prepare (double newSampleRate, const Settings& s) noexcept
    {
        sampleRate = newSampleRate;
        const auto smoothing = [&] (double seconds)
        {
            return static_cast<float> (1.0 - std::exp (-interval / (seconds * sampleRate)));
        };
        averaging = smoothing (0.005);
        fast = { smoothing (0.015), smoothing (0.12) };
        slow = { smoothing (0.3), smoothing (1.2) };

        amount.prepare (sampleRate, 0.05);
        mix.prepare (sampleRate, 0.05);
        setTargets (s);
        amount.finish();
        mix.finish();
        rest();
    }

    void setTargets (const Settings& s) noexcept
    {
        amount.setTarget (s.on ? s.amount : 0.0f);
        mix.setTarget (s.mix);
    }

    /** Returns the strongest gain reduction in this chunk, in dB. */
    float process (float* const* io, int numChannels, int numSamples) noexcept
    {
        if (amount.restsAt (0.0f) && std::equal_to<> {} (gain, 1.0f) && std::equal_to<> {} (step, 0.0f))
        {
            if (! resting)
                rest();
            return 0.0f;
        }

        resting = false;

        std::array<std::array<float, chunkSize>, maxChannels> heard;
        std::array<float*, maxChannels> heardChannels { heard[0].data(), heard[1].data() };
        for (int ch = 0; ch < numChannels; ++ch)
            std::copy_n (io[ch], numSamples, heardChannels[static_cast<size_t> (ch)]);
        bassFilter.process (heardChannels.data(), numChannels, numSamples);

        float strongest = 0.0f;

        for (int i = 0; i < numSamples; ++i)
        {
            gain += step;

            for (int ch = 0; ch < numChannels; ++ch)
            {
                const auto v = heardChannels[static_cast<size_t> (ch)][i];
                power += v * v;
                io[ch][i] *= gain;
            }

            if (++counted == interval)
            {
                strongest = std::max (strongest, update (power / static_cast<float> (interval * numChannels)));
                counted = 0;
                power = 0.0f;
            }
        }

        return strongest;
    }

private:
    static constexpr int interval = 8;

    struct Speed { float attack, release; };

    static float follow (float value, float target, Speed speed) noexcept
    {
        return value + (target - value) * (target > value ? speed.attack : speed.release);
    }

    /** dB above the threshold, bending in gradually over 12 dB. */
    static float overshoot (float level, float threshold) noexcept
    {
        constexpr float knee = 12.0f;
        const auto over = level - threshold + 0.5f * knee;
        return over <= 0.0f ? 0.0f : over >= knee ? over - 0.5f * knee : over * over / (2.0f * knee);
    }

    float update (float newPower) noexcept
    {
        average += averaging * (newPower - average);
        const auto level = 10.0f * std::log10 (average + 1.0e-12f) + 3.0f; // a full-scale sine reads 0 dB

        const auto a = amount.skip (interval);
        const auto threshold = -10.0f - 16.0f * a;
        const auto slope = 0.5f * a;

        // The quick envelope catches beats; the slow one holds steady through dense music.
        const auto over = overshoot (level, threshold);
        quickly = follow (quickly, over, fast);
        slowly = follow (slowly, over, slow);
        const auto reduction = slope * std::max (quickly, slowly);

        // Make-up gain keeps a typical mix, around -12 dB, at the same loudness.
        const auto makeUp = slope * overshoot (-12.0f, threshold);
        const auto wet = mix.skip (interval);
        const auto next = 1.0f + wet * (decibelsToGain (makeUp - reduction) - 1.0f);

        gain = goal;
        goal = next;
        step = (goal - gain) / static_cast<float> (interval);
        return reduction;
    }

    void rest() noexcept
    {
        bassFilter.reset (design::highPass (sampleRate, 100.0));
        average = quickly = slowly = power = step = 0.0f;
        gain = goal = 1.0f;
        counted = 0;
        resting = true;
    }

    double sampleRate = 48000.0;
    float averaging = 0.0f;
    Speed fast {}, slow {};
    SmoothedGain amount, mix;
    Biquad bassFilter;
    float average = 0.0f, quickly = 0.0f, slowly = 0.0f, power = 0.0f;
    float gain = 1.0f, goal = 1.0f, step = 0.0f;
    int counted = 0;
    bool resting = true;
};

} // namespace endstage
