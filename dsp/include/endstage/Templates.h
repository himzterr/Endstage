#pragma once

#include "MasteringChain.h"
#include "Spectrum.h"

namespace endstage
{

/** A starting point for one style of music. */
struct Template
{
    const char* name;

    // The tone Analyse aims for, compared with an average pop record.
    double tiltPerOctave; ///< dB; positive is brighter
    double bassDb;        ///< extra weight below about 120 Hz

    float glue, warmth;   ///< 0 to 1
    Warmth::Type type;
    float width;          ///< 1 is unchanged
    float monoBassHz, lowCutHz;
    float softClip;       ///< 0 to 1
    float loudnessDb;     ///< used until Analyse has measured the track
};

/** Tilts for pop, rock, electronic, hip-hop, jazz, folk and R&B follow the slopes measured by Pestana et al.,
    "Spectral Characteristics of Popular Commercial Recordings 1950-2010" (AES 135, table 2), at half
    strength because the styles overlap a lot. Everything else is a judgement, to be tuned by ear.
*/
inline constexpr auto tape = Warmth::Type::tape;
inline constexpr auto tube = Warmth::Type::tube;

inline constexpr std::array templates {
    //         name                 tilt  bass   glue   warm  type  width  mono    cut    clip   loud
    Template { "Neutral",           0.0,  0.0,  0.00f, 0.00f, tape, 1.00f,   0.0f,  0.0f, 0.00f, 0.0f },
    Template { "Pop",               0.0,  0.0,  0.30f, 0.20f, tube, 1.10f, 100.0f, 25.0f, 0.30f, 5.0f },
    Template { "Hip-Hop",           0.4,  2.5,  0.25f, 0.30f, tape, 1.05f, 110.0f, 20.0f, 0.45f, 6.0f },
    Template { "Trap",              0.5,  3.0,  0.20f, 0.20f, tape, 1.10f, 110.0f, 20.0f, 0.55f, 6.0f },
    Template { "R&B",              -0.3,  1.0,  0.30f, 0.30f, tube, 1.05f, 100.0f, 25.0f, 0.25f, 4.0f },
    Template { "House",             0.5,  1.5,  0.35f, 0.20f, tape, 1.10f, 120.0f, 25.0f, 0.40f, 6.0f },
    Template { "Techno",            0.4,  2.0,  0.35f, 0.35f, tape, 1.05f, 130.0f, 25.0f, 0.45f, 6.0f },
    Template { "Drum & Bass",       0.6,  2.0,  0.25f, 0.20f, tape, 1.10f, 120.0f, 25.0f, 0.55f, 7.0f },
    Template { "Dubstep",           0.6,  2.0,  0.20f, 0.20f, tape, 1.10f, 120.0f, 25.0f, 0.60f, 7.0f },
    Template { "EDM",               0.6,  1.5,  0.30f, 0.15f, tube, 1.15f, 120.0f, 25.0f, 0.50f, 7.0f },
    Template { "Lo-Fi",            -1.0,  0.5,  0.35f, 0.55f, tape, 0.95f, 100.0f, 30.0f, 0.20f, 3.0f },
    Template { "Ambient",          -0.4,  0.0,  0.10f, 0.20f, tape, 1.20f,  80.0f, 20.0f, 0.00f, 2.0f },
    Template { "Rock",             -0.1,  0.0,  0.40f, 0.30f, tape, 1.05f,  90.0f, 30.0f, 0.35f, 5.0f },
    Template { "Metal",             0.3,  0.0,  0.35f, 0.20f, tape, 1.05f, 100.0f, 35.0f, 0.45f, 6.0f },
    Template { "Indie / Acoustic", -0.7, -1.0,  0.25f, 0.30f, tube, 1.05f,  80.0f, 30.0f, 0.10f, 3.0f },
    Template { "Jazz",             -1.0, -0.5,  0.15f, 0.20f, tube, 1.00f,   0.0f, 25.0f, 0.00f, 2.0f },
    Template { "Classical",        -1.0, -1.5,  0.00f, 0.00f, tape, 1.00f,   0.0f, 20.0f, 0.00f, 1.0f },
    Template { "Latin / Afrobeats", 0.3,  1.5,  0.30f, 0.20f, tape, 1.10f, 110.0f, 25.0f, 0.35f, 5.0f },
    Template { "Cinematic",        -0.4,  1.0,  0.15f, 0.20f, tape, 1.15f,  80.0f, 20.0f, 0.10f, 3.0f },
};

/** The tone a template aims for, in third-octave bands, where 1 kHz is 0 dB. */
inline double toneTarget (const Template& t, double frequency) noexcept
{
    // An average record falls 5 dB per octave from 100 Hz to 4 kHz, faster above, with little below 60 Hz
    // (Pestana et al.). Third-octave bands widen by 3 dB per octave, which leaves 2.
    struct Point { double frequency, decibels; };
    constexpr std::array<Point, 9> average { { { 30.0, -3.0 }, { 40.0, 2.0 }, { 60.0, 6.0 }, { 100.0, 6.6 }, { 1000.0, 0.0 },
                                               { 4000.0, -4.0 }, { 8000.0, -7.0 }, { 16000.0, -12.0 }, { 22000.0, -18.0 } } };

    const auto octaves = std::log2 (frequency / 1000.0);
    auto level = frequency <= average.front().frequency ? average.front().decibels : average.back().decibels;
    for (size_t i = 1; i < average.size(); ++i)
        if (frequency > average[i - 1].frequency && frequency <= average[i].frequency)
        {
            const auto part = std::log (frequency / average[i - 1].frequency) / std::log (average[i].frequency / average[i - 1].frequency);
            level = average[i - 1].decibels + part * (average[i].decibels - average[i - 1].decibels);
        }

    return level + t.tiltPerOctave * octaves + t.bassDb / (1.0 + std::pow (frequency / 120.0, 3.0));
}

/** Where the finished master is going. */
struct Target
{
    const char* name;
    float lufs, ceilingDb;
};

inline constexpr std::array targets { Target { "Streaming", -14.0f, -1.0f }, Target { "Apple Music", -16.0f, -1.0f },
                                      Target { "Loud", -9.0f, -2.0f }, Target { "Custom", -14.0f, -1.0f } };
inline constexpr size_t customTarget = 3;

} // namespace endstage
