#pragma once

#include "Interpolator.h"

namespace endstage
{

/** Stereo-linked look-ahead limiter that reacts to true (between-sample) peaks.

    Structure after Geraint Luff's "Designing a straightforward limiter": the gain each peak
    needs is held by a sliding minimum, released, then smoothed by box filters that are shorter
    than the hold. The smoothed gain therefore always reaches the needed value in time.
*/
class Limiter
{
public:
    void prepare (double sampleRate)
    {
        const auto half = std::max (2, static_cast<int> (std::lround (sampleRate * 0.00125)));
        boxes[0].prepare (half);
        boxes[1].prepare (half);
        lookahead = 2 * half - 1;

        // Two extra samples cover peaks that fall between neighbouring samples.
        minimum.prepare (lookahead + 2);

        for (auto& c : channels)
        {
            c.interpolator.prepare();
            c.delay.prepare (latency());
        }

        fastRelease = slew (sampleRate, 0.05);
        slowRelease = slew (sampleRate, 0.5);
        slowAttack = slew (sampleRate, 0.04);
        fast = slow = 1.0;
    }

    int latency() const noexcept { return PeakInterpolator::latency + lookahead; }

    /** Returns the lowest gain applied. */
    float process (float* const* io, int numChannels, int numSamples, float ceiling) noexcept
    {
        std::array<float, chunkSize> gains {};
        PeakInterpolator::Phases phases;

        for (int ch = 0; ch < numChannels; ++ch)
        {
            auto& c = channels[static_cast<size_t> (ch)];
            c.interpolator.process (io[ch], numSamples, phases);
            accumulatePeaks (phases, gains.data(), numSamples);
            c.delay.process (io[ch], numSamples);
        }

        // 0.3 dB of margin for what 4x detection cannot see.
        const auto target = ceiling * 0.966f;
        auto lowest = 1.0f;

        for (size_t i = 0; i < static_cast<size_t> (numSamples); ++i)
        {
            const auto held = static_cast<double> (
                minimum.process (gains[i] > target ? target / gains[i] : 1.0f));

            // The fast stage follows every peak. The slow stage sinks only under sustained
            // limiting and then recovers gently, which avoids pumping and bass distortion.
            fast = std::min (held, release (fast, held, fastRelease));
            slow = held < slow ? slow + (held - slow) * slowAttack : release (slow, held, slowRelease);

            gains[i] = static_cast<float> (boxes[1].process (boxes[0].process (std::min (fast, slow))));
            lowest = std::min (lowest, gains[i]);
        }

        if (lowest < 1.0f)
            for (int ch = 0; ch < numChannels; ++ch)
                for (int i = 0; i < numSamples; ++i)
                    io[ch][i] *= gains[static_cast<size_t> (i)];

        return lowest;
    }

private:
    static double slew (double sampleRate, double seconds) noexcept
    {
        return 1.0 - std::exp (-1.0 / (sampleRate * seconds));
    }

    static double release (double value, double towards, double amount) noexcept
    {
        const auto next = value + (towards - value) * amount;
        return next > 0.999999 ? 1.0 : next; // finish exactly, so idle audio is untouched
    }

    /** The lowest of the last `length` values. */
    class SlidingMinimum
    {
    public:
        void prepare (int windowLength)
        {
            length = static_cast<unsigned> (windowLength);
            size_t size = 1;
            while (size < static_cast<size_t> (windowLength) + 1)
                size *= 2;
            entries.assign (size, {});
            mask = static_cast<unsigned> (size - 1);
            first = last = now = 0;
        }

        float process (float value) noexcept
        {
            while (first != last && entries[(last - 1) & mask].value >= value)
                --last;

            entries[last++ & mask] = { value, now };

            if (now - entries[first & mask].time >= length)
                ++first;

            ++now;
            return entries[first & mask].value;
        }

    private:
        struct Entry { float value = 1.0f; unsigned time = 0; };
        std::vector<Entry> entries;
        unsigned length = 1, mask = 0, first = 0, last = 0, now = 0; // wrap-around is harmless
    };

    /** Moving average, starting from a steady 1. */
    class Box
    {
    public:
        void prepare (int length)
        {
            values.assign (static_cast<size_t> (length), 1.0);
            sum = length;
            scale = 1.0 / length;
            position = 0;
        }

        double process (double value) noexcept
        {
            sum += value - values[position];
            values[position] = value;
            if (++position == values.size())
                position = 0;
            return sum * scale;
        }

    private:
        std::vector<double> values;
        double sum = 0.0, scale = 1.0;
        size_t position = 0;
    };

    struct Channel
    {
        PeakInterpolator interpolator;
        Delay delay;
    };

    std::array<Channel, maxChannels> channels;
    std::array<Box, 2> boxes;
    SlidingMinimum minimum;
    int lookahead = 0;
    double fast = 1.0, slow = 1.0, fastRelease = 0.0, slowRelease = 0.0, slowAttack = 0.0;
};

} // namespace endstage
