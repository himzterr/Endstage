// Masters raw 32-bit float stereo audio from stdin to stdout, for listening tests and comparisons.
// Example: ffmpeg -i song.wav -f f32le -ac 2 -ar 48000 - | endstage_render 48000 loudness=6 warmth=0.3 tube=1 > out.f32

#include <endstage/MasteringChain.h>

#include <cstdio>
#include <cstdlib>
#include <map>
#include <string>

int main (int argc, char** argv)
{
    if (argc < 2)
    {
        std::fprintf (stderr, "usage: endstage_render <sample rate> [name=value ...]\n"
                              "names: input lowcut tone low mid midfreq high glue gluemix warmth tube width monobass softclip loudness ceiling\n"
                              "amounts run from 0 to 1 (width to 2); the rest are dB or Hz\n");
        return 1;
    }

    const auto sampleRate = std::atof (argv[1]);
    endstage::Settings settings;
    float tube = 0.0f;

    const std::map<std::string, float*> names {
        { "input", &settings.inputDb },        { "lowcut", &settings.eq.lowCutHz },    { "tone", &settings.eq.toneDb },
        { "low", &settings.eq.lowDb },         { "mid", &settings.eq.midDb },          { "midfreq", &settings.eq.midHz },
        { "high", &settings.eq.highDb },       { "glue", &settings.glue.amount },      { "gluemix", &settings.glue.mix },
        { "warmth", &settings.warmth.amount }, { "tube", &tube },                      { "width", &settings.width.width },
        { "monobass", &settings.width.monoBassHz }, { "softclip", &settings.softClip }, { "loudness", &settings.loudnessDb },
        { "ceiling", &settings.ceilingDb }
    };

    for (int i = 2; i < argc; ++i)
    {
        const std::string argument (argv[i]);
        const auto split = argument.find ('=');
        const auto found = names.find (argument.substr (0, split));

        if (split == std::string::npos || found == names.end())
        {
            std::fprintf (stderr, "unknown setting: %s\n", argv[i]);
            return 1;
        }

        *found->second = static_cast<float> (std::atof (argument.c_str() + split + 1));
    }

    if (tube > 0.5f)
        settings.warmth.type = endstage::Warmth::Type::tube;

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
