#include <endstage/Analysis.h>

#include <complex>
#include <cstdio>
#include <functional>
#include <limits>
#include <random>
#include <string_view>
#include <vector>

namespace
{
int failures = 0;

void check (bool passed, const char* what)
{
    std::printf ("%s  %s\n", passed ? "pass" : "FAIL", what);
    failures += passed ? 0 : 1;
}

std::vector<float> runOnes (endstage::SmoothedGain& gain, int total, int blockSize)
{
    std::vector<float> left (static_cast<size_t> (total), 1.0f), right = left;

    for (int start = 0; start < total; start += blockSize)
    {
        float* channels[] { left.data() + start, right.data() + start };
        gain.process (channels, 2, std::min (blockSize, total - start));
    }

    check (left == right, "both channels get the same gain");
    return left;
}

void testSmoothedGain()
{
    using namespace endstage;

    check (std::abs (decibelsToGain (0.0f) - 1.0f) < 1.0e-6f, "0 dB is unity");
    check (std::abs (decibelsToGain (-20.0f) - 0.1f) < 1.0e-6f, "-20 dB is 0.1");

    SmoothedGain unity;
    unity.prepare (48000.0);
    check (runOnes (unity, 512, 64) == std::vector<float> (512, 1.0f), "unity gain is bit-exact");

    SmoothedGain gain;
    gain.prepare (48000.0, 0.02); // 960-sample ramp
    gain.setTarget (0.5f);
    const auto out = runOnes (gain, 2048, 100);

    float largestStep = std::abs (out[0] - 1.0f);
    for (size_t i = 1; i < out.size(); ++i)
        largestStep = std::max (largestStep, std::abs (out[i] - out[i - 1]));

    check (largestStep < 0.001f, "gain changes have no jumps, including at block edges");
    check (out[958] > 0.5f && out[960] == 0.5f && out.back() == 0.5f, "ramp ends exactly on target, on time");

    SmoothedGain whole;
    whole.prepare (48000.0, 0.02);
    whole.setTarget (0.5f);
    const auto reference = runOnes (whole, 2048, 2048);
    bool same = true;
    for (size_t i = 0; i < out.size(); ++i)
        same = same && std::abs (out[i] - reference[i]) < 1.0e-5f;
    check (same, "result does not depend on block size");
}

using Signal = std::vector<float>;

struct Stereo { Signal left, right; };

Signal sine (double sampleRate, double frequency, double seconds, double amplitude, double phase = 0.0)
{
    Signal s (static_cast<size_t> (std::lround (sampleRate * seconds)));
    for (size_t i = 0; i < s.size(); ++i)
        s[i] = static_cast<float> (amplitude * std::sin (2.0 * endstage::pi * frequency * static_cast<double> (i) / sampleRate + phase));
    return s;
}

/** Runs audio through any processor in chunks. */
template <typename Process>
void inChunks (Stereo& s, int size, Process&& process)
{
    const auto total = static_cast<int> (s.left.size());
    for (int start = 0; start < total; start += size)
    {
        float* io[] { s.left.data() + start, s.right.data() + start };
        process (io, std::min (size, total - start));
    }
}

endstage::LoudnessMeter::Readings measure (Stereo s, double sampleRate)
{
    endstage::LoudnessMeter meter;
    meter.prepare (sampleRate);
    inChunks (s, endstage::chunkSize, [&] (float* const* io, int n) { meter.process (io, 2, n); });
    return meter.get();
}

bool within (double value, double target, double below, double above)
{
    const auto ok = value >= target - below && value <= target + above;
    if (! ok)
        std::printf ("      got %.3f, expected %.3f\n", value, target);
    return ok;
}

/** Independent, much finer true-peak measurement: 16x oversampling with a 128-tap filter. */
double referenceTruePeak (const Signal& s)
{
    constexpr int half = 64, factor = 16;
    std::vector<std::vector<float>> taps (factor, std::vector<float> (2 * half));
    for (int p = 0; p < factor; ++p)
        for (int k = 0; k < 2 * half; ++k)
            taps[static_cast<size_t> (p)][static_cast<size_t> (k)] = static_cast<float> (
                endstage::windowedSinc (k - (half - 1) - p / static_cast<double> (factor), half, 9.0));

    float largest = 0.0f;
    Signal block (s.size() - 2 * half);
    for (const auto& phase : taps)
    {
        std::fill (block.begin(), block.end(), 0.0f);
        for (size_t k = 0; k < phase.size(); ++k)
            for (size_t i = 0; i < block.size(); ++i)
                block[i] += phase[k] * s[i + k];
        for (auto v : block)
            largest = std::max (largest, std::abs (v));
    }
    return 20.0 * std::log10 (largest);
}

/** Signals from the tables in EBU Tech 3341. */
void testLoudnessMeter()
{
    struct Part { double dbfs, seconds; };
    const auto stereoTone = [] (double sampleRate, std::vector<Part> parts)
    {
        Signal s;
        for (const auto& part : parts)
        {
            const auto tone = sine (sampleRate, 1000.0, part.seconds, std::pow (10.0, part.dbfs / 20.0));
            s.insert (s.end(), tone.begin(), tone.end());
        }
        return Stereo { s, s };
    };

    for (const auto sampleRate : { 44100.0, 48000.0, 96000.0 })
    {
        const auto r = measure (stereoTone (sampleRate, { { -23.0, 20.0 } }), sampleRate);
        check (within (r.momentary, -23.0, 0.1, 0.1) && within (r.shortTerm, -23.0, 0.1, 0.1)
                   && within (r.integrated, -23.0, 0.1, 0.1),
               "EBU 1: -23 dBFS tone reads -23 LUFS on all three meters");
    }

    check (within (measure (stereoTone (48000.0, { { -33.0, 20.0 } }), 48000.0).integrated, -33.0, 0.1, 0.1), "EBU 2");
    check (within (measure (stereoTone (48000.0, { { -36.0, 10.0 }, { -23.0, 60.0 }, { -36.0, 10.0 } }), 48000.0).integrated,
                   -23.0, 0.1, 0.1), "EBU 3: relative gate ignores quiet parts");
    check (within (measure (stereoTone (48000.0, { { -72.0, 10.0 }, { -36.0, 10.0 }, { -23.0, 60.0 }, { -36.0, 10.0 }, { -72.0, 10.0 } }), 48000.0).integrated,
                   -23.0, 0.1, 0.1), "EBU 4: absolute gate ignores near-silence");
    check (within (measure (stereoTone (48000.0, { { -26.0, 20.0 }, { -20.0, 20.1 }, { -26.0, 20.0 } }), 48000.0).integrated,
                   -23.0, 0.1, 0.1), "EBU 5: loudness changes are averaged as power");

    struct PeakCase { double divisor, degrees, amplitude, expected; const char* name; };
    for (const auto& c : { PeakCase { 4.0, 0.0, 0.5, -6.0, "EBU 15 true peak" }, { 4.0, 45.0, 0.5, -6.0, "EBU 16 true peak" },
                           { 6.0, 60.0, 0.5, -6.0, "EBU 17 true peak" }, { 8.0, 67.5, 0.5, -6.0, "EBU 18 true peak" },
                           { 4.0, 45.0, 1.41, 3.0, "EBU 19 true peak" } })
    {
        auto tone = sine (48000.0, 48000.0 / c.divisor, 1.0, c.amplitude, c.degrees * endstage::pi / 180.0);
        for (size_t i = 0; i < 480; ++i) // fade, so the start is not itself a peak
        {
            tone[i] *= static_cast<float> (i) / 480.0f;
            tone[tone.size() - 1 - i] *= static_cast<float> (i) / 480.0f;
        }
        check (within (measure ({ tone, tone }, 48000.0).truePeak, c.expected, 0.4, 0.2), c.name);
    }

    check (measure ({ Signal (48000), Signal (48000) }, 48000.0).integrated <= -100.0f, "silence reads as silence");
}

/** Deliberately nasty: bass, bright noise, clicks and bursts. */
Stereo stressSignal (double sampleRate, double seconds)
{
    std::mt19937 random (1);
    std::uniform_real_distribution<float> noise (-1.0f, 1.0f);
    Stereo s { sine (sampleRate, 55.0, seconds, 0.5), sine (sampleRate, 55.0, seconds, 0.5, 0.4) };
    for (size_t i = 0; i < s.left.size(); ++i)
    {
        const auto beat = static_cast<float> (i % static_cast<size_t> (sampleRate / 4.0)) / static_cast<float> (sampleRate);
        const auto burst = std::exp (-beat * 40.0f);
        s.left[i] += burst * noise (random) + (i % 7919 == 0 ? 1.0f : 0.0f);
        s.right[i] += burst * noise (random);
    }
    return s;
}

/** Removes everything above 20 kHz, as in real music, with a steep linear-phase filter. */
Signal audibleBand (const Signal& s, double sampleRate)
{
    constexpr int half = 128;
    const auto cutoff = 2.0 * 20000.0 / sampleRate;
    Signal out (s.size(), 0.0f);
    for (int k = -half; k <= half; ++k)
    {
        const auto x = endstage::pi * cutoff * k;
        const auto ideal = k == 0 ? cutoff : cutoff * std::sin (x) / x;
        const auto r = k / (half + 1.0);
        const auto tap = static_cast<float> (ideal * endstage::besselI0 (7.0 * std::sqrt (1.0 - r * r)) / endstage::besselI0 (7.0));
        for (int i = half; i < static_cast<int> (s.size()) - half; ++i)
            out[static_cast<size_t> (i)] += tap * s[static_cast<size_t> (i - k)];
    }
    return out;
}

Stereo render (Stereo s, double sampleRate, const endstage::Settings& settings, int blockSize = 512)
{
    endstage::MasteringChain chain;
    chain.prepare (sampleRate, settings);
    inChunks (s, blockSize, [&] (float* const* io, int n) { chain.process (io, 2, n, settings); });
    return s;
}

int latencyAt (double sampleRate)
{
    endstage::MasteringChain chain;
    chain.prepare (sampleRate, {});
    return chain.latency();
}

bool isDelayedCopy (const Signal& in, const Signal& out, int delay)
{
    const auto d = static_cast<size_t> (delay);
    for (size_t i = d; i < in.size(); ++i)
        if (! std::equal_to<> {} (out[i], in[i - d]))
            return false;
    return true;
}

void testChain()
{
    using endstage::Settings;

    for (const auto sampleRate : { 44100.0, 48000.0, 96000.0, 192000.0 })
    {
        const auto ms = 1000.0 * latencyAt (sampleRate) / sampleRate;
        std::printf ("      latency at %.0f Hz: %d samples, %.2f ms\n", sampleRate, latencyAt (sampleRate), ms);
        check (ms < 10.0, "latency is under 10 ms");
    }

    const auto latency = latencyAt (48000.0);
    auto quiet = stressSignal (48000.0, 2.0);
    for (auto* side : { &quiet.left, &quiet.right })
        for (auto& v : *side)
            v *= 0.1f;

    check (isDelayedCopy (quiet.left, render (quiet, 48000.0, {}).left, latency), "audio under the ceiling is bit-for-bit unchanged");
    check (isDelayedCopy (quiet.left, render (quiet, 48000.0, { .softClip = 0.5f }).left, latency),
           "soft clip leaves quiet audio bit-for-bit unchanged");

    const auto loud = stressSignal (48000.0, 2.0);
    check (isDelayedCopy (loud.left, render (loud, 48000.0, { .loudnessDb = 12.0f, .bypassed = true }).left, latency),
           "bypass is bit-for-bit the original, in time");

    for (const auto sampleRate : { 44100.0, 48000.0, 96000.0 })
    {
        const auto harsh = stressSignal (sampleRate, 1.0);
        const Stereo musical { audibleBand (harsh.left, sampleRate), audibleBand (harsh.right, sampleRate) };

        for (const auto softClip : { 0.0f, 0.5f, 1.0f })
            for (const auto drive : { 6.0f, 18.0f })
            {
                const Settings settings { .softClip = softClip, .loudnessDb = drive, .ceilingDb = -1.0f };
                const auto peakOf = [&] (const Stereo& in)
                {
                    const auto out = render (in, sampleRate, settings);
                    return std::max (referenceTruePeak (out.left), referenceTruePeak (out.right));
                };
                const auto peak = peakOf (musical), extreme = peakOf (harsh);
                std::printf ("      %.0f Hz, clip %.0f%%, +%.0f dB: true peak %.3f dBTP (with ultrasonic noise %.3f)\n",
                             sampleRate, 100.0 * static_cast<double> (softClip), static_cast<double> (drive), peak, extreme);
                check (peak <= -1.0, "true peak stays under a -1 dB ceiling");
                check (extreme < 0.0, "even white noise and clicks up to the frequency limit never pass 0 dBTP");
            }
    }

    const Settings driven { .softClip = 0.5f, .loudnessDb = 9.0f };
    const auto a = render (loud, 48000.0, driven, 512), b = render (loud, 48000.0, driven, 37);
    float difference = 0.0f;
    for (size_t i = 0; i < a.left.size(); ++i)
        difference = std::max (difference, std::abs (a.left[i] - b.left[i]));
    check (difference < 1.0e-5f, "result does not depend on the host's block size");

    // Linked limiting must not move the stereo image.
    Stereo offCentre { sine (48000.0, 200.0, 1.0, 1.0), sine (48000.0, 200.0, 1.0, 0.5) };
    const auto limited = render (offCentre, 48000.0, { .loudnessDb = 6.0f });
    float drift = 0.0f;
    for (size_t i = 0; i < limited.left.size(); ++i)
        drift = std::max (drift, std::abs (limited.left[i] - 2.0f * limited.right[i]));
    check (drift < 1.0e-5f, "limiting keeps the left/right balance");

    // After a loud burst, the limiter must return to doing nothing at all.
    auto burst = quiet;
    burst.left.resize (48000 * 12, 0.05f);
    burst.right.resize (48000 * 12, 0.05f);
    burst.left[1000] = 4.0f;
    const auto recovered = render (burst, 48000.0, {});
    check (std::equal_to<> {} (recovered.left.back(), 0.05f), "limiter releases completely");

    auto broken = quiet;
    broken.left[5000] = std::numeric_limits<float>::quiet_NaN();
    broken.right[6000] = std::numeric_limits<float>::infinity();
    const auto repaired = render (broken, 48000.0, driven);
    bool finite = true;
    for (size_t i = 0; i < repaired.left.size(); ++i)
        finite = finite && std::isfinite (repaired.left[i]) && std::isfinite (repaired.right[i]);
    check (finite && std::abs (repaired.left[90000]) > 0.0f, "invalid input samples do not break the output");
}

/** Level in dB of one frequency, measured after the first 0.1 s. */
double toneLevel (const Signal& s, double sampleRate, double frequency)
{
    double re = 0.0, im = 0.0, window = 0.0;
    const auto first = static_cast<size_t> (0.1 * sampleRate);
    const auto length = static_cast<double> (s.size() - first);
    for (size_t i = first; i < s.size(); ++i)
    {
        const auto w = 0.5 - 0.5 * std::cos (2.0 * endstage::pi * static_cast<double> (i - first) / length);
        const auto angle = 2.0 * endstage::pi * frequency * static_cast<double> (i) / sampleRate;
        re += w * static_cast<double> (s[i]) * std::cos (angle);
        im += w * static_cast<double> (s[i]) * std::sin (angle);
        window += w;
    }
    return 20.0 * std::log10 (2.0 * std::hypot (re, im) / window + 1.0e-12);
}

/** A clipped high tone creates harmonics above the audible range; they must not fold back as false notes. */
void testClipperAliasing()
{
    constexpr double sampleRate = 48000.0, frequency = 7000.0;
    const auto tone = sine (sampleRate, frequency, 1.0, 1.0);
    const auto level = [] (const Signal& s, double f) { return toneLevel (s, sampleRate, f); };

    Stereo clipped { tone, tone };
    endstage::SoftClipper clipper;
    clipper.prepare();
    inChunks (clipped, endstage::chunkSize, [&] (float* const* io, int n) { clipper.process (io, 2, n, 0.7f, 1.0f); });

    auto naive = tone;
    for (auto& v : naive)
        v = std::clamp (v, -0.7f, 0.7f);

    // The 5th harmonic, 35 kHz, folds to 13 kHz; the 7th, 49 kHz, folds to 1 kHz.
    for (const auto alias : { 13000.0, 1000.0 })
    {
        const auto ours = level (clipped.left, alias) - level (clipped.left, frequency);
        std::printf ("      false tone at %.0f Hz: %.1f dB (plain clipping: %.1f dB)\n",
                     alias, ours, level (naive, alias) - level (naive, frequency));
        check (ours < -65.0, "clipping adds no audible false tones");
    }
}
/** Runs audio through one section of the chain on its own. */
template <typename Section>
Stereo through (Stereo s, double sampleRate, const typename Section::Settings& settings)
{
    Section section;
    section.prepare (sampleRate, settings);
    inChunks (s, endstage::chunkSize, [&] (float* const* io, int n) { section.process (io, 2, n); });
    return s;
}

using Complex = std::complex<double>;

void testEqualiser()
{
    using Settings = endstage::Equaliser::Settings;

    // Textbook analogue filters, written independently of the design code.
    const auto bell = [] (Complex s, double a, double q) { return (s * s + s * (a / q) + 1.0) / (s * s + s / (a * q) + 1.0); };
    const auto lowShelf = [] (Complex s, double a, double q)
    {
        const auto m = s * (std::sqrt (a) / q);
        return a * (s * s + m + a) / (a * s * s + m + 1.0);
    };

    struct Case { const char* name; Settings settings; std::function<Complex (double)> analogue; double limit; };
    const auto at = [] (double f, double centre) { return Complex (0.0, f / centre); };
    const auto up = std::pow (10.0, 6.0 / 40.0), down = 1.0 / up;

    const std::vector<Case> cases {
        { "Low +6 dB", { .lowDb = 6.0f }, [&] (double f) { return lowShelf (at (f, 100.0), up, 0.7); }, 0.1 },
        { "Low -6 dB", { .lowDb = -6.0f }, [&] (double f) { return lowShelf (at (f, 100.0), down, 0.7); }, 0.1 },
        { "Mid +6 dB at 300 Hz", { .midDb = 6.0f, .midHz = 300.0f }, [&] (double f) { return bell (at (f, 300.0), up, 0.8); }, 0.1 },
        { "Mid -6 dB at 6 kHz", { .midDb = -6.0f, .midHz = 6000.0f }, [&] (double f) { return bell (at (f, 6000.0), down, 0.8); }, 0.5 },
        { "High +6 dB", { .highDb = 6.0f }, [&] (double f) { return lowShelf (1.0 / at (f, 8000.0), up, 0.7); }, 0.5 },
        { "High -6 dB", { .highDb = -6.0f }, [&] (double f) { return lowShelf (1.0 / at (f, 8000.0), down, 0.7); }, 0.5 },
        { "Tone +6 dB", { .toneDb = 6.0f }, [&] (double f) { return lowShelf (1.0 / at (f, 700.0), up, 0.5) / up; }, 0.1 },
        { "Low cut 30 Hz", { .lowCutHz = 30.0f }, [&] (double f) { const auto s = at (f, 30.0); return s * s / (s * s + std::sqrt (2.0) * s + 1.0); }, 0.1 },
    };

    for (const auto sampleRate : { 44100.0, 48000.0, 96000.0 })
        for (const auto& c : cases)
        {
            Stereo impulse { Signal (static_cast<size_t> (sampleRate)), Signal (static_cast<size_t> (sampleRate)) };
            impulse.left[0] = impulse.right[0] = 1.0f;
            const auto out = through<endstage::Equaliser> (impulse, sampleRate, c.settings);

            double worst = 0.0;
            for (double f = 20.0; f < 20001.0; f *= std::pow (1000.0, 1.0 / 30.0))
            {
                Complex sum;
                for (size_t i = 0; i < out.left.size(); ++i)
                    sum += static_cast<double> (out.left[i]) * std::polar (1.0, -2.0 * endstage::pi * f * static_cast<double> (i) / sampleRate);
                worst = std::max (worst, std::abs (20.0 * std::log10 (std::abs (sum) / std::abs (c.analogue (f)))));
            }
            std::printf ("      %.0f Hz, %s: at most %.3f dB from the analogue curve, 20 Hz to 20 kHz\n", sampleRate, c.name, worst);
            check (worst < c.limit && out.left == out.right, "EQ band follows the analogue curve, equally on both sides");
        }
}

double rms (const Signal& s, double from, double to)
{
    const auto first = static_cast<size_t> (from * 48000.0), last = static_cast<size_t> (to * 48000.0);
    double sum = 0.0;
    for (auto i = first; i < last; ++i)
        sum += static_cast<double> (s[i]) * static_cast<double> (s[i]);
    return 10.0 * std::log10 (sum / static_cast<double> (last - first) + 1.0e-20);
}

void testGlue()
{
    using endstage::Glue;
    const auto change = [] (double frequency, double db, Glue::Settings settings)
    {
        const auto tone = sine (48000.0, frequency, 5.0, std::pow (10.0, db / 20.0));
        return rms (through<Glue> ({ tone, tone }, 48000.0, settings).left, 4.0, 5.0) - rms (tone, 4.0, 5.0);
    };

    const auto loud = change (1000.0, 0.0, { .amount = 1.0f }), typical = change (1000.0, -12.0, { .amount = 1.0f });
    std::printf ("      at 100%%: a 0 dB tone changes by %.2f dB, a -12 dB tone by %.2f dB\n", loud, typical);
    check (within (typical, 0.0, 0.2, 0.2), "make-up gain keeps a typical level unchanged");
    check (within (loud - typical, -6.0, 0.3, 0.3), "12 dB more input gives 6 dB more output: a 2:1 ratio");

    const auto half = change (1000.0, 0.0, { .amount = 1.0f, .mix = 0.5f });
    check (half > loud + 0.5 && half < 0.0, "mix blends in the uncompressed signal");
    check (std::abs (change (1000.0, 0.0, { .amount = 1.0f, .mix = 0.0f })) < 0.001, "0% mix changes nothing");
    check (change (40.0, 0.0, { .amount = 1.0f }) > loud + 3.0, "deep bass triggers far less compression");

    for (const auto f : { 60.0, 100.0, 200.0 })
    {
        const auto tone = sine (48000.0, f, 5.0, 0.7);
        auto out = through<Glue> ({ tone, tone }, 48000.0, { .amount = 1.0f }).left;
        out.erase (out.begin(), out.begin() + 3 * 48000);
        const auto distortion = std::max (toneLevel (out, 48000.0, 2.0 * f), toneLevel (out, 48000.0, 3.0 * f)) - toneLevel (out, 48000.0, f);
        std::printf ("      %.0f Hz bass at 100%%: distortion %.1f dB\n", f, distortion);
        check (distortion < -50.0, "heavy compression keeps bass clean");
    }

    const auto left = sine (48000.0, 500.0, 1.0, 0.9);
    auto right = left;
    for (auto& v : right)
        v *= 0.5f;
    const auto out = through<Glue> ({ left, right }, 48000.0, { .amount = 1.0f });
    float drift = 0.0f;
    for (size_t i = 0; i < left.size(); ++i)
        drift = std::max (drift, std::abs (out.left[i] - 2.0f * out.right[i]));
    check (drift < 1.0e-5f, "compression keeps the left/right balance");
}

void testWarmth()
{
    using endstage::Warmth;
    const auto tape = Warmth::Settings { .amount = 1.0f }, tube = Warmth::Settings { .amount = 1.0f, .type = Warmth::Type::tube };

    const auto tone = sine (48000.0, 1000.0, 1.0, 0.5);
    const auto harmonic = [&] (const Warmth::Settings& s, int n)
    {
        const auto out = through<Warmth> ({ tone, tone }, 48000.0, s).left;
        return toneLevel (out, 48000.0, 1000.0 * n) - toneLevel (out, 48000.0, 1000.0);
    };
    std::printf ("      -6 dB tone at 100%%: tape 2nd %.1f, 3rd %.1f dB; tube 2nd %.1f, 3rd %.1f dB\n",
                 harmonic (tape, 2), harmonic (tape, 3), harmonic (tube, 2), harmonic (tube, 3));
    check (harmonic (tape, 2) < -90.0 && within (harmonic (tape, 3), -32.0, 4.0, 4.0), "tape adds the third harmonic");
    check (within (harmonic (tube, 2), -29.0, 4.0, 4.0) && harmonic (tube, 3) < harmonic (tube, 2) - 6.0, "tube adds mostly the second harmonic");

    const auto out = through<Warmth> ({ tone, tone }, 48000.0, tube).left;
    double sum = 0.0;
    for (size_t i = 24000; i < out.size(); ++i)
        sum += static_cast<double> (out[i]);
    check (std::abs (sum / 24000.0) < 0.0005, "tube does not shift the centre line");

    // 15 kHz: its harmonics lie above hearing, so anything else audible is a false tone.
    for (const auto& s : { tape, tube })
        for (const auto peak : { 0.5, 1.0 })
        {
            const auto high = sine (48000.0, 15000.0, 1.0, peak);
            const auto warm = through<Warmth> ({ high, high }, 48000.0, s).left;
            double worst = -200.0;
            for (double f = 500.0; f < 20001.0; f += 500.0)
                if (std::abs (f - 15000.0) > 1.0)
                    worst = std::max (worst, toneLevel (warm, 48000.0, f) - toneLevel (warm, 48000.0, 15000.0));
            std::printf ("      15 kHz tone at %.0f dB, %s 100%%: worst false tone %.1f dB\n", 20.0 * std::log10 (peak),
                         s.type == Warmth::Type::tape ? "tape" : "tube", worst);
            check (worst < (peak < 0.9 ? -80.0 : -60.0), "warmth adds no audible false tones");
        }
}

void testWidth()
{
    using endstage::Width;
    const auto s = stressSignal (48000.0, 1.0);

    const auto wide = through<Width> (s, 48000.0, { .width = 1.7f, .monoBassHz = 150.0f });
    float difference = 0.0f;
    for (size_t i = 0; i < s.left.size(); ++i)
        difference = std::max (difference, std::abs ((wide.left[i] + wide.right[i]) - (s.left[i] + s.right[i])));
    check (difference < 1.0e-5f, "width never changes the mono sum");

    const auto mono = through<Width> (s, 48000.0, { .width = 0.0f });
    difference = 0.0f;
    for (size_t i = 0; i < s.left.size(); ++i)
        difference = std::max (difference, std::abs (mono.left[i] - mono.right[i]));
    check (difference < 1.0e-6f, "0% width is mono");

    const auto sideChange = [] (double f)
    {
        const auto tone = sine (48000.0, f, 1.0, 0.5);
        auto opposite = tone;
        for (auto& v : opposite)
            v = -v;
        return toneLevel (through<Width> ({ tone, opposite }, 48000.0, { .monoBassHz = 120.0f }).left, 48000.0, f) - toneLevel (tone, 48000.0, f);
    };
    check (sideChange (30.0) < -20.0 && within (sideChange (120.0), -3.0, 0.1, 0.1) && sideChange (1000.0) > -0.05,
           "mono bass removes stereo difference only from the lows");
}

void testWholeChain()
{
    using endstage::Settings;
    using endstage::Warmth;
    Settings all { .inputDb = 1.0f,
                   .eq = { .lowCutHz = 30.0f, .toneDb = 2.0f, .lowDb = 3.0f, .midDb = -3.0f, .highDb = 4.0f, .midHz = 400.0f },
                   .glue = { .amount = 0.7f, .mix = 0.8f },
                   .warmth = { .amount = 0.8f },
                   .width = { .width = 1.4f, .monoBassHz = 120.0f },
                   .softClip = 0.5f,
                   .loudnessDb = 8.0f };

    const auto loud = stressSignal (48000.0, 2.0);
    const auto a = render (loud, 48000.0, all, 512), b = render (loud, 48000.0, all, 37);
    float difference = 0.0f;
    for (size_t i = 0; i < a.left.size(); ++i)
        difference = std::max (difference, std::abs (a.left[i] - b.left[i]));
    check (difference < 1.0e-4f, "with everything on, the result does not depend on the host's block size");

    for (const auto sampleRate : { 44100.0, 48000.0, 96000.0 })
        for (const auto type : { Warmth::Type::tape, Warmth::Type::tube })
        {
            const auto harsh = stressSignal (sampleRate, 1.0);
            all.warmth.type = type;
            const auto out = render ({ audibleBand (harsh.left, sampleRate), audibleBand (harsh.right, sampleRate) }, sampleRate, all);
            const auto peak = std::max (referenceTruePeak (out.left), referenceTruePeak (out.right));
            std::printf ("      %.0f Hz, everything on: true peak %.3f dBTP\n", sampleRate, peak);
            check (peak <= -1.0, "with everything on, true peak stays under the ceiling");
        }

    auto off = all;
    off.inputDb = off.softClip = off.loudnessDb = 0.0f;
    off.eq.on = off.glue.on = off.warmth.on = off.width.on = false;
    auto quiet = loud;
    for (auto* side : { &quiet.left, &quiet.right })
        for (auto& v : *side)
            v *= 0.1f;
    check (isDelayedCopy (quiet.left, render (quiet, 48000.0, off).left, latencyAt (48000.0)), "switched-off sections are skipped bit for bit");

    // Turn everything on, change type, then off again while a pure tone plays; a click would show up as high frequencies.
    auto on = all;
    on.softClip = on.loudnessDb = on.inputDb = 0.0f;
    on.warmth.type = Warmth::Type::tape;
    auto other = on;
    other.warmth.type = Warmth::Type::tube;
    other.eq.midHz = 4000.0f;
    other.eq.midDb = 5.0f;
    Stereo moving { sine (48000.0, 200.0, 4.0, 0.3), sine (48000.0, 200.0, 4.0, 0.3, 0.5) };
    endstage::MasteringChain chain;
    chain.prepare (48000.0, off);
    int position = 0;
    inChunks (moving, 256, [&] (float* const* io, int n)
    {
        const auto t = position / 48000.0;
        chain.process (io, 2, n, t < 1.0 ? off : t < 2.0 ? on : t < 3.0 ? other : off);
        position += n;
    });

    endstage::Biquad highs, highs2;
    highs.reset (endstage::design::highPass (48000.0, 6000.0));
    highs2.reset (endstage::design::highPass (48000.0, 6000.0));
    auto remainder = moving;
    inChunks (remainder, 64, [&] (float* const* io, int n) { highs.process (io, 2, n); highs2.process (io, 2, n); });
    float click = 0.0f;
    for (size_t i = 24000; i < remainder.left.size(); ++i)
        click = std::max (click, std::abs (remainder.left[i]));
    std::printf ("      switching every section on, over and off: loudest click %.1f dB\n", 20.0 * std::log10 (static_cast<double> (click)));
    check (click < 0.0005f, "switching sections and types never clicks");

    const auto settled = render (loud, 48000.0, all);
    check (std::all_of (settled.left.begin(), settled.left.end(), [] (float v) { return std::isfinite (v); }), "everything on stays finite");
}
/** Noise with exactly the tone a template aims for, optionally changed by an EQ. */
endstage::analysis::Audio shapedNoise (const endstage::Template& t, double sampleRate, const endstage::Equaliser::Settings& change, double level)
{
    // Built from many sines, three per third-octave band, so its tone is known exactly.
    std::mt19937 random (3);
    std::uniform_real_distribution<double> angle (0.0, 2.0 * endstage::pi);
    Stereo s { Signal (static_cast<size_t> (6.0 * sampleRate)), Signal (static_cast<size_t> (6.0 * sampleRate)) };

    for (size_t b = 0; b < endstage::bands::count; ++b)
        for (const auto detune : { 0.92, 1.0, 1.08 })
        {
            const auto amplitude = level * std::pow (10.0, endstage::toneTarget (t, endstage::bands::centre (b)) / 20.0);
            const auto step = 2.0 * endstage::pi * endstage::bands::centre (b) * detune / sampleRate;
            const auto a = angle (random), c = angle (random);
            for (size_t i = 0; i < s.left.size(); ++i)
            {
                s.left[i] += static_cast<float> (amplitude * std::sin (step * static_cast<double> (i) + a));
                s.right[i] += static_cast<float> (amplitude * std::sin (step * static_cast<double> (i) + c));
            }
        }

    s = through<endstage::Equaliser> (s, sampleRate, change);
    return { s.left, s.right, sampleRate, 2 };
}

void testAnalysis()
{
    using namespace endstage;
    const auto& pop = templates[1];

    for (const auto sampleRate : { 44100.0, 96000.0 })
    {
        const auto even = analysis::suggestTone (analysis::measureTone (shapedNoise (pop, sampleRate, {}, 0.02)), pop);
        std::printf ("      %.0f Hz, already on target: low %.1f, mid %.1f, high %.1f dB\n", sampleRate,
                     static_cast<double> (even.lowDb), static_cast<double> (even.midDb), static_cast<double> (even.highDb));
        check (std::abs (even.lowDb) + std::abs (even.midDb) + std::abs (even.highDb) < 0.7f, "a balanced track gets almost no EQ");

        const auto fix = analysis::suggestTone (
            analysis::measureTone (shapedNoise (pop, sampleRate, { .lowDb = 2.5f, .midDb = 2.0f, .highDb = -2.5f, .midHz = 400.0f }, 0.02)), pop);
        std::printf ("      boomy, muddy, dull track: low %.1f, mid %.1f at %.0f Hz, high %.1f dB\n", static_cast<double> (fix.lowDb),
                     static_cast<double> (fix.midDb), static_cast<double> (fix.midHz), static_cast<double> (fix.highDb));
        check (within (static_cast<double> (fix.lowDb), -2.5, 0.8, 0.8) && within (static_cast<double> (fix.midDb), -2.0, 0.8, 0.8)
                   && within (static_cast<double> (fix.highDb), 2.5, 0.8, 0.8) && fix.midHz > 280.0f && fix.midHz < 560.0f,
               "Analyse finds and corrects known tone problems");
    }

    const auto extreme = analysis::suggestTone (analysis::measureTone (shapedNoise (pop, 48000.0, { .lowDb = 6.0f, .highDb = -6.0f }, 0.02)), pop);
    check (extreme.lowDb >= -3.0f && extreme.highDb <= 3.0f && extreme.lowDb < -2.0f && extreme.highDb > 2.0f, "suggestions never exceed 3 dB");

    const auto audio = shapedNoise (pop, 48000.0, {}, 0.01);
    for (const auto& target : { targets[0], targets[1], targets[2] })
        for (const auto level : { 0.25f, 4.0f }) // a quiet mix and a loud one
        {
            auto scaled = audio;
            for (auto* side : { &scaled.left, &scaled.right })
                for (auto& v : *side)
                    v *= level;
            Settings settings { .glue = { .amount = 0.3f }, .warmth = { .amount = 0.3f }, .softClip = 0.3f, .ceilingDb = target.ceilingDb };
            settings.inputDb = analysis::suggestInput (analysis::measureLoudness (scaled));
            const auto s = analysis::suggestLoudness (scaled, settings, target.lufs, [] { return false; });
            std::printf ("      %s: input %+.1f dB, loudness %.1f dB gives %.2f LUFS\n", target.name, static_cast<double> (settings.inputDb),
                         static_cast<double> (s.loudnessDb), static_cast<double> (s.lufs));
            check (std::abs (s.lufs - target.lufs) < 0.3f, "the suggested loudness lands on the target");
        }

    for (const auto& t : templates)
        check (t.glue <= 1.0f && t.warmth <= 1.0f && t.softClip <= 1.0f && t.width <= 1.3f && t.lowCutHz <= 40.0f, t.name);
}

void testVolumeMatch()
{
    using endstage::Settings;
    const auto noise = shapedNoise (endstage::templates[1], 48000.0, {}, 0.02);
    const Stereo audio { noise.left, noise.right };
    const auto loudness = [] (Stereo s)
    {
        s.left.erase (s.left.begin(), s.left.begin() + 96000);
        s.right.erase (s.right.begin(), s.right.begin() + 96000);
        return static_cast<double> (measure (s, 48000.0).integrated);
    };

    for (const auto gain : { 9.0f, -6.0f }) // a master louder than the original, and a quieter one
    {
        Settings settings { .inputDb = gain, .matchVolume = true };
        const auto mastered = render (audio, 48000.0, settings);
        settings.bypassed = true;
        const auto original = render (audio, 48000.0, settings);
        std::printf ("      %+.0f dB master: %.2f LUFS against %.2f for the original\n", static_cast<double> (gain), loudness (mastered), loudness (original));
        check (std::abs (loudness (mastered) - loudness (original)) < 0.2, "volume match makes both equally loud");
        check (loudness (mastered) < loudness (audio) + 0.2, "volume match only ever turns down");
    }

    const Settings off { .loudnessDb = 6.0f };
    auto toggled = audio;
    endstage::MasteringChain chain;
    chain.prepare (48000.0, off);
    int position = 0;
    inChunks (toggled, 512, [&] (float* const* io, int n)
    {
        auto s = off;
        s.matchVolume = position > 48000 && position < 144000;
        chain.process (io, 2, n, s);
        position += n;
    });
    check (std::equal_to<> {} (toggled.left.back(), render (audio, 48000.0, off).left.back()), "turning volume match off restores the exact master");
}
} // namespace

/** Runs every group, or only the one named, so CTest can run them side by side. */
int main (int argc, char** argv)
{
    struct Group { const char* name; void (*run)(); };
    constexpr Group groups[] { { "gain", testSmoothedGain }, { "meter", testLoudnessMeter }, { "loudness", testChain },
                               { "clipper", testClipperAliasing }, { "eq", testEqualiser }, { "glue", testGlue },
                               { "warmth", testWarmth }, { "width", testWidth }, { "chain", testWholeChain },
                               { "analysis", testAnalysis }, { "match", testVolumeMatch } };
    bool found = false;

    for (const auto& group : groups)
        if (argc < 2 || std::string_view (argv[1]) == group.name)
        {
            group.run();
            found = true;
        }

    check (found, "test group exists");
    std::printf ("%d failure(s)\n", failures);
    return failures == 0 ? 0 : 1;
}
