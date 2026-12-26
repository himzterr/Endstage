#pragma once

#include <algorithm>
#include <cmath>
#include <functional>

namespace endstage
{

inline float decibelsToGain (float decibels) noexcept
{
    return std::pow (10.0f, decibels * 0.05f);
}

/** A gain that ramps linearly to each new target, so knob moves never click. */
class SmoothedGain
{
public:
    void prepare (double sampleRate, double rampSeconds = 0.02) noexcept
    {
        rampLength = std::max (1, static_cast<int> (sampleRate * rampSeconds));
        reset (target);
    }

    /** Jumps straight to a gain, without a ramp. */
    void reset (float gain) noexcept
    {
        current = target = gain;
        remaining = 0;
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

            remaining -= numRamped;
            current = remaining == 0 ? target
                                     : current + step * static_cast<float> (numRamped);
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
