/*  TABAN 2 engine self-test. Plain C++, no JUCE.

        c++ -std=c++17 -O2 -o build/test_taban_engine tests/test_taban_engine.cpp && ./build/test_taban_engine

    Every line prints the measured number and the limit. Exit code = number of failures.
    Levels are the engine's own detector level (short-term, high-passed at 100 Hz): for a sine above ~300 Hz that is
    its RMS, i.e. peak - 3.01 dB.
*/
#include "../Source/TabanEngine.h"
#include <cmath>
#include <cstdio>
#include <functional>
#include <random>
#include <vector>

namespace
{
double kFs = 48000.0;
constexpr double kPi = 3.14159265358979323846;
int failures = 0;

void check (bool ok, const char* name, const char* fmt, double a, double b = 0.0, double c = 0.0)
{
    char buf[512];
    std::snprintf (buf, sizeof buf, fmt, a, b, c);
    std::printf ("%s  %-36s %s\n", ok ? "PASS" : "FAIL", name, buf);
    failures += ok ? 0 : 1;
}

float amp (double db) { return (float) std::pow (10.0, db / 20.0); }
double toDb (double a) { return a > 0.0 ? 20.0 * std::log10 (a) : -999.0; }

struct Stereo { std::vector<float> l, r; };

/** A sine whose RMS is `rmsDb` dBFS. */
Stereo sine (double hz, double rmsDb, double seconds)
{
    const size_t n = (size_t) (seconds * kFs);
    Stereo s { std::vector<float> (n), std::vector<float> (n) };
    const float a = amp (rmsDb + 3.0103);
    for (size_t i = 0; i < n; ++i)
        s.l[i] = s.r[i] = a * (float) std::sin (2.0 * kPi * hz * (double) i / kFs);
    return s;
}

Stereo concat (std::initializer_list<Stereo> parts)
{
    Stereo s;
    for (const auto& p : parts) { s.l.insert (s.l.end(), p.l.begin(), p.l.end()); s.r.insert (s.r.end(), p.r.begin(), p.r.end()); }
    return s;
}

/** Runs the engine over a whole signal in blocks; params may change per block via the callback. */
Stereo run (const Stereo& in, svl::TabanEngine::Parameters p, int block = 512,
            std::function<void (size_t, svl::TabanEngine::Parameters&, svl::TabanEngine&)> each = {}, svl::TabanEngine* keep = nullptr)
{
    svl::TabanEngine local;
    auto& e = keep != nullptr ? *keep : local;
    e.prepare (kFs, block);
    Stereo out { std::vector<float> (in.l.size()), std::vector<float> (in.r.size()) };
    for (size_t pos = 0; pos < in.l.size(); pos += (size_t) block)
    {
        const int n = (int) std::min ((size_t) block, in.l.size() - pos);
        if (each) each (pos, p, e);
        const float* ins[2] { in.l.data() + pos, in.r.data() + pos };
        float* outs[2] { out.l.data() + pos, out.r.data() + pos };
        e.process (ins, outs, 2, n, p);
    }
    return out;
}

double rmsDb (const std::vector<float>& x, size_t from, size_t to)
{
    double s = 0.0; size_t n = 0;
    for (size_t i = from; i < to && i < x.size(); ++i, ++n) s += (double) x[i] * x[i];
    return n ? 10.0 * std::log10 (s / (double) n + 1e-30) : -999.0;
}

/** Distortion: residual after removing the best-fit scaled copy of the input, relative to the output. dB. */
double residualDb (const std::vector<float>& in, const std::vector<float>& out, size_t from, size_t to)
{
    double xy = 0.0, xx = 0.0, yy = 0.0;
    for (size_t i = from; i < to; ++i) { xy += (double) in[i] * out[i]; xx += (double) in[i] * in[i]; }
    const double g = xy / xx;
    double rr = 0.0;
    for (size_t i = from; i < to; ++i) { const double r = out[i] - g * in[i]; rr += r * r; yy += (double) out[i] * out[i]; }
    return 10.0 * std::log10 (rr / yy + 1e-30);
}

bool identical (const std::vector<float>& a, const std::vector<float>& b)
{
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); ++i) if (a[i] != b[i]) return false;
    return true;
}

/** Seconds from `from` until the per-block gain is within 10 % of the way from `start` to `end` dB (i.e. 90 % there). */
double t90 (const std::vector<float>& gainPerBlock, int block, size_t fromBlock, double start, double end)
{
    const double goal = start + 0.9 * (end - start);
    for (size_t b = fromBlock; b < gainPerBlock.size(); ++b)
        if ((end > start && gainPerBlock[b] >= goal) || (end < start && gainPerBlock[b] <= goal))
            return (double) (b - fromBlock) * block / kFs;
    return 99.0;
}
} // namespace

