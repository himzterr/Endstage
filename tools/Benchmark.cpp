// Measures how much of one CPU core the mastering chain needs in real time.

#include <endstage/MasteringChain.h>

#include <chrono>
#include <cstdio>
#include <random>

int main()
{
    constexpr double sampleRate = 48000.0, seconds = 20.0;
    constexpr int blockSize = 256;

    std::mt19937 random (1);
    std::normal_distribution<float> noise (0.0f, 0.2f);
    std::vector<float> source (static_cast<size_t> (sampleRate));
    for (auto& v : source)
        v = noise (random);

    const auto run = [&] (const char* name, const endstage::Settings& settings)
    {
        endstage::MasteringChain chain;
        chain.prepare (sampleRate, settings);

        std::vector<float> left (blockSize), right (blockSize);
        float* io[] { left.data(), right.data() };
        const auto blocks = static_cast<int> (sampleRate * seconds) / blockSize;
        double total = 0.0, worst = 0.0;

        for (int b = 0; b < blocks; ++b)
        {
            const auto offset = static_cast<size_t> (b * 97 % 40000);
            std::copy_n (source.data() + offset, blockSize, left.data());
            std::copy_n (source.data() + offset + 1000, blockSize, right.data());

            const auto start = std::chrono::steady_clock::now();
            chain.process (io, 2, blockSize, settings);
            const std::chrono::duration<double> taken = std::chrono::steady_clock::now() - start;
            total += taken.count();
            worst = std::max (worst, taken.count());
        }

        std::printf ("%-28s %.3f%% of one core, slowest block %.2f%% of its time limit\n",
                     name, 100.0 * total / seconds, 100.0 * worst * sampleRate / blockSize);
    };

    const endstage::Equaliser::Settings fullEq { .lowCutHz = 30.0f, .toneDb = 1.0f, .lowDb = 2.0f, .midDb = -2.0f, .highDb = 2.0f };

    run ("(warm-up)", {});
    run ("Everything idle", { .inputDb = -20.0f });
    run ("EQ, all bands", { .inputDb = -20.0f, .eq = fullEq });
    run ("Glue", { .inputDb = -20.0f, .glue = { .amount = 0.5f } });
    run ("Warmth, tape", { .inputDb = -20.0f, .warmth = { .amount = 0.5f } });
    run ("Warmth, tube", { .inputDb = -20.0f, .warmth = { .amount = 0.5f, .type = endstage::Warmth::Type::tube } });
    run ("Width and mono bass", { .inputDb = -20.0f, .width = { .width = 1.2f, .monoBassHz = 120.0f } });
    run ("Limiting", { .loudnessDb = 12.0f });
    run ("Soft clip and limiting", { .softClip = 0.7f, .loudnessDb = 12.0f });
    run ("Everything on", { .eq = fullEq, .glue = { .amount = 0.5f }, .warmth = { .amount = 0.5f },
                            .width = { .width = 1.2f, .monoBassHz = 120.0f }, .softClip = 0.7f, .loudnessDb = 12.0f });
}
