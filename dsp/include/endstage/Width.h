#pragma once

#include "Filters.h"

namespace endstage
{

/** Stereo width, with an option to keep the bass in the middle. Never changes the mono sum. */
class Width
{
public:
    struct Settings
    {
        bool on = true;
        float width = 1.0f;      ///< 0 is mono, 1 unchanged, 2 double
        float monoBassHz = 0.0f; ///< fades out stereo difference below this; 0 is off
    };

    void prepare (double sampleRate, const Settings& s) noexcept
    {
        amount.prepare (sampleRate, filterGlideSeconds);
        monoBass.prepare (sampleRate);
        setTargets (s);
        amount.finish();
        monoBass.finish();
    }

    void setTargets (const Settings& s) noexcept
    {
        amount.setTarget (s.on ? s.width : 1.0f);
        monoBass.setTarget (s.on ? s.monoBassHz : 0.0f);
    }

    void process (float* const* io, int numChannels, int numSamples) noexcept
    {
        if (numChannels < 2)
            return;

        std::array<float, chunkSize> before, after;
        for (int i = 0; i < numSamples; ++i)
            before[static_cast<size_t> (i)] = 0.5f * (io[0][i] - io[1][i]);
        after = before;

        float* side = after.data();
        monoBass.process (&side, 1, numSamples);
        amount.process (&side, 1, numSamples);

        for (int i = 0; i < numSamples; ++i)
        {
            const auto change = after[static_cast<size_t> (i)] - before[static_cast<size_t> (i)];
            io[0][i] += change;
            io[1][i] -= change;
        }
    }

private:
    SmoothedGain amount;
    LowCut monoBass;
};

} // namespace endstage