int main()
{
    using P = svl::TabanEngine::Parameters;
    std::printf ("TABAN 2 engine self-test, %.0f Hz\n", kFs);
    const size_t one = (size_t) kFs;

    // 1. LIFT and CUT at 0, OUTPUT 0: bit-identical.
    {
        const auto in = concat ({ sine (440.0, -40.0, 1.0), sine (440.0, -6.0, 1.0) });
        P p; p.liftDb = 0.0f; p.cutDb = 0.0f;
        const auto out = run (in, p);
        check (identical (in.l, out.l) && identical (in.r, out.r), "ranges 0: passes through", "bit-identical", 0);
    }
    // 2. IN off: bit-identical whatever the rest says.
    {
        const auto in = concat ({ sine (440.0, -40.0, 1.0), sine (440.0, -6.0, 1.0) });
        P p; p.outputDb = 6.0f; p.enabled = false;
        const auto out = run (in, p);
        check (identical (in.l, out.l), "IN off: passes through", "bit-identical", 0);
    }
    // 3. Quiet passage lifted to TARGET, loud passage pulled down to TARGET (1 kHz, settled after 3 s).
    for (double lvl : { -30.0, -24.0, -12.0, -6.0 })
    {
        const auto in = sine (1000.0, lvl, 4.0);
        P p;   // TARGET -18, LIFT 12, CUT 12, SPEED 250
        svl::TabanEngine e;
        const auto out = run (in, p, 512, {}, &e);
        const double o = rmsDb (out.l, 3 * one, 4 * one), thd = residualDb (in.l, out.l, 3 * one, 4 * one);
        char name[64]; std::snprintf (name, sizeof name, "ride %+.0f dBFS -> TARGET -18", lvl);
        check (std::abs (o + 18.0) < 0.3 && thd < -80.0, name, "out %.2f dBFS (want -18 +-0.3), distortion %.1f dB (want < -80)", o, thd);
    }
    // 4. Ranges: a passage 22 dB under TARGET is lifted by LIFT only; 16 dB over, pulled down by CUT only.
    {
        P p; p.liftDb = 12.0f; p.cutDb = 6.0f;
        const auto q = run (sine (1000.0, -40.0, 4.0), p);
        const auto l = run (sine (1000.0, -2.0, 4.0), p);
        const double oq = rmsDb (q.l, 3 * one, 4 * one), ol = rmsDb (l.l, 3 * one, 4 * one);
        check (std::abs (oq + 28.0) < 0.3 && std::abs (ol + 8.0) < 0.3, "LIFT 12 / CUT 6 limits", "-40 -> %.2f (want -28), -2 -> %.2f (want -8)", oq, ol);
    }
    // 5. Frequencies: settled lift is clean at 150 Hz, 1 kHz, 10 kHz (40 Hz: under the detector high-pass, see 5b).
    for (double hz : { 150.0, 1000.0, 10000.0 })
    {
        const auto in = sine (hz, -30.0, 4.0);
        P p;
        const auto out = run (in, p);
        const double thd = residualDb (in.l, out.l, 3 * one, 4 * one), g = rmsDb (out.l, 3 * one, 4 * one) - rmsDb (in.l, 3 * one, 4 * one);
        char name[64]; std::snprintf (name, sizeof name, "settled lift %.0f Hz clean", hz);
        check (thd < -80.0 && g > 6.0, name, "gain %+.2f dB, distortion %.1f dB (want < -80)", g, thd);
    }
    // 5b. Bass does not steer the ride: a 40 Hz tone 12 dB over TARGET is cut far less than a 1 kHz one.
    {
        P p;
        const auto in = sine (40.0, -6.0, 4.0);
        const auto out = run (in, p);
        const double g = rmsDb (out.l, 3 * one, 4 * one) - rmsDb (in.l, 3 * one, 4 * one), thd = residualDb (in.l, out.l, 3 * one, 4 * one);
        check (g > -6.0 && thd < -60.0, "40 Hz under the detector high-pass", "gain %+.2f dB (want > -6; 1 kHz gets -12), distortion %.1f dB", g, thd);
    }
    // 6. Pause: far under the gate nothing is lifted (bit-identical); after a loud phrase the gain is held in a pause.
    {
        P p;   // gate = -18 - 12 - 12 = -42
        const auto in = sine (1000.0, -55.0, 2.0);
        const auto out = run (in, p);
        check (identical (in.l, out.l), "under the gate: untouched", "-55 dBFS (gate -42): bit-identical", 0);

        const auto phr = concat ({ sine (1000.0, -8.0, 3.0), sine (1000.0, -70.0, 2.0) });
        std::vector<float> gains;
        run (phr, p, 480, [&] (size_t, P&, svl::TabanEngine& e) { gains.push_back (e.getGainDb()); });
        const double atEnd = gains[(size_t) (3.0 * kFs / 480) - 1], later = gains.back();
        check (std::abs (atEnd + 10.0) < 0.5 && std::abs (later - atEnd) < 0.05, "pause holds the gain",
               "end of phrase %.2f dB (want -10), 2 s into the pause %.2f dB", atEnd, later);
    }
    // 7. SPEED: 90 % times scale with SPEED, and pulling down is faster than lifting.
    {
        auto times = [&] (float speed, double& up, double& down)
        {
            P p; p.speedMs = speed;
            const auto in = concat ({ sine (1000.0, -18.0, 2.0), sine (1000.0, -28.0, 6.0), sine (1000.0, -8.0, 6.0) });
            std::vector<float> g;
            run (in, p, 48, [&] (size_t, P&, svl::TabanEngine& e) { g.push_back (e.getGainDb()); });
            up   = t90 (g, 48, (size_t) (2.0 * kFs / 48) + 1, 0.0, 10.0);
            down = t90 (g, 48, (size_t) (8.0 * kFs / 48) + 1, 10.0, -10.0);
        };
        double u1, d1, u2, d2;
        times (100.0f, u1, d1);
        times (1000.0f, u2, d2);
        check (u2 / u1 > 5.0 && u2 / u1 < 12.0, "SPEED scales the ride", "lift 90 %%: %.3f s at 100 ms, %.3f s at 1000 ms", u1, u2);
        check (d1 < u1 && d2 < u2, "pulls down faster than it lifts", "1000 ms: down %.3f s, up %.3f s; 100 ms: down %.3f s", d2, u2, d1);
    }
    // 8. Peak guard: a sudden loud sound after a lifted quiet passage never goes over max(|in|, TARGET + 12).
    {
        P p; p.speedMs = 1000.0f;
        std::mt19937 rng (7);
        std::normal_distribution<float> nd (0.0f, 1.0f);
        Stereo in = concat ({ sine (300.0, -36.0, 3.0) });
        for (int burst = 0; burst < 6; ++burst)
        {
            auto loud = sine (700.0 + 300.0 * burst, -4.0, 0.08);
            for (auto& v : loud.l) v += 0.2f * nd (rng);
            loud.r = loud.l;
            in = concat ({ in, loud, sine (300.0, -36.0, 1.0) });
        }
        const auto out = run (in, p, 64);
        const double ceil = amp (-6.0);
        double worst = -999.0;
        for (size_t i = 0; i < in.l.size(); ++i)
            worst = std::max (worst, toDb (std::abs (out.l[i]) / std::max ((double) std::abs (in.l[i]), ceil)));
        check (worst <= 1.0e-4, "peak guard", "worst |out| / max(|in|, -6 dBFS) %+.5f dB (want <= 0)", worst);
    }
    // 9. Control jumps: TARGET -18 -> -6 -> -30 on a steady tone, the gain never steps more than 0.05 dB per sample.
    {
        const auto in = sine (1000.0, -18.0, 3.0);
        P p; p.speedMs = 20.0f;
        std::vector<float> g;
        run (in, p, 1, [&] (size_t pos, P& q, svl::TabanEngine& e)
        {
            g.push_back (e.getGainDb());
            q.targetDb = pos < one ? -18.0f : pos < 2 * one ? -6.0f : -30.0f;
        });
        double step = 0.0;
        for (size_t i = (size_t) (0.5 * kFs); i < g.size(); ++i) step = std::max (step, (double) std::abs (g[i] - g[i - 1]));
        check (step < 0.05, "no step on TARGET jumps (SPEED 20)", "largest gain step %.4f dB per sample (want < 0.05)", step);
    }
    // 10. Turning a range down takes the ride with it at once: CUT 12 -> 0 while cutting leaves 0 dB of cut.
    {
        const auto in = sine (1000.0, -6.0, 4.0);
        P p;
        svl::TabanEngine e;
        run (in, p, 512, [&] (size_t pos, P& q, svl::TabanEngine&) { if (pos >= 2 * one) q.cutDb = 0.0f; }, &e);
        check (std::abs (e.getGainDb()) < 1.0e-6, "CUT to 0 ends the cut", "gain %.6f dB (want 0)", e.getGainDb());
    }
    // 11. OUTPUT trims after the ride.
    {
        const auto in = sine (1000.0, -30.0, 4.0);
        P a; P b; b.outputDb = 6.0f;
        const auto oa = run (in, a), ob = run (in, b);
        const double d = rmsDb (ob.l, 3 * one, 4 * one) - rmsDb (oa.l, 3 * one, 4 * one);
        check (std::abs (d - 6.0) < 0.01, "OUTPUT +6", "%.3f dB (want 6.000)", d);
    }
    // 12. Silence stays silence.
    {
        Stereo in { std::vector<float> (one), std::vector<float> (one) };
        const auto out = run (in, P {});
        check (identical (in.l, out.l), "silence stays silence", "bit-identical zeros", 0);
    }
    // 13. Block sizes give the same output.
    {
        const auto in = concat ({ sine (220.0, -32.0, 1.0), sine (880.0, -4.0, 0.5), sine (330.0, -50.0, 0.5), sine (550.0, -20.0, 1.0) });
        P p; p.speedMs = 80.0f;
        const auto ref = run (in, p, 512);
        bool same = true;
        for (int b : { 1, 37, 64, 4096 }) { const auto o = run (in, p, b); same = same && identical (ref.l, o.l) && identical (ref.r, o.r); }
        check (same, "block sizes 1/37/64/512/4096", "bit-identical", 0);
    }
    // 14. NaN / Inf in: the state survives and the ride settles again.
    {
        auto in = concat ({ sine (1000.0, -30.0, 1.0), sine (1000.0, -30.0, 3.0) });
        in.l[1000] = NAN; in.r[2000] = INFINITY; in.l[3000] = -INFINITY;
        const auto out = run (in, P {});
        bool finite = true;
        for (size_t i = 4000; i < out.l.size(); ++i) finite = finite && std::isfinite (out.l[i]) && std::isfinite (out.r[i]);
        const double o = rmsDb (out.l, 3 * one, 4 * one);
        check (finite && std::abs (o + 18.0) < 0.3, "NaN / Inf survived", "finite after, settles at %.2f dBFS", o);
    }
    // 15. Mono and other rates: the same ride.
    {
        bool ok = true; double worst = 0.0;
        for (double fs : { 44100.0, 96000.0, 192000.0 })
        {
            kFs = fs;
            const auto in = sine (1000.0, -30.0, 4.0);
            svl::TabanEngine e; e.prepare (fs, 256);
            std::vector<float> out (in.l.size());
            for (size_t pos = 0; pos < in.l.size(); pos += 256)
            {
                const int n = (int) std::min ((size_t) 256, in.l.size() - pos);
                const float* ins[1] { in.l.data() + pos }; float* outs[1] { out.data() + pos };
                e.process (ins, outs, 1, n, P {});
            }
            const double o = rmsDb (out, (size_t) (3 * fs), (size_t) (4 * fs));
            worst = std::max (worst, std::abs (o + 18.0));
            ok = ok && std::abs (o + 18.0) < 0.3;
        }
        kFs = 48000.0;
        check (ok, "mono at 44.1 / 96 / 192 kHz", "worst miss %.3f dB (want < 0.3)", worst);
    }

    // 16. Voice gate: gaps between words (16 dB under the words, above the -42 gate: room tone, bleed) are held,
    //     not lifted. Words -24 dBFS 300 ms, gaps -40 dBFS 400 ms, 7 s. The ride wants +6 on the words; the old
    //     engine (absolute gate only) climbed towards +12 in every gap.
    {
        Stereo in;
        for (int k = 0; k < 10; ++k) in = concat ({ in, sine (1000.0, -24.0, 0.3), sine (1000.0, -40.0, 0.4) });
        P p;
        std::vector<float> g;
        run (in, p, 48, [&] (size_t, P&, svl::TabanEngine& e) { g.push_back (e.getGainDb()); });
        double hi = -99.0;
        for (size_t b = (size_t) (3.0 * kFs / 48); b < g.size(); ++b) hi = std::max (hi, (double) g[b]);
        check (hi < 7.0, "syllable gaps not lifted", "highest gain after 3 s %+.2f dB (want < +7; the syllables need +6)", hi);
    }
    // 17. A passage that really is quieter (14 dB under the phrase before it) is still lifted to TARGET.
    {
        const auto in = concat ({ sine (1000.0, -18.0, 2.0), sine (1000.0, -32.0, 5.0) });
        P p; p.liftDb = 24.0f;
        const auto out = run (in, p);
        const double o = rmsDb (out.l, 6 * one, 7 * one);
        check (std::abs (o + 18.0) < 0.3, "quieter passage still ridden", "-32 after -18 (LIFT 24): %.2f dBFS at 6-7 s (want -18 +-0.3)", o);
    }

    std::printf (failures == 0 ? "ALL PASS\n" : "%d FAILED\n", failures);
    return failures;
}
