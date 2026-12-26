#pragma once

#include "Common.h"

#include <array>

namespace endstage
{

inline double besselI0 (double x) noexcept
{
    double sum = 1.0, term = 1.0;
    for (int k = 1; k < 40; ++k)
    {
        term *= (x / (2.0 * k)) * (x / (2.0 * k));
        sum += term;
    }
    return sum;
}

/** A sinc windowed to +/- halfWidth samples. */
inline double windowedSinc (double t, double halfWidth, double beta) noexcept
{
    const auto r = t / halfWidth;
    if (std::abs (r) >= 1.0)
        return 0.0;

    const auto sinc = std::abs (t) < 1.0e-9 ? 1.0 : std::sin (pi * t) / (pi * t);
    return sinc * besselI0 (beta * std::sqrt (1.0 - r * r)) / besselI0 (beta);
}

/** Finds the signal at evenly spaced points between samples (oversampling by `factor`).

    The filter passes the original samples through unchanged, so only the in-between
    phases need computing.
*/
template <int numTaps, int factor = 4>
class Interpolator
{
    static_assert (numTaps % 2 == 0);

public:
    /** Outputs describe the position this many samples before the newest input. */
    static constexpr int latency = numTaps / 2;

    using Phases = std::array<std::array<float, chunkSize>, factor>;

    Interpolator()
    {
        for (size_t p = 1; p < factor; ++p)
        {
            double sum = 0.0;
            std::array<double, numTaps> taps {};

            for (int k = 0; k < numTaps; ++k)
            {
                const auto t = k - (numTaps / 2 - 1) - static_cast<double> (p) / factor;
                sum += taps[static_cast<size_t> (k)] = windowedSinc (t, numTaps / 2, 6.0);
            }

            for (size_t k = 0; k < numTaps; ++k)
                coefficients[p][k] = static_cast<float> (taps[k] / sum);
        }
    }

    void prepare() { history.prepare (numTaps - 1); }

    void process (const float* input, int numSamples, Phases& out) noexcept
    {
        const auto* x = history.push (input, numSamples);
        std::copy_n (x + numTaps / 2 - 1, numSamples, out[0].data());

        for (size_t p = 1; p < factor; ++p)
        {
            auto* y = out[p].data();
            std::fill_n (y, numSamples, 0.0f);

            // Tap-by-tap over the chunk: this order lets the compiler vectorise it.
            for (int k = 0; k < numTaps; ++k)
            {
                const auto c = coefficients[p][static_cast<size_t> (k)];
                for (int i = 0; i < numSamples; ++i)
                    y[i] += c * x[i + k];
            }
        }

        history.advance (numSamples);
    }

private:
    std::array<std::array<float, numTaps>, factor> coefficients {};
    History history;
};

/** The way back from Interpolator: filters out everything above the original range, then adds the
    result to `io`. Together they delay by numTaps - 1 samples.
*/
template <int numTaps, int factor>
class Decimator
{
public:
    static constexpr int latency = numTaps / 2 - 1;

    using Phases = typename Interpolator<numTaps, factor>::Phases;

    Decimator()
    {
        for (size_t p = 1; p < factor; ++p)
        {
            double sum = 0.0;
            std::array<double, numTaps> taps {};

            for (int k = 0; k < numTaps; ++k)
                sum += taps[static_cast<size_t> (k)]
                    = windowedSinc (k - numTaps / 2 + static_cast<double> (p) / factor, numTaps / 2, 6.0);

            for (size_t k = 0; k < numTaps; ++k)
                coefficients[p][k] = static_cast<float> (taps[k] / (sum * factor));
        }
    }

    void prepare()
    {
        for (auto& h : histories)
            h.prepare (numTaps - 1);
    }

    void addTo (float* io, const Phases& phases, int numSamples) noexcept
    {
        for (size_t p = 0; p < factor; ++p)
        {
            const auto* x = histories[p].push (phases[p].data(), numSamples);

            if (p == 0) // this phase lines up with the output samples, so only one tap is not zero
                for (int i = 0; i < numSamples; ++i)
                    io[i] += x[i + numTaps / 2] * (1.0f / factor);
            else
                for (int k = 0; k < numTaps; ++k)
                {
                    const auto c = coefficients[p][static_cast<size_t> (k)];
                    for (int i = 0; i < numSamples; ++i)
                        io[i] += c * x[i + k];
                }

            histories[p].advance (numSamples);
        }
    }

private:
    std::array<std::array<float, numTaps>, factor> coefficients {};
    std::array<History, factor> histories;
};

// Shorter filters under-read peaks near 20 kHz; 8x oversampling costs far more for the same result.
using PeakInterpolator = Interpolator<48>;

/** Raises each peaks[i] to the largest magnitude found at or just after that sample. */
inline void accumulatePeaks (const PeakInterpolator::Phases& phases, float* peaks, int numSamples) noexcept
{
    for (const auto& phase : phases)
        for (int i = 0; i < numSamples; ++i)
            peaks[i] = std::max (peaks[i], std::abs (phase[static_cast<size_t> (i)]));
}

} // namespace endstage
