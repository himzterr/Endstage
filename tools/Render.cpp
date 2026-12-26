// Masters raw 32-bit float stereo audio from stdin to stdout, for listening tests and comparisons.
// Example: ffmpeg -i song.wav -f f32le -ac 2 -ar 48000 - | endstage_render 48000 6 0.5 -1 > out.f32

#include <endstage/MasteringChain.h>

#include <cstdio>
#include <cstdlib>

int main (int argc, char** argv)
{
    if (argc != 5)
    {
        std::fprintf (stderr, "usage: endstage_render <sample rate> <loudness dB> <soft clip 0-1> <ceiling dB>\n");
        return 1;
    }

    const auto sampleRate = std::atof (argv[1]);
    endstage::Settings settings;
    settings.loudnessDb = static_cast<float> (std::atof (argv[2]));
    settings.softClip = static_cast<float> (std::atof (argv[3]));
    settings.ceilingDb = static_cast<float> (std::atof (argv[4]));

    endstage::MasteringChain chain;
    chain.prepare (sampleRate, settings);

    constexpr size_t blockSize = 512;
    std::vector<float> interleaved (2 * blockSize), left (blockSize), right (blockSize);
    float* io[] { left.data(), right.data() };

    while (const auto frames = std::fread (interleaved.data(), 2 * sizeof (float), blockSize, stdin))
    {
        for (size_t i = 0; i < frames; ++i)
        {
            left[i] = interleaved[2 * i];
            right[i] = interleaved[2 * i + 1];
        }

        chain.process (io, 2, static_cast<int> (frames), settings);

        for (size_t i = 0; i < frames; ++i)
        {
            interleaved[2 * i] = left[i];
            interleaved[2 * i + 1] = right[i];
        }

        std::fwrite (interleaved.data(), 2 * sizeof (float), frames, stdout);
    }

    const auto& r = chain.loudnessReadings();
    std::fprintf (stderr, "integrated %.2f LUFS, true peak %.2f dBTP\n",
                  static_cast<double> (r.integrated), static_cast<double> (r.truePeak));
}
