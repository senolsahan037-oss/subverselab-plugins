/*  Offline renderer for demo audio: runs TABAN's own engine (Source/TabanEngine.h, the same code the plug-in uses) over a file.
    Raw float32 interleaved stereo in on stdin, the same out on stdout; ffmpeg does the WAV conversion.

        c++ -std=c++17 -O2 -o build/render_raw tools/render_raw.cpp
        ffmpeg -i in.wav -f f32le -ac 2 -ar 48000 - | build/render_raw -18 12 12 250 0 48000 | ffmpeg -f f32le -ac 2 -ar 48000 -i - out.wav

    Arguments (TABAN 2): target dBFS, lift dB, cut dB, speed ms, output dB, sample rate. Added 2026-10-15 for the site
    demos (1.x: floor, output); not part of the plug-in.
*/
#include "../Source/TabanEngine.h"
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <vector>

using svl::TabanEngine;

int main (int argc, char** argv)
{
    TabanEngine::Parameters p;
    auto arg = [&] (int i, float d) { return argc > i ? (float) std::atof (argv[i]) : d; };
    p.targetDb = arg (1, -18.0f);
    p.liftDb   = arg (2, 12.0f);
    p.cutDb    = arg (3, 12.0f);
    p.speedMs  = arg (4, 250.0f);
    p.outputDb = arg (5, 0.0f);
    const double fs = argc > 6 ? std::atof (argv[6]) : 48000.0;
    constexpr int kBlock = 512;

    TabanEngine engine;
    engine.prepare (fs, kBlock);

    std::vector<float> inter (kBlock * 2), l (kBlock), r (kBlock), ol (kBlock), orr (kBlock);
    float maxLift = 0.0f, maxCut = 0.0f;
    for (;;)
    {
        const size_t frames = std::fread (inter.data(), sizeof (float) * 2, kBlock, stdin);
        if (frames == 0) break;
        for (size_t i = 0; i < frames; ++i) { l[i] = inter[2 * i]; r[i] = inter[2 * i + 1]; }
        const float* in[2] = { l.data(), r.data() };
        float* out[2] = { ol.data(), orr.data() };
        engine.process (in, out, 2, (int) frames, p);
        maxLift = std::max (maxLift, engine.getGainDb());
        maxCut = std::min (maxCut, engine.getGainDb());
        for (size_t i = 0; i < frames; ++i) { inter[2 * i] = ol[i]; inter[2 * i + 1] = orr[i]; }
        std::fwrite (inter.data(), sizeof (float) * 2, frames, stdout);
    }
    std::fprintf (stderr, "render_raw: target %.1f dBFS, lift %.1f, cut %.1f dB, speed %.0f ms, output %.1f dB; largest lift %+.1f dB, largest cut %+.1f dB\n",
                  p.targetDb, p.liftDb, p.cutDb, p.speedMs, p.outputDb, maxLift, maxCut);
    return 0;
}
