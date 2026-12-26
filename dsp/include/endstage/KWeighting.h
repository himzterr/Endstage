#pragma once

#include "Common.h"

#include <array>

namespace endstage
{

/** The loudness filter from ITU-R BS.1770: how strongly people hear each frequency. */
class KWeighting
{
public:
    void prepare (double sampleRate) noexcept
    {
        // The standard gives coefficients for 48 kHz only; these are the matching analogue
        // prototypes, so the curve stays right at every sample rate.
        shelf = makeShelf (sampleRate);
        highPass = makeHighPass (sampleRate);
        reset();
    }

    void reset() noexcept { channels = {}; }

    /** Adds the weighted power of every channel, sample by sample. */
    void addPower (const float* const* input, int numChannels, int numSamples, double* power) noexcept
    {
        for (int ch = 0; ch < numChannels; ++ch)
        {
            auto& c = channels[static_cast<size_t> (ch)];

            for (int i = 0; i < numSamples; ++i)
            {
                const auto weighted = highPass.process (shelf.process (static_cast<double> (input[ch][i]), c.shelf), c.highPass);
                power[i] += weighted * weighted;
            }
        }
    }

private:
    struct State { double s1 = 0.0, s2 = 0.0; };

    struct Filter
    {
        double b0, b1, b2, a1, a2;

        double process (double x, State& s) const noexcept
        {
            const auto y = b0 * x + s.s1;
            s.s1 = b1 * x - a1 * y + s.s2;
            s.s2 = b2 * x - a2 * y;
            return y;
        }
    };

    static Filter makeShelf (double sampleRate) noexcept
    {
        const auto k = std::tan (pi * 1681.974450955533 / sampleRate);
        const auto q = 0.7071752369554196;
        const auto vh = std::pow (10.0, 3.999843853973347 / 20.0);
        const auto vb = std::pow (vh, 0.4996667741545416);
        const auto a0 = 1.0 + k / q + k * k;
        return { (vh + vb * k / q + k * k) / a0, 2.0 * (k * k - vh) / a0, (vh - vb * k / q + k * k) / a0,
                 2.0 * (k * k - 1.0) / a0, (1.0 - k / q + k * k) / a0 };
    }

    static Filter makeHighPass (double sampleRate) noexcept
    {
        const auto k = std::tan (pi * 38.13547087602444 / sampleRate);
        const auto q = 0.5003270373238773;
        const auto a0 = 1.0 + k / q + k * k;
        return { 1.0, -2.0, 1.0, 2.0 * (k * k - 1.0) / a0, (1.0 - k / q + k * k) / a0 };
    }

    struct Channel { State shelf, highPass; };

    Filter shelf {}, highPass {};
    std::array<Channel, maxChannels> channels {};
};

} // namespace endstage
