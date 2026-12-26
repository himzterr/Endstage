#pragma once

#include "Interpolator.h"

namespace endstage
{

/** Rounds off short peaks before the limiter, so the limiter has less to do.

    Only the part being clipped off is oversampled (4x), filtered and subtracted from the
    delayed input. Audio below the knee therefore passes through bit-for-bit, with no filtering.
*/
class SoftClipper
{
    static constexpr int numTaps = 24;

public:
    static constexpr int latency = numTaps - 1;

    void prepare()
    {
        for (auto& c : channels)
        {
            c.interpolator.prepare();
            c.dry.prepare (latency);
            c.decimator.prepare();
            c.silentSamples = numTaps;
        }
    }

    /** @param level   the highest value the clipper lets through
        @param amount  0 for off, 1 for fully on; in between is used to fade
    */
    void process (float* const* io, int numChannels, int numSamples, float level, float amount) noexcept
    {
        for (int ch = 0; ch < numChannels; ++ch)
            processChannel (channels[static_cast<size_t> (ch)], io[ch], numSamples, level, amount);
    }

private:
    struct Channel
    {
        Interpolator<numTaps> interpolator;
        Decimator<numTaps, 4> decimator;
        Delay dry;
        int silentSamples = numTaps;
    };

    /** How much of x is removed: nothing below the knee, a quadratic bend, then a flat top. */
    static float excessOf (float x, float level, float inverseLevel) noexcept
    {
        constexpr float knee = 0.6f;
        const auto a = std::abs (x) * inverseLevel;
        const auto over = std::max (0.0f, a - knee);
        const auto bend = over * over * (0.25f / (1.0f - knee));
        return std::copysign (level * (a > 2.0f - knee ? a - 1.0f : bend), x);
    }

    void processChannel (Channel& c, float* io, int numSamples, float level, float amount) noexcept
    {
        typename Interpolator<numTaps>::Phases phases;
        c.interpolator.process (io, numSamples, phases);
        c.dry.process (io, numSamples);

        float largest = 0.0f;

        if (amount > 0.0f)
        {
            const auto inverseLevel = 1.0f / level;
            for (auto& phase : phases)
                for (size_t i = 0; i < static_cast<size_t> (numSamples); ++i)
                {
                    phase[i] = -amount * excessOf (phase[i], level, inverseLevel);
                    largest = std::max (largest, std::abs (phase[i]));
                }
        }

        if (largest > 0.0f)
            c.silentSamples = 0;
        else if (c.silentSamples >= numTaps)
            return; // nothing clipped recently: the delayed input is already the answer
        else
        {
            c.silentSamples += numSamples;
            for (auto& phase : phases)
                phase.fill (0.0f);
        }

        c.decimator.addTo (io, phases, numSamples);
    }

    std::array<Channel, maxChannels> channels;
};

} // namespace endstage
