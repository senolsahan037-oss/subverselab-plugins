// engine_measure: the 1.1.0 tape against the 2.0 tape. False tones, frequency response, alignment, harmonics, load. Plain C++.
#include "../Source/KasetEngine.h"
#include <chrono>
#include <complex>
#include <cstdio>
#include <memory>
using namespace kaset;
static std::vector<float> run (const std::vector<float>& x, double sr, Controls c, bool track = false)
{
    auto e = std::make_unique<KasetEngine>(); e->prepare (sr); e->setTrack (track);
    auto l = x, r = x;
    for (size_t p = 0; p < x.size(); p += 512) e->process (&l[p], &r[p], (int) std::min<size_t> (512, x.size() - p), c);
    return l;
}
static double magAt (const std::vector<float>& y, double hz, double sr, size_t from, size_t n)
{
    std::complex<double> s = 0; double g = 0;
    for (size_t i = 0; i < n; ++i) { const double t = (double) i / n, w = 0.35875 - 0.48829 * std::cos (2 * M_PI * t) + 0.14128 * std::cos (4 * M_PI * t) - 0.01168 * std::cos (6 * M_PI * t); s += (double) y[from + i] * w * std::polar (1.0, -2 * M_PI * hz * i / sr); g += w; }
    return 2.0 * std::abs (s) / g;
}
int main()
{
    const double sr = 48000; const int n = 96000;
    Controls clean; clean.wow = clean.flutter = clean.hiss = clean.wear = 0; clean.drive = 0.55f;
    for (double f0 : { 5000.0, 7000.0, 9000.0 }) for (int gen : { 1, 3, 5 })
    {
        std::vector<float> x (n); for (int i = 0; i < n; ++i) x[i] = 0.5f * (float) std::sin (2 * M_PI * f0 * i / sr);
        std::printf ("false tones %5.0f Hz gen %d:", f0, gen);
        for (bool s : { false, true })
        {
            auto c = clean; c.generation = gen; c.strong = s; auto y = run (x, sr, c);
            const double f = magAt (y, f0, sr, 24000, 65536); double worst = 0, at = 0;
            for (int h = 2; h < 14; ++h) { double a = std::fmod (h * f0, sr); if (a > sr / 2) a = sr - a; if (h * f0 < sr / 2 || a < 60 || std::fabs (std::remainder (a, f0)) < 20) continue; const double m = magAt (y, a, sr, 24000, 65536); if (m > worst) { worst = m; at = a; } }
            std::printf ("  %s %6.1f dB (%5.0f Hz)", s ? "2.0" : "1.1", 20 * std::log10 (worst / f + 1e-9), at);
        }
        std::printf ("\n");
    }
    for (int gen : { 1, 3, 5 }) for (int tp = 0; tp < 3; ++tp)
    {
        std::vector<float> x (8192); x[1000] = 0.02f;
        std::printf ("response gen %d tape %d:", gen, tp);
        auto c = clean; c.generation = gen; c.tape = (TapeType) tp; auto a = run (x, sr, c); c.strong = true; auto b = run (x, sr, c);
        for (double f : { 50., 100., 1000., 3000., 6000., 9000., 12000., 15000. })
        {
            std::complex<double> sa = 0, sb = 0; for (int i = 0; i < 8192; ++i) { auto e = std::polar (1.0, -2 * M_PI * f * i / sr); sa += (double) a[i] * e; sb += (double) b[i] * e; }
            std::printf (" %5.0f:%+5.1f/%+5.1f", f, 20 * std::log10 (std::abs (sa) / .02), 20 * std::log10 (std::abs (sb) / .02));
        }
        int pa = 0, pb = 0; for (int i = 0; i < 8192; ++i) { if (std::fabs (a[i]) > std::fabs (a[pa])) pa = i; if (std::fabs (b[i]) > std::fabs (b[pb])) pb = i; }
        for (double f : { 200., 1000. }) { std::complex<double> sa = 0, sb = 0; for (int i = 0; i < 8192; ++i) { auto e = std::polar (1.0, -2 * M_PI * f * i / sr); sa += (double) a[i] * e; sb += (double) b[i] * e; } std::printf ("  late at %.0f Hz %+.2f smp", f, -std::arg (sb / sa) / (2 * M_PI * f) * sr); }
        std::printf ("  peak at %d/%d\n", pa - 1000 - 720, pb - 1000 - 720);
    }
    for (double f0 : { 60.0, 220.0, 1000.0 }) for (float amp : { 0.1f, 0.5f })
    {
        std::vector<float> x (n); for (int i = 0; i < n; ++i) x[i] = amp * (float) std::sin (2 * M_PI * f0 * i / sr);
        std::printf ("harmonics %4.0f Hz at %.1f, gen 3:", f0, amp);
        for (bool s : { false, true }) { auto c = clean; c.strong = s; auto y = run (x, sr, c); const double f = magAt (y, f0, sr, 24000, 65536); std::printf ("  %s level %+5.1f dB, H2 %5.1f H3 %5.1f H4 %5.1f H5 %5.1f", s ? "2.0" : "1.1", 20 * std::log10 (f / amp), 20 * std::log10 (magAt (y, 2 * f0, sr, 24000, 65536) / f), 20 * std::log10 (magAt (y, 3 * f0, sr, 24000, 65536) / f), 20 * std::log10 (magAt (y, 4 * f0, sr, 24000, 65536) / f), 20 * std::log10 (magAt (y, 5 * f0, sr, 24000, 65536) / f)); }
        std::printf ("\n");
    }
    std::vector<float> x (480000); Rng r (7); for (auto& v : x) v = 0.3f * r.bipolar();
    Controls full; full.generation = 5; for (bool s : { false, true }) { full.strong = s; const auto t = std::chrono::steady_clock::now(); auto y = run (x, sr, full); std::printf ("load, 4th dub: %s %.1f %% of real time, last %f\n", s ? "2.0" : "1.1", 10.0 * std::chrono::duration<double> (std::chrono::steady_clock::now() - t).count(), y.back()); }
}
