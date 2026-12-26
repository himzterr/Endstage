#pragma once

#include "Templates.h"

/** Suggestions from plain measurements. These take a while, so never call them on the audio thread. */
namespace endstage::analysis
{

struct Audio
{
    std::vector<float> left, right;
    double sampleRate = 48000.0;
    int numChannels = 2;
};

inline bands::Levels measureTone (const Audio& audio)
{
    Spectrum spectrum (audio.sampleRate);
    std::vector<double> power;
    const auto& right = audio.numChannels > 1 ? audio.right : audio.left;

    for (size_t start = 0; start + spectrum.length() <= audio.left.size(); start += spectrum.length() / 2)
        spectrum.addTo (power, audio.left.data() + start, right.data() + start);

    return bands::levels (spectrum, power);
}

struct ToneSuggestion { float lowDb = 0.0f, midDb = 0.0f, highDb = 0.0f, midHz = 1000.0f; };

/** The gentlest Low, Mid and High settings that bring the measured tone closer to the target. */
inline ToneSuggestion suggestTone (const bands::Levels& measured, const Template& target)
{
    constexpr double limit = 3.0;   // more than this is a job for the mix
    constexpr double caution = 0.5; // how much improvement an EQ move must bring to be worth making

    const auto shapeOf = [] (Shape shape, double frequency, double q)
    {
        bands::Levels response {};
        for (size_t b = 0; b < bands::count; ++b) // the effect of a 1 dB move
            response[b] = 10.0 * std::log10 (design::analoguePower (shape, bands::centre (b) / frequency, std::pow (10.0, 1.0 / 40.0), q));
        return response;
    };

    bands::Levels wanted {};
    for (size_t b = 0; b < bands::count; ++b)
        wanted[b] = toneTarget (target, bands::centre (b)) - measured[b];

    using Eq = Equaliser;
    const auto low = shapeOf (Shape::lowShelf, Eq::lowHz, Eq::shelfQ), high = shapeOf (Shape::highShelf, Eq::highHz, Eq::shelfQ);
    ToneSuggestion best;
    auto bestCost = 1.0e30;

    for (auto midHz = 250.0; midHz < 5100.0; midHz *= std::pow (2.0, 1.0 / 3.0))
    {
        const std::array shapes { low, shapeOf (Shape::bell, midHz, Eq::midQ), high };
        std::array<double, 3> gains {};
        double offset = 0.0;

        const auto errorAt = [&] (size_t b)
        {
            return wanted[b] - offset - gains[0] * shapes[0][b] - gains[1] * shapes[1][b] - gains[2] * shapes[2][b];
        };

        // Improve one setting at a time; with limits in place this always settles on the best answer.
        for (int round = 0; round < 60; ++round)
        {
            double sum = 0.0;
            for (size_t b = 0; b < bands::count; ++b)
                sum += errorAt (b);
            offset += sum / bands::count; // overall level is not a tone problem

            for (size_t g = 0; g < gains.size(); ++g)
            {
                double match = 0.0, size = caution;
                for (size_t b = 0; b < bands::count; ++b)
                {
                    match += shapes[g][b] * (errorAt (b) + gains[g] * shapes[g][b]);
                    size += shapes[g][b] * shapes[g][b];
                }
                gains[g] = std::clamp (match / size, -limit, limit);
            }
        }

        double cost = 0.0;
        for (size_t b = 0; b < bands::count; ++b)
            cost += errorAt (b) * errorAt (b);
        for (const auto g : gains)
            cost += caution * g * g;

        if (cost < bestCost)
        {
            const auto tidy = [] (double db) { return std::abs (db) < 0.3 ? 0.0f : static_cast<float> (std::round (db * 10.0) / 10.0); };
            bestCost = cost;
            best = { tidy (gains[0]), tidy (gains[1]), tidy (gains[2]), static_cast<float> (std::round (midHz)) };
        }
    }

    return best;
}

/** Loudness of the audio after the given settings, by really running it through the chain. */
inline float renderedLoudness (const Audio& audio, Settings settings)
{
    settings.bypassed = settings.matchVolume = false;
    MasteringChain chain;
    chain.prepare (audio.sampleRate, settings);

    std::array<float, 1024> left, right;
    float* io[] { left.data(), right.data() };

    for (size_t start = 0; start < audio.left.size(); start += left.size())
    {
        const auto n = std::min (left.size(), audio.left.size() - start);
        std::copy_n (audio.left.data() + start, n, left.data());
        if (audio.numChannels > 1)
            std::copy_n (audio.right.data() + start, n, right.data());
        chain.process (io, audio.numChannels, static_cast<int> (n), settings);
    }

    return chain.loudnessReadings().integrated;
}

inline float measureLoudness (const Audio& audio)
{
    LoudnessMeter meter;
    meter.prepare (audio.sampleRate);
    for (size_t start = 0; start < audio.left.size(); start += chunkSize)
    {
        const float* input[] { audio.left.data() + start, audio.numChannels > 1 ? audio.right.data() + start : nullptr };
        meter.process (input, audio.numChannels, static_cast<int> (std::min<size_t> (chunkSize, audio.left.size() - start)));
    }
    return meter.get().integrated;
}

/** The input gain that feeds Glue and Warmth the level they are designed for. */
inline float suggestInput (float loudness)
{
    return std::clamp (std::round ((-17.0f - loudness) * 10.0f) / 10.0f, -24.0f, 24.0f);
}

struct LoudnessSuggestion { float loudnessDb = 0.0f, lufs = LoudnessMeter::silence; };

/** Finds the Loudness setting that lands on the target, limiter and all. */
template <typename Cancelled>
LoudnessSuggestion suggestLoudness (const Audio& audio, Settings settings, float targetLufs, Cancelled&& cancelled)
{
    constexpr float most = 24.0f;
    float below = 0.0f, above = most;
    settings.loudnessDb = 0.0f;
    LoudnessSuggestion best { 0.0f, renderedLoudness (audio, settings) };

    for (int attempt = 0; attempt < 8 && std::abs (best.lufs - targetLufs) > 0.1f && ! cancelled(); ++attempt)
    {
        (best.lufs < targetLufs ? below : above) = best.loudnessDb;

        // Limiting swallows part of each step, so the first guess falls short; the bounds stop overshoot looping.
        auto next = best.loudnessDb + (targetLufs - best.lufs) * (attempt == 0 ? 1.0f : 1.3f);
        if (next <= below || next >= above)
            next = above >= most && next >= most ? most : 0.5f * (below + above);
        next = std::round (next * 10.0f) / 10.0f;

        if (std::equal_to<> {} (next, best.loudnessDb))
            break;

        settings.loudnessDb = next;
        best = { next, renderedLoudness (audio, settings) };
    }

    return best;
}

} // namespace endstage::analysis
