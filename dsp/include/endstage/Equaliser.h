#pragma once

#include "Filters.h"

namespace endstage
{

/** Four broad bands and a low cut, for shaping a finished mix. Adds no latency. */
class Equaliser
{
public:
    static constexpr float lowHz = 100.0f, highHz = 8000.0f;
    static constexpr double shelfQ = 0.7, midQ = 0.8;

    struct Settings
    {
        bool on = true;
        float lowCutHz = 0.0f; ///< 0 is off
        float toneDb = 0.0f;   ///< tips the balance: positive is brighter and thinner, negative darker and fuller
        float lowDb = 0.0f, midDb = 0.0f, highDb = 0.0f;
        float midHz = 1000.0f;
    };

    void prepare (double sampleRate, const Settings& s) noexcept
    {
        lowCut.prepare (sampleRate);
        for (auto* b : { &tone, &low, &mid, &high })
            b->prepare (sampleRate);

        setTargets (s);
        lowCut.finish();
        for (auto* b : { &tone, &low, &mid, &high })
            b->finish();
    }

    void setTargets (const Settings& s) noexcept
    {
        lowCut.setTarget (s.on ? s.lowCutHz : 0.0f);
        tone.setTarget (s.on ? s.toneDb : 0.0f, 700.0f);
        low.setTarget (s.on ? s.lowDb : 0.0f, lowHz);
        mid.setTarget (s.on ? s.midDb : 0.0f, s.midHz);
        high.setTarget (s.on ? s.highDb : 0.0f, highHz);
    }

    void process (float* const* io, int numChannels, int numSamples) noexcept
    {
        lowCut.process (io, numChannels, numSamples);
        for (auto* b : { &tone, &low, &mid, &high })
            b->process (io, numChannels, numSamples);
    }

private:
    LowCut lowCut;
    GainBand tone { Shape::tilt, 0.5 }, low { Shape::lowShelf, shelfQ }, mid { Shape::bell, midQ }, high { Shape::highShelf, shelfQ };
};

} // namespace endstage
