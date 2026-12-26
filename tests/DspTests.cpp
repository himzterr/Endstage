#include <endstage/MasteringChain.h>

#include <cstdio>
#include <functional>
#include <limits>
#include <random>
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

/** A clipped high tone creates harmonics above the audible range; they must not fold back as false notes. */
void testClipperAliasing()
{
    constexpr double sampleRate = 48000.0, frequency = 7000.0;
    const auto tone = sine (sampleRate, frequency, 1.0, 1.0);
    const auto level = [&] (const Signal& s, double f)
    {
        double re = 0.0, im = 0.0, window = 0.0;
        for (size_t i = 4800; i < 43200; ++i)
        {
            const auto w = 0.5 - 0.5 * std::cos (2.0 * endstage::pi * static_cast<double> (i - 4800) / 38400.0);
            const auto angle = 2.0 * endstage::pi * f * static_cast<double> (i) / sampleRate;
            re += w * static_cast<double> (s[i]) * std::cos (angle);
            im += w * static_cast<double> (s[i]) * std::sin (angle);
            window += w;
        }
        return 20.0 * std::log10 (2.0 * std::hypot (re, im) / window + 1.0e-12);
    };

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
} // namespace

int main()
{
    testSmoothedGain();
    testLoudnessMeter();
    testChain();
    testClipperAliasing();
    std::printf ("%d failure(s)\n", failures);
    return failures == 0 ? 0 : 1;
}
