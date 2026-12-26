#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <vector>

namespace endstage
{

inline constexpr int maxChannels = 2;

/** Every processor is called with at most this many samples; MasteringChain splits host blocks. */
inline constexpr int chunkSize = 64;

inline constexpr double pi = 3.14159265358979323846;

inline float decibelsToGain (float decibels) noexcept
{
    return std::pow (10.0f, decibels * 0.05f);
}

inline float gainToDecibels (float gain, float floor = -100.0f) noexcept
{
    return gain > 0.0f ? std::max (floor, 20.0f * std::log10 (gain)) : floor;
}

/** A chunk of samples kept contiguous with the ones before it, so filters can run without wrapping. */
class History
{
public:
    void prepare (int numPast)
    {
        past = static_cast<size_t> (numPast);
        data.assign (past + static_cast<size_t> (chunkSize), 0.0f);
    }

    /** Appends a chunk and returns a pointer to the oldest retained sample. */
    const float* push (const float* input, int numSamples) noexcept
    {
        std::copy_n (input, numSamples, data.data() + past);
        return data.data();
    }

    /** Call when finished with the pushed chunk. */
    void advance (int numSamples) noexcept
    {
        std::copy_n (data.data() + numSamples, past, data.data());
    }

private:
    std::vector<float> data;
    size_t past = 0;
};

/** Delays a signal by a whole number of samples. */
class Delay
{
public:
    void prepare (int delaySamples) { history.prepare (delaySamples); }

    void process (float* samples, int numSamples) noexcept
    {
        const auto* delayed = history.push (samples, numSamples);
        std::copy_n (delayed, numSamples, samples);
        history.advance (numSamples);
    }

private:
    History history;
};

} // namespace endstage
