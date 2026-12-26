#pragma once

#include "Interpolator.h"
#include "KWeighting.h"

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
        weighting.prepare (sampleRate);
        stepLength = static_cast<int> (std::lround (sampleRate * 0.1));
        reset();
    }

    void reset() noexcept
    {
        weighting.reset();
        for (auto& i : interpolators)
            i.prepare();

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
            interpolators[static_cast<size_t> (ch)].process (input[ch], numSamples, phases);
            accumulatePeaks (phases, peaks.data(), numSamples);
        }

        weighting.addPower (input, numChannels, numSamples, energy.data());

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

    static constexpr int maxSteps = 30; // 3 seconds

    KWeighting weighting;
    std::array<PeakInterpolator, maxChannels> interpolators;
    std::array<double, maxSteps> steps {};
    std::array<Bin, numBins> histogram {};
    double stepEnergy = 0.0;
    int stepLength = 4800, samplesInStep = 0, numSteps = 0, nextStep = 0;
    float highestPeak = 0.0f;
    Readings readings;
};

} // namespace endstage
