// KASET engine load at the heaviest setting: 4th dub, every control at full, stereo, block 512. Best of 7, 10 s of noise.
#include "../Source/KasetEngine.h"   // build: clang++ -std=c++17 -O3 tools/cpu_load_heaviest.cpp
#include <chrono>
#include <cstdio>
#include <memory>
#include <random>
using namespace kaset;
int main()
{
    for (double sr : { 44100.0, 48000.0, 96000.0, 192000.0 })
    {
        const size_t n = (size_t) (sr * 10); std::vector<float> x (n); std::mt19937 g (7); std::uniform_real_distribution<float> u (-0.3f, 0.3f);
        for (auto& v : x) v = u (g);
        std::printf ("%6.0f Hz:", sr);
        for (int mode = 0; mode < 3; ++mode)   // 0 = 1.1 tape, 1 = 2.0 tape, 2 = 2.0 tape with TRACK
        {
            Controls c; c.generation = 5; c.tape = TapeType::metal; c.wow = c.flutter = c.drive = c.hiss = c.wear = 1.0f; c.strong = mode > 0;
            double best = 1e9; float sink = 0;
            for (int rep = 0; rep < 7; ++rep)
            {
                auto e = std::make_unique<KasetEngine>(); e->prepare (sr); e->setTrack (mode == 2);
                auto l = x, r = x;
                const auto t = std::chrono::steady_clock::now();
                for (size_t p = 0; p < n; p += 512) e->process (&l[p], &r[p], (int) std::min<size_t> (512, n - p), c);
                best = std::min (best, std::chrono::duration<double> (std::chrono::steady_clock::now() - t).count());
                sink += l.back();
            }
            std::printf ("  %s %5.2f %%", mode == 0 ? "1.1" : mode == 1 ? "2.0" : "2.0+TRACK", 100.0 * best / 10.0);
            if (sink == 12345.f) std::printf ("!");
        }
        std::printf ("\n");
    }
}
