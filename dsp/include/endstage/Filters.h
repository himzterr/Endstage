#pragma once

#include "SmoothedGain.h"

#include <array>

namespace endstage
{

struct Coefficients
{
    double b0 = 1.0, b1 = 0.0, b2 = 0.0, a1 = 0.0, a2 = 0.0;
};

enum class Shape { bell, lowShelf, highShelf, tilt };

/** Digital filters that follow their analogue originals right up to the frequency limit.

    The usual bilinear design squeezes the top octave. Following M. Vicanek, "Matched Second Order
    Digital Filters", the poles are mapped exactly and the zeros are then chosen so that the response
    is right at 0 Hz, at the filter's own frequency and at the frequency limit.
*/
namespace design
{
    struct Poles { double a1, a2; };

    inline Poles poles (double w, double damping) noexcept
    {
        const auto decay = std::exp (-damping * w);
        const auto turn = damping <= 1.0 ? std::cos (std::sqrt (1.0 - damping * damping) * w)
                                         : std::cosh (std::sqrt (damping * damping - 1.0) * w);
        return { -2.0 * decay * turn, decay * decay };
    }

    /** The analogue filter's power gain at `f` times its own frequency. `a` is the square root of the gain. */
    inline double analoguePower (Shape shape, double f, double a, double q) noexcept
    {
        const auto f2 = f * f;
        const auto square = [] (double v) { return v * v; };

        if (shape == Shape::bell)
            return (square (1.0 - f2) + f2 * square (a / q)) / (square (1.0 - f2) + f2 / square (a * q));

        const auto low = square (a - f2) + a * f2 / (q * q);
        const auto high = square (1.0 - a * f2) + a * f2 / (q * q);

        if (shape == Shape::lowShelf)
            return a * a * low / high;

        return (shape == Shape::tilt ? 1.0 : a * a) * high / low;
    }

    inline Coefficients gainFilter (Shape shape, double sampleRate, double frequency, double decibels, double q) noexcept
    {
        const auto w = 2.0 * pi * std::min (frequency / sampleRate, 0.45);
        const auto a = std::pow (10.0, decibels / 40.0);

        const auto p = shape == Shape::bell     ? poles (w, 0.5 / (a * q))
                     : shape == Shape::lowShelf ? poles (w / std::sqrt (a), 0.5 / q)
                                                : poles (w * std::sqrt (a), 0.5 / q);

        const auto s = std::sin (0.5 * w);
        const auto phi1 = s * s, phi0 = 1.0 - phi1, phi2 = 4.0 * phi0 * phi1;

        const auto rootA0 = 1.0 + p.a1 + p.a2, rootA1 = 1.0 - p.a1 + p.a2;
        const auto denominator = rootA0 * rootA0 * phi0 + rootA1 * rootA1 * phi1 - 4.0 * p.a2 * phi2;

        const auto rootB0 = rootA0 * std::sqrt (analoguePower (shape, 0.0, a, q));
        const auto rootB1 = rootA1 * std::sqrt (analoguePower (shape, pi / w, a, q));
        const auto b2 = (analoguePower (shape, 1.0, a, q) * denominator
                         - rootB0 * rootB0 * phi0 - rootB1 * rootB1 * phi1) / phi2;

        const auto half = 0.5 * (rootB0 + rootB1);
        const auto first = 0.5 * (half + std::sqrt (std::max (0.0, half * half + b2)));
        return { first, 0.5 * (rootB0 - rootB1), -b2 / (4.0 * first), p.a1, p.a2 };
    }

    /** Removes lows at 12 dB per octave, without a bump. */
    inline Coefficients highPass (double sampleRate, double frequency) noexcept
    {
        const auto w = 2.0 * pi * std::min (frequency / sampleRate, 0.45);
        const auto p = poles (w, std::sqrt (0.5));
        const auto f2 = (pi / w) * (pi / w);
        const auto gain = 0.25 * (1.0 - p.a1 + p.a2) * f2 / std::sqrt (1.0 + f2 * f2);
        return { gain, -2.0 * gain, gain, p.a1, p.a2 };
    }
} // namespace design

/** One second-order filter for up to two channels. Double precision keeps low frequencies clean. */
class Biquad
{
public:
    /** Jumps to new coefficients and forgets past audio. */
    void reset (const Coefficients& c) noexcept
    {
        current = c;
        state = {};
    }

    void process (float* const* io, int numChannels, int numSamples) noexcept
    {
        numChannels == 2 ? run<2, false> (io, numSamples, {}) : run<1, false> (io, numSamples, {});
    }

