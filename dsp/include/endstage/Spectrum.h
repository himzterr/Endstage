#pragma once

#include "Common.h"

#include <array>
#include <atomic>
#include <complex>

namespace endstage
{

/** Power at evenly spaced frequencies, left and right added together. Not for the audio thread. */
class Spectrum
{
public:
    /** Uses about a sixth of a second of audio, which separates notes down in the bass. */
    explicit Spectrum (double newSampleRate) : sampleRate (newSampleRate)
    {
        size = 1024;
        while (static_cast<double> (size) < sampleRate / 6.0)
            size *= 2;

        data.resize (size);
        for (size_t i = 0; i < size; ++i)
        {
            const auto angle = 2.0 * pi * static_cast<double> (i) / static_cast<double> (size);
            window.push_back (static_cast<float> (0.5 - 0.5 * std::cos (angle)));
            if (i < size / 2)
                twiddles.push_back (std::polar (1.0f, static_cast<float> (-angle)));
        }
    }

    size_t length() const noexcept { return size; }
    size_t numBins() const noexcept { return size / 2; }
    double frequencyOf (size_t bin) const noexcept { return static_cast<double> (bin) * sampleRate / static_cast<double> (size); }

    /** Adds this moment's power to `power`, scaled so that a full-scale sine on both sides totals 1. */
    void addTo (std::vector<double>& power, const float* left, const float* right)
    {
        power.resize (numBins(), 0.0);

        // One complex transform handles both channels: left as the real part, right as the imaginary.
        for (size_t i = 0; i < size; ++i)
            data[i] = { window[i] * left[i], window[i] * right[i] };
        transform();

        const auto scale = 8.0 / (1.5 * static_cast<double> (size) * static_cast<double> (size));
        for (size_t k = 1; k < numBins(); ++k)
        {
            const auto a = std::norm (data[k]) + std::norm (data[size - k]);
            power[k] += 0.5 * scale * static_cast<double> (a);
        }
    }

private:
    void transform() noexcept
    {
        for (size_t i = 1, j = 0; i < size; ++i)
        {
            auto bit = size / 2;
            for (; (j & bit) != 0; bit /= 2)
                j ^= bit;
            j ^= bit;
            if (i < j)
                std::swap (data[i], data[j]);
        }

        for (size_t half = 1; half < size; half *= 2)
            for (size_t start = 0; start < size; start += 2 * half)
                for (size_t k = 0; k < half; ++k)
                {
                    const auto t = twiddles[k * (size / (2 * half))];
                    const auto b = data[start + k + half];
                    const std::complex<float> turned { b.real() * t.real() - b.imag() * t.imag(), b.real() * t.imag() + b.imag() * t.real() };
                    data[start + k + half] = data[start + k] - turned;
                    data[start + k] += turned;
                }
    }

    double sampleRate;
    size_t size;
    std::vector<std::complex<float>> data, twiddles;
    std::vector<float> window;
};

/** Third-octave bands, the usual way to describe the tone of a whole mix. */
namespace bands
{
    inline constexpr size_t count = 26; // 40 Hz to 12.9 kHz
    using Levels = std::array<double, count>;

    inline double centre (size_t band) noexcept { return 40.0 * std::pow (2.0, static_cast<double> (band) / 3.0); }

    /** Average level in each band, in dB. */
    inline Levels levels (const Spectrum& spectrum, const std::vector<double>& power)
    {
        Levels result {};
        const auto edge = std::pow (2.0, 1.0 / 6.0);

        for (size_t b = 0; b < count; ++b)
        {
            double sum = 0.0, bins = 0.0;
            for (size_t k = 1; k < power.size(); ++k)
                if (const auto f = spectrum.frequencyOf (k); f >= centre (b) / edge && f < centre (b) * edge)
                {
                    sum += power[k];
                    bins += 1.0;
                }

            // Narrow bass bands hold few bins; use the true width so rounding does not tilt the result.
            const auto width = centre (b) * (edge - 1.0 / edge) / spectrum.frequencyOf (1);
            result[b] = 10.0 * std::log10 (sum / std::max (1.0, bins) * width + 1.0e-20);
        }

        return result;
    }
} // namespace bands

/** Lets the window look at the most recent audio without ever making the audio thread wait. */
class AudioTap
{
public:
    static constexpr size_t capacity = 65536;

    AudioTap() : left (capacity), right (capacity) {}

    std::atomic<bool> wanted { false };

    void write (const float* const* input, int numChannels, int numSamples) noexcept
    {
        if (! wanted.load (std::memory_order_relaxed))
            return;

        auto p = position.load (std::memory_order_relaxed);
        const auto* second = input[numChannels > 1 ? 1 : 0];
        for (int i = 0; i < numSamples; ++i, ++p)
        {
            left[p % capacity].store (input[0][i], std::memory_order_relaxed);
            right[p % capacity].store (second[i], std::memory_order_relaxed);
        }
        position.store (p, std::memory_order_release);
    }

    /** Copies the newest samples; returns false if nothing arrived since `lastSeen`. */
    bool read (std::vector<float>& l, std::vector<float>& r, size_t numSamples, size_t& lastSeen) const
    {
        const auto end = position.load (std::memory_order_acquire);
        if (end == lastSeen)
            return false;

        lastSeen = end;
        l.resize (numSamples);
        r.resize (numSamples);
        for (size_t i = 0; i < numSamples; ++i)
        {
            const auto p = (end - numSamples + i) % capacity;
            l[i] = left[p].load (std::memory_order_relaxed);
            r[i] = right[p].load (std::memory_order_relaxed);
        }
        return true;
    }

private:
    std::vector<std::atomic<float>> left, right;
    std::atomic<size_t> position { 0 };
};

} // namespace endstage
