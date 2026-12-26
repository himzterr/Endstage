#pragma once

#include "Common.h"

#include <functional>

namespace endstage
{

/** A value that ramps linearly to each new target, so knob moves never click.

    Mostly used as a gain, but skip() works for any setting that needs smoothing.
*/
class SmoothedGain
{
public:
    void prepare (double sampleRate, double rampSeconds = 0.02) noexcept
    {
        rampLength = std::max (1, static_cast<int> (sampleRate * rampSeconds));
        finish();
    }

    /** Jumps straight to the target, without a ramp. */
    void finish() noexcept
    {
        current = target;
        remaining = 0;
    }

    float value() const noexcept { return current; }
    bool isMoving() const noexcept { return remaining > 0; }

    /** True when settled on exactly this value. */
    bool restsAt (float v) const noexcept { return remaining == 0 && std::equal_to<> {} (current, v); }

    /** Moves along the ramp and returns the new value. */
    float skip (int numSamples) noexcept
    {
        const auto moved = std::min (remaining, numSamples);
        remaining -= moved;
        current = remaining == 0 ? target : current + step * static_cast<float> (moved);
        return current;
    }

    void setTarget (float gain) noexcept
    {
        if (std::equal_to<> {} (gain, target))
            return;

        target = gain;
        remaining = rampLength;
        step = (target - current) / static_cast<float> (rampLength);
    }

    void process (float* const* channels, int numChannels, int numSamples) noexcept
    {
        const auto numRamped = std::min (remaining, numSamples);

        if (numRamped > 0)
        {
            for (int ch = 0; ch < numChannels; ++ch)
                for (int i = 0; i < numRamped; ++i)
                    channels[ch][i] *= current + step * static_cast<float> (i + 1);

            skip (numRamped);
        }

        if (numRamped == numSamples || std::equal_to<> {} (current, 1.0f))
            return;

        for (int ch = 0; ch < numChannels; ++ch)
            for (int i = numRamped; i < numSamples; ++i)
                channels[ch][i] *= current;
    }

private:
    float current = 1.0f, target = 1.0f, step = 0.0f;
    int rampLength = 1, remaining = 0;
};

} // namespace endstage
