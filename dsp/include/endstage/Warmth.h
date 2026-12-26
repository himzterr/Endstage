#pragma once

#include "Filters.h"
#include "Interpolator.h"

namespace endstage
{

/** Tape or tube colour.

    Both run through one path with different numbers, so having two types costs nothing extra and
    switching between them glides. Only what the saturation adds is computed at 4x and filtered;
    the original passes through untouched and is added back in time.

    The curve is a cubic that levels off smoothly. A cubic makes nothing above the third harmonic, so
    normal levels create no false tones at all; 4x covers loud, bright peaks that reach the flat part.
*/
class Warmth
{
    static constexpr int numTaps = 32, factor = 4;

public:
    static constexpr int latency = numTaps - 1;

    enum class Type { tape, tube };

    struct Settings
    {
        bool on = true;
        float amount = 0.0f; ///< 0 to 1
        Type type = Type::tape;
    };

    void prepare (double newSampleRate, const Settings& s)
    {
        sampleRate = newSampleRate;

        for (auto& c : channels)
            c.dry.prepare (latency);
        for (auto* g : { &even, &odd })
            g->prepare (sampleRate, filterGlideSeconds);
        for (auto* b : { &emphasis, &deEmphasis, &body, &air })
            b->prepare (sampleRate);
        for (auto& c : channels)
        {
            c.interpolator.prepare();
            c.decimator.prepare();
        }

        setTargets (s);
        for (auto* g : { &even, &odd })
            g->finish();
        for (auto* b : { &emphasis, &deEmphasis, &body, &air })
            b->finish();
        rumbleFilter.reset (design::highPass (sampleRate, 12.0));
    }

    void setTargets (const Settings& s) noexcept
    {
        // even and odd: strength of the second and third harmonics.
        // emphasis: how much sooner the highs saturate than the rest.
        // body and air: plain tone changes that come with the machine.
        struct Character { float even, odd, emphasisDb, bodyDb, airDb; };
        constexpr Character tape { 0.0f, 0.4f, 4.0f, 1.5f, -2.0f };
        constexpr Character tube { 0.14f, 0.12f, 3.0f, 0.0f, 1.0f };

        const auto& c = s.type == Type::tape ? tape : tube;
        const auto amount = s.on ? s.amount : 0.0f;
        even.setTarget (amount * c.even);
        odd.setTarget (amount * c.odd);
        emphasis.setTarget (c.emphasisDb, 4000.0f);
        deEmphasis.setTarget (-c.emphasisDb, 4000.0f);
        body.setTarget (amount * c.bodyDb, 70.0f);
        air.setTarget (amount * c.airDb, 12000.0f);
    }

    void process (float* const* io, int numChannels, int numSamples) noexcept
    {
        std::array<std::array<float, chunkSize>, maxChannels> added;
        std::array<float*, maxChannels> addedChannels { added[0].data(), added[1].data() };
        const auto active = ! (even.restsAt (0.0f) && odd.restsAt (0.0f));

        if (active)
        {
            for (int ch = 0; ch < numChannels; ++ch)
                std::copy_n (io[ch], numSamples, addedChannels[static_cast<size_t> (ch)]);
            emphasis.process (addedChannels.data(), numChannels, numSamples);

            const Curve curve (even.skip (numSamples), odd.skip (numSamples));

            for (size_t ch = 0; ch < static_cast<size_t> (numChannels); ++ch)
            {
                auto& c = channels[ch];
                typename Interpolator<numTaps, factor>::Phases phases;
                c.interpolator.process (added[ch].data(), numSamples, phases);

                for (auto& phase : phases)
                    for (size_t i = 0; i < static_cast<size_t> (numSamples); ++i)
                        phase[i] = curve.added (phase[i]);

                added[ch].fill (0.0f);
                c.decimator.addTo (added[ch].data(), phases, numSamples);
            }

            deEmphasis.process (addedChannels.data(), numChannels, numSamples);
            rumbleFilter.process (addedChannels.data(), numChannels, numSamples); // even harmonics also shift the centre line
        }

        for (size_t ch = 0; ch < static_cast<size_t> (numChannels); ++ch)
        {
            channels[ch].dry.process (io[ch], numSamples);

            if (active)
                for (size_t i = 0; i < static_cast<size_t> (numSamples); ++i)
                    io[ch][i] += added[ch][i];
        }

        body.process (io, numChannels, numSamples);
        air.process (io, numChannels, numSamples);
    }

private:
    /** x + even * x^2 - odd * x^3 between its two turning points, and flat outside them. */
    struct Curve
    {
        Curve (float e, float o) noexcept : even (e), odd (std::max (o, 1.0e-6f))
        {
            const auto root = std::sqrt (even * even + 3.0f * odd);
            lowest = (even - root) / (3.0f * odd);
            highest = (even + root) / (3.0f * odd);
        }

        /** What the curve adds to x. */
        float added (float x) const noexcept
        {
            const auto v = std::min (std::max (x, lowest), highest);
            return (v - x) + v * v * (even - odd * v);
        }

        float even, odd, lowest, highest;
    };

    struct Channel
    {
        Interpolator<numTaps, factor> interpolator;
        Decimator<numTaps, factor> decimator;
        Delay dry;
    };

    double sampleRate = 48000.0;
    SmoothedGain even, odd;
    GainBand emphasis { Shape::highShelf, 0.6 }, deEmphasis { Shape::highShelf, 0.6 };
    GainBand body { Shape::bell, 0.7 }, air { Shape::highShelf, 0.6 };
    Biquad rumbleFilter;
    std::array<Channel, maxChannels> channels;
};

} // namespace endstage
