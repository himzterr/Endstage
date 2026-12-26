#pragma once

#include "KWeighting.h"
#include "SmoothedGain.h"

namespace endstage
{

/** Makes the original and the mastered sound equally loud, so a comparison is about quality.

    It only ever turns the louder one down, so it can never cause clipping.
*/
class VolumeMatch
{
public:
    void prepare (double newSampleRate) noexcept
    {
        sampleRate = newSampleRate;
        for (auto* g : { &original, &mastered })
        {
            g->prepare (sampleRate, 0.1);
            g->setTarget (1.0f);
            g->finish();
        }
        rest();
    }

    void process (float* const* originalIo, float* const* masteredIo, int numChannels, int numSamples, bool on) noexcept
    {
        if (on)
            measure (originalIo, masteredIo, numChannels, numSamples);
        else
        {
            original.setTarget (1.0f);
            mastered.setTarget (1.0f);
            if (seconds > 0.0)
                rest();
        }

        original.process (originalIo, numChannels, numSamples);
        mastered.process (masteredIo, numChannels, numSamples);
    }

private:
    void measure (const float* const* a, const float* const* b, int numChannels, int numSamples) noexcept
    {
        std::array<double, chunkSize> powerA {}, powerB {};
        weightingA.addPower (a, numChannels, numSamples, powerA.data());
        weightingB.addPower (b, numChannels, numSamples, powerB.data());

        // Both averages cover the same moments, so their ratio is right long before they settle.
        const auto time = numSamples / sampleRate;
        const auto keep = 1.0 - time / 3.0;
        averageA *= keep;
        averageB *= keep;
        for (size_t i = 0; i < static_cast<size_t> (numSamples); ++i)
        {
            averageA += powerA[i];
            averageB += powerB[i];
        }

        seconds += time;
        const auto silence = 1.0e-7 * 3.0 * sampleRate;

        if (seconds > 0.1 && averageA > silence && averageB > silence)
        {
            const auto ratio = static_cast<float> (std::sqrt (averageA / averageB));
            original.setTarget (std::min (1.0f, 1.0f / ratio));
            mastered.setTarget (std::min (1.0f, ratio));
        }
    }

    void rest() noexcept
    {
        weightingA.prepare (sampleRate);
        weightingB.prepare (sampleRate);
        averageA = averageB = seconds = 0.0;
    }

    double sampleRate = 48000.0, averageA = 0.0, averageB = 0.0, seconds = 0.0;
    KWeighting weightingA, weightingB;
    SmoothedGain original, mastered;
};

} // namespace endstage
