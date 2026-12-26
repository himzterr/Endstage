#pragma once

#include "Interpolator.h"

namespace endstage
{

/** LUFS and true-peak meter following ITU-R BS.1770 and EBU Tech 3341. */
class LoudnessMeter
{
public:
    static constexpr float silence = -100.0f;

    struct Readings
    {
        float momentary = silence, shortTerm = silence, integrated = silence, truePeak = silence;
    };

    void prepare (double sampleRate)
    {
        // The standard gives coefficients for 48 kHz only; these are the matching analogue
        // prototypes, so the curve stays right at every sample rate.
        shelf = makeShelf (sampleRate);
        highPass = makeHighPass (sampleRate);
        stepLength = static_cast<int> (std::lround (sampleRate * 0.1));
        reset();
    }

    void reset() noexcept
    {
        for (auto& c : channels)
        {
            c.shelfState = {};
            c.highPassState = {};
            c.interpolator.prepare();
        }

        steps.fill (0.0);
        histogram.fill ({});
        stepEnergy = 0.0;
        samplesInStep = numSteps = nextStep = 0;
        highestPeak = 0.0f;
        readings = {};
    }

    void process (const float* const* input, int numChannels, int numSamples) noexcept
    {
        std::array<float, chunkSize> peaks {};
        std::array<double, chunkSize> energy {};
        PeakInterpolator::Phases phases;

        for (int ch = 0; ch < numChannels; ++ch)
        {
            auto& c = channels[static_cast<size_t> (ch)];
            c.interpolator.process (input[ch], numSamples, phases);
            accumulatePeaks (phases, peaks.data(), numSamples);

            for (int i = 0; i < numSamples; ++i)
            {
                const auto weighted = highPass.process (
                    shelf.process (static_cast<double> (input[ch][i]), c.shelfState), c.highPassState);
                energy[static_cast<size_t> (i)] += weighted * weighted;
            }
        }

        for (size_t i = 0; i < static_cast<size_t> (numSamples); ++i)
        {
            highestPeak = std::max (highestPeak, peaks[i]);
            stepEnergy += energy[i];

            if (++samplesInStep == stepLength)
                finishStep();
        }

        readings.truePeak = gainToDecibels (highestPeak, silence);
    }

    const Readings& get() const noexcept { return readings; }

private:
    struct State { double s1 = 0.0, s2 = 0.0; };

    struct Biquad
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

    static Biquad makeShelf (double sampleRate) noexcept
    {
        const auto k = std::tan (pi * 1681.974450955533 / sampleRate);
        const auto q = 0.7071752369554196;
        const auto vh = std::pow (10.0, 3.999843853973347 / 20.0);
        const auto vb = std::pow (vh, 0.4996667741545416);
        const auto a0 = 1.0 + k / q + k * k;
        return { (vh + vb * k / q + k * k) / a0, 2.0 * (k * k - vh) / a0, (vh - vb * k / q + k * k) / a0,
                 2.0 * (k * k - 1.0) / a0, (1.0 - k / q + k * k) / a0 };
    }

    static Biquad makeHighPass (double sampleRate) noexcept
    {
        const auto k = std::tan (pi * 38.13547087602444 / sampleRate);
        const auto q = 0.5003270373238773;
        const auto a0 = 1.0 + k / q + k * k;
        return { 1.0, -2.0, 1.0, 2.0 * (k * k - 1.0) / a0, (1.0 - k / q + k * k) / a0 };
    }

    static double toLufs (double power) noexcept
    {
        return power > 0.0 ? std::max<double> (silence, -0.691 + 10.0 * std::log10 (power)) : silence;
    }

    /** Mean power of the most recent 100 ms steps. */
    double recentPower (int count) const noexcept
    {
        double sum = 0.0;
        for (int i = 1; i <= count; ++i)
            sum += steps[static_cast<size_t> ((nextStep - i + maxSteps) % maxSteps)];
        return sum / count;
    }

    void finishStep() noexcept
    {
        steps[static_cast<size_t> (nextStep)] = stepEnergy / stepLength;
        nextStep = (nextStep + 1) % maxSteps;
        numSteps = std::min (numSteps + 1, maxSteps);
        stepEnergy = 0.0;
        samplesInStep = 0;

        if (numSteps >= 4)
        {
            const auto power = recentPower (4);
            const auto lufs = toLufs (power);
            readings.momentary = static_cast<float> (lufs);

            if (lufs > -70.0)
            {
                auto& bin = histogram[binFor (lufs)];
                bin.power += power;
                ++bin.count;
                readings.integrated = static_cast<float> (integratedLoudness());
            }
        }

        if (numSteps == maxSteps)
            readings.shortTerm = static_cast<float> (toLufs (recentPower (maxSteps)));
    }

    // Blocks are grouped by loudness, so a song of any length needs fixed memory and time.
    static constexpr double binsPerLu = 20.0;
    static constexpr size_t numBins = 1800; // -70 to +20 LUFS

    static size_t binFor (double lufs) noexcept
    {
        return static_cast<size_t> (std::clamp ((lufs + 70.0) * binsPerLu, 0.0, numBins - 1.0));
    }

    double meanFrom (size_t firstBin) const noexcept
    {
        double power = 0.0, count = 0.0;
        for (auto i = firstBin; i < numBins; ++i)
        {
            power += histogram[i].power;
            count += histogram[i].count;
        }
        return toLufs (count > 0.0 ? power / count : 0.0);
    }

    double integratedLoudness() const noexcept
    {
        return meanFrom (binFor (meanFrom (0) - 10.0));
    }

    struct Bin { double power = 0.0, count = 0.0; };

    struct Channel
    {
        State shelfState, highPassState;
        PeakInterpolator interpolator;
    };

    static constexpr int maxSteps = 30; // 3 seconds

    std::array<Channel, maxChannels> channels;
    std::array<double, maxSteps> steps {};
    std::array<Bin, numBins> histogram {};
    Biquad shelf {}, highPass {};
    double stepEnergy = 0.0;
    int stepLength = 4800, samplesInStep = 0, numSteps = 0, nextStep = 0;
    float highestPeak = 0.0f;
    Readings readings;
};

} // namespace endstage