    /** Moves smoothly to new coefficients during this chunk. Safe: anything between two stable filters is stable. */
    void process (float* const* io, int numChannels, int numSamples, const Coefficients& next) noexcept
    {
        const auto r = 1.0 / numSamples;
        const Coefficients step { r * (next.b0 - current.b0), r * (next.b1 - current.b1), r * (next.b2 - current.b2),
                                  r * (next.a1 - current.a1), r * (next.a2 - current.a2) };

        numChannels == 2 ? run<2, true> (io, numSamples, step) : run<1, true> (io, numSamples, step);
        current = next;
    }

private:
    template <size_t channels, bool moving>
    void run (float* const* io, int numSamples, const Coefficients& step) noexcept
    {
        auto c = current;
        auto s = state;

        for (int i = 0; i < numSamples; ++i)
        {
            if constexpr (moving)
            {
                c.b0 += step.b0;
                c.b1 += step.b1;
                c.b2 += step.b2;
                c.a1 += step.a1;
                c.a2 += step.a2;
            }

            for (size_t ch = 0; ch < channels; ++ch)
            {
                const auto x = static_cast<double> (io[ch][i]);
                const auto y = c.b0 * x + s[0][ch];
                s[0][ch] = c.b1 * x - c.a1 * y + s[1][ch];
                s[1][ch] = c.b2 * x - c.a2 * y;
                io[ch][i] = static_cast<float> (y);
            }
        }

        state = s;
    }

    Coefficients current;
    std::array<std::array<double, maxChannels>, 2> state {};
};

inline constexpr double filterGlideSeconds = 0.05;

/** A bell, shelf or tilt that glides to new settings. At 0 dB it does nothing at all. */
class GainBand
{
public:
    GainBand (Shape s, double quality) : shape (s), q (quality) {}

    void prepare (double newSampleRate) noexcept
    {
        sampleRate = newSampleRate;
        decibels.prepare (sampleRate, filterGlideSeconds);
        logFrequency.prepare (sampleRate, filterGlideSeconds);
    }

    void setTarget (float newDecibels, float frequency) noexcept
    {
        decibels.setTarget (newDecibels);
        logFrequency.setTarget (std::log (frequency));
    }

    /** Jumps to the target and forgets past audio. */
    void finish() noexcept
    {
        decibels.finish();
        logFrequency.finish();
        filter.reset (decibels.restsAt (0.0f) ? Coefficients {} : coefficients());
    }

    void process (float* const* io, int numChannels, int numSamples) noexcept
    {
        if (decibels.restsAt (0.0f))
        {
            finish();
            return;
        }

        if (! decibels.isMoving() && ! logFrequency.isMoving())
        {
            filter.process (io, numChannels, numSamples);
            return;
        }

        decibels.skip (numSamples);
        logFrequency.skip (numSamples);
        filter.process (io, numChannels, numSamples, coefficients());
    }

private:
    Coefficients coefficients() const noexcept
    {
        return design::gainFilter (shape, sampleRate, std::exp (static_cast<double> (logFrequency.value())),
                                   static_cast<double> (decibels.value()), q);
    }

    Shape shape;
    double q, sampleRate = 48000.0;
    SmoothedGain decibels, logFrequency;
    Biquad filter;
};

/** A high-pass that can be faded in and out. */
class LowCut
{
public:
    void prepare (double newSampleRate) noexcept
    {
        sampleRate = newSampleRate;
        amount.prepare (sampleRate, filterGlideSeconds);
        logFrequency.prepare (sampleRate, filterGlideSeconds);
    }

    /** 0 Hz turns it off. */
    void setTarget (float frequency) noexcept
    {
        amount.setTarget (frequency > 0.0f ? 1.0f : 0.0f);
        if (frequency > 0.0f)
            logFrequency.setTarget (std::log (frequency));
    }

    void finish() noexcept
    {
        amount.finish();
        logFrequency.finish();
        filter.reset (coefficients());
        active = ! amount.restsAt (0.0f);
    }

    void process (float* const* io, int numChannels, int numSamples) noexcept
    {
        if (amount.restsAt (0.0f))
        {
            active = false;
            return;
        }

        if (! active)
        {
            active = true;
            logFrequency.finish();
            filter.reset (coefficients());
        }

        std::array<std::array<float, chunkSize>, maxChannels> dry;
        const auto fading = amount.isMoving();

        if (fading)
            for (int ch = 0; ch < numChannels; ++ch)
                std::copy_n (io[ch], numSamples, dry[static_cast<size_t> (ch)].data());

        if (logFrequency.isMoving())
        {
            logFrequency.skip (numSamples);
            filter.process (io, numChannels, numSamples, coefficients());
        }
        else
            filter.process (io, numChannels, numSamples);

        if (fading)
        {
            const auto from = amount.value(), to = amount.skip (numSamples);
            for (int ch = 0; ch < numChannels; ++ch)
                for (int i = 0; i < numSamples; ++i)
                {
                    const auto original = dry[static_cast<size_t> (ch)][static_cast<size_t> (i)];
                    const auto wet = from + (to - from) * static_cast<float> (i + 1) / static_cast<float> (numSamples);
                    io[ch][i] = original + wet * (io[ch][i] - original);
                }
        }
    }

private:
    Coefficients coefficients() const noexcept
    {
        return design::highPass (sampleRate, std::exp (static_cast<double> (logFrequency.value())));
    }

    double sampleRate = 48000.0;
    SmoothedGain amount, logFrequency;
    Biquad filter;
    bool active = false;
};

} // namespace endstage
