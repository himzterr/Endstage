#include <endstage/SmoothedGain.h>

#include <cmath>
#include <cstdio>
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
} // namespace

int main()
{
    testSmoothedGain();
    std::printf ("%d failure(s)\n", failures);
    return failures == 0 ? 0 : 1;
}
