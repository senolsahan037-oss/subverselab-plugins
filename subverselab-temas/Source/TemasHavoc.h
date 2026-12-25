// TemasHavoc.h: the savage side of TEMAS. Not in the web prototype.
//
// HAVOC is one hand on five things that go wrong in a real rig, all at once:
//   SLAM    the plug is rammed into a live amp: a falling thump and a thick crack (the recordings: 3-6 ms, 400-1000 Hz)
//   GROWL   the throat: an octave (or two, or three) under the key, where it shakes the sound 27-110 times a second, never two
//           strokes alike. That is the range that makes a scream a scream
//   SWARM   out-of-tune copies, different ones in every speaker (in the voices, TemasEngine.h)
//   HOWL    the speakers feed back into the amp: hold a key and a scream climbs out of it, another one on each side
//   STARVE  the power supply gives out: it sags and tears, and far enough it chokes on and off (motorboating)
// and the amp itself: the lows and the rest are distorted apart, so the bottom stays; the rest is four times oversampled.
// HAVOC at 0 leaves the sound as it was, sample for sample, only kDelay samples later. Plain C++, no allocation after prepare().
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <vector>

namespace temas
{
//==============================================================================
/** Half-band low pass, Kaiser window: K coefficients on each side of the centre tap (0.5). */
template <int K> struct HalfBand
{
    std::array<double, K> c {};
    explicit HalfBand (double beta)
    {
        auto i0 = [] (double x) { double s = 1, t = 1; for (int k = 1; k < 32; ++k) { t *= (x / (2 * k)) * (x / (2 * k)); s += t; } return s; };
        double sum = 0;
        for (int k = 0; k < K; ++k)
        {
            const double n = 2 * k + 1, r = n / (2.0 * K);
            c[(size_t) k] = std::sin (1.5707963267948966 * n) / (3.141592653589793 * n) * i0 (beta * std::sqrt (1 - r * r)) / i0 (beta);
            sum += c[(size_t) k];
        }
        for (auto& v : c) v *= 0.25 / sum;
    }
};

/** One sample in, two out. K is a power of two. */
template <int K> struct HalfUp
{
    static constexpr int M = 2 * K - 1;
    double z[2 * K] {};
    int p = 0;
    void push (double x, const HalfBand<K>& h, double& a, double& b)
    {
        z[p] = x;
        double s = 0;
        for (int k = 0; k < K; ++k) s += h.c[(size_t) k] * (z[(p - K + 1 + k) & M] + z[(p - K - k) & M]);
        a = 2 * s;
        b = z[(p - K + 1) & M];
        p = (p + 1) & M;
    }
};

/** Two samples in, one out. */
template <int K> struct HalfDown
{
    static constexpr int M = 2 * K - 1;
    double e[2 * K] {}, o[2 * K] {};
    int p = 0;
    double push (double a, double b, const HalfBand<K>& h)
    {
        e[p] = a; o[p] = b;
        double s = 0;
        for (int k = 0; k < K; ++k) s += h.c[(size_t) k] * (e[(p - K + 1 + k) & M] + e[(p - K - k) & M]);
        s += 0.5 * o[(p - K) & M];
        p = (p + 1) & M;
        return s;
    }
};

/** State variable filter (trapezoidal), one sample: low, band (peak gain 1) and high. */
struct Svf
{
    double g = 0, k = 1, a1 = 1, a2 = 0, a3 = 0, s1 = 0, s2 = 0;
    void set (double f, double q, double sr)
    {
        g = std::tan (3.141592653589793 * std::min (0.45, f / sr)); k = 1 / q;
        a1 = 1 / (1 + g * (g + k)); a2 = g * a1; a3 = g * a2;
    }
    void step (double x, double& lo, double& bp)
    {
        const double v3 = x - s2, v1 = a1 * s1 + a2 * v3, v2 = s2 + a2 * s1 + a3 * v3;
        s1 = 2 * v1 - s1; s2 = 2 * v2 - s2;
        lo = v2; bp = v1 * k;
    }
    double low (double x)  { double l, b; step (x, l, b); return l; }
    double high (double x) { double l, b; step (x, l, b); return x - b - l; }
    void clear() { s1 = s2 = 0; }
};

inline double fastTanh (double x)
{
    x = std::clamp (x, -3.0, 3.0);
    return x * (27 + x * x) / (27 + 9 * x * x);
}

//==============================================================================
/** SLAM: what one key does to a live amp. A thump that falls from 190 to 44 Hz, and two short knocks for the crack. */
struct Slam
{
    double t = -1, ph = 0, amp = 0, e1 = 0, e2 = 0, k1 = 0, k2 = 0, w1 = 0, w2 = 0, d1 = 0, d2 = 0;

    /** r1, r2 in 0..1 move the crack's colour from hit to hit. */
    void hit (double a, double r1, double r2, double sr)
    {
        t = 0; ph = 0; amp = a;
        const double tau = 6.283185307179586;
        w1 = tau * (430 + 190 * r1) / sr; w2 = tau * (820 + 330 * r2) / sr;
        d1 = std::exp (-1 / (0.0052 * sr)); d2 = std::exp (-1 / (0.0031 * sr));
        k1 = k2 = 0; e1 = a; e2 = 0.8 * a;
    }
    void step (double dt, double& thump, double& crack)
    {
        if (t < 0) return;
        const double f = 44 + 150 * std::exp (-t / 0.016);
        ph += f * dt;
        thump += amp * std::sin (6.283185307179586 * ph) * std::exp (-t / 0.10) * std::min (1.0, t / 0.0006);
        k1 += w1; k2 += w2;
        crack += e1 * std::sin (k1) + e2 * std::sin (k2);
        e1 *= d1; e2 *= d2;
        t += dt;
        if (t > 0.8) t = -1;
    }
};

//==============================================================================
/** The amp that gives up. Takes the sound (left, right), SLAM's thump and crack, and how far the contacts are closed (mouth);
    gives left, right and a centred low part, all kDelay samples late. */
class Havoc
{
public:
    static constexpr int kDelay = 2 * 16 - 1 + 4;

    /** One block's settings, all 0..1. */
    struct Set { double havoc = 0, drive = 0.35, growl = 0, howl = 0, starve = 0, note = 110; bool playing = false; int system = 1; };

    void prepare (double sampleRate)
    {
        sr = sampleRate;
        fbLen = 1; while (fbLen < (int) (0.05 * sr) + 8) fbLen <<= 1;
        for (auto& s : side) s.fb.assign ((size_t) fbLen, 0.0f);
        reset();
    }

    void reset()
    {
        for (auto& s : side)
        {
            auto keep = std::move (s.fb);
            s = Side {};
            s.fb = std::move (keep);
            std::fill (s.fb.begin(), s.fb.end(), 0.0f);
        }
        std::fill (std::begin (lowDelay), std::end (lowDelay), 0.0);
        w = 0; lowW = 0; bloom = 0; load = 0; cap = 1; choke = 1; choked = false; mains = 0; gph = 0; stroke = 1; logF = std::log (110.0); lowDc.clear();
        block (0, Set {});
        for (auto& s : side) s.way = s.wayTo;
    }

    /** A key went down: the scream has to grow again. */
    void struck() { bloom *= 0.35; }

    void block (int n, const Set& S)
    {
        const double hv = S.havoc;
        gain = (2.2 + 30 * hv * hv) * (0.4 + 1.7 * S.drive);
        fold = 0.95 + 0.4 * hv;   // no further: at 2 the flat tops would land on zero and leave only spikes
        lowGain = 1.4 + 1.8 * hv;
        sag = S.starve;
        on = S.playing;
        shake = S.growl <= 0 ? 0.0 : 0.95 * std::pow (S.growl, 0.65);
        howl = S.howl;
        howlLevel = 0.34 * S.howl * (0.5 + 0.5 * S.howl);
        bloomIn = 1.8 + 3 * S.howl;
        refill = 1 / (0.1 - 0.065 * sag); rest = 0.055 - 0.035 * sag;

        const double f = std::clamp (S.note, 20.0, 5000.0);
        throatHz = f * 0.5;
        while (throatHz > 110) throatHz *= 0.5;
        if (throatHz < 27) throatHz *= 2;

        // HOWL: the harmonic of the key that lies nearest to where a rig likes to howl; more HOWL, higher
        harmonic = std::max (1.0, std::round (780 * std::pow (2.6, S.howl) / f));
        logTo = std::log (f);
        for (auto& s : side)
        {
            s.split.set (170, 0.707, sr);
            s.rumble.set (110, 0.707, sr);
            s.bite.set (1300, 0.7, sr);
            const double top = S.system == 0 ? 3000 : S.system == 1 ? 4800 : 3800;   // the speakers: the jack recordings hold 90 % of their energy under 1 kHz
            s.top1.set (top, 0.541, sr); s.top2.set (top, 1.307, sr);
        }
        if (n <= 0) { logF = logTo; tune(); }
        lowDc.set (24, 0.707, sr);
        dt = 1 / sr;
    }

    /** Every 32 samples: where each side screams now. It climbs as it grows and trembles like a throat, so the ear hears a second voice. */
    void tune()
    {
        logF += (logTo - logF) * std::min (1.0, 32 / (0.045 * sr));
        const double fn = std::exp (logF);
        wobble += 32 / sr;
        for (int c = 0; c < 2; ++c)
        {
            auto& s = side[(size_t) c];
            const double own = fn * (harmonic + (fn * (harmonic + 1) < 3800 ? c : 0));
            const double shiver = std::sin (6.283185307179586 * (c ? 5.3 : 6.1) * wobble) + 0.6 * std::sin (6.283185307179586 * (c ? 1.7 : 1.3) * wobble);
            const double fh = std::clamp (own * (0.80 + 0.20 * bloom) * (1 + 0.016 * howl * shiver), 60.0, 6000.0);
            s.ring.set (fh, 14, sr);
            // the way from speaker to amp: a whole number of periods near 7 ms (9 on the right), so the loop closes in tune
            const double periods = std::max (1.0, std::round (own * (c ? 0.009 : 0.007)));
            s.wayTo = std::clamp (periods / fh * sr - kDelay, 1.0, (double) fbLen - 4);
        }
    }

    void run (double xl, double xr, double thump, double crack, double mouth, double& ol, double& orr, double& olow)
    {
        constexpr double tau = 6.283185307179586;
        bloom += ((on ? 1.0 : 0.0) - bloom) * (on ? bloomIn : 9.0) * dt;
        if ((w & 31) == 0) tune();

        // GROWL: the throat closes once per stroke, every time to another depth
        gph += throatHz * dt;
        if (gph >= 1) { gph -= 1; noise = noise * 1664525u + 1013904223u; stroke = 0.62 + 0.38 * (double) (noise >> 8) / 16777216.0; }
        const double shut = 0.5 + 0.5 * std::cos (tau * gph), throat = 1 + shake * (0.45 - 1.35 * stroke * shut);
        const double sn = std::sin (tau * gph), roar = fastTanh (2.4 * sn * (1 + 1.1 * std::cos (tau * gph))) * mouth * shake * 0.24;   // the stroke and its octave

        // STARVE: a capacitor that the sound empties and the mains fills; too empty, and the amp chokes until it has filled up
        cap += dt * ((1 - cap) * refill - sag * load * cap * 80);
        if (choked ? cap > 0.70 : cap < 0.05 + 0.33 * sag) choked = ! choked;
        choke += ((choked ? 0.0 : 1.0) - choke) * std::min (1.0, dt / 0.0012);
        mains += 100 * dt; if (mains >= 1) mains -= 1;
        const double ripple = 1 - 0.45 * sag * load * (0.5 - 0.5 * std::cos (tau * mains));
        const double rail = (0.22 + 0.78 * cap) * ripple, dead = 2.4 * sag * load;
        const double lean = 0.25 + 0.6 * sag * (1 - cap), level0 = fastTanh (lean);

        double lows = 0, drawn = 0, out[2];
        const double in[2] { xl, xr };
        for (int c = 0; c < 2; ++c)
        {
            auto& s = side[(size_t) c];
            const double lo = s.split.low (in[c]);
            lows += 0.5 * lo;
            s.way += (s.wayTo - s.way) * 0.003;
            const double at = (double) w - s.way, fl = std::floor (at);
            const auto i0 = (size_t) ((long long) fl & (fbLen - 1)), i1 = (size_t) (((long long) fl + 1) & (fbLen - 1));
            const double back = s.fb[i0] + (s.fb[i1] - s.fb[i0]) * (at - fl);
            double l, scr;
            s.ring.step (back, l, scr);
            const double x = in[c] - lo + crack + howlLevel * bloom * fastTanh (4 * scr);

            double a, b, q[4];
            s.u1.push (x, h1, a, b);
            s.u2.push (a, h2, q[0], q[1]);
            s.u2.push (b, h2, q[2], q[3]);
            for (auto& v : q)
            {
                double y = v * gain;
                y = y > dead ? y - dead : y < -dead ? y + dead : 0;             // starved: the quiet parts tear off
                y = fastTanh (y + lean);
                drawn += std::abs (y);
                y = (y - level0) * fold;                                        // a tube that leans to one side, more so when starved
                v = (y > 1 ? 2 - y : y < -1 ? -2 - y : y) * rail;               // and folds back at the rail
            }
            const double r0 = s.d2.push (q[0], q[1], h2), r1 = s.d2.push (q[2], q[3], h2);
            double y = s.d1.push (s.late, r0, h1);
            s.late = r1;

            y = s.rumble.high (y);
            double lb, bb; s.bite.step (y, lb, bb);
            y = s.top2.low (s.top1.low (y + 0.35 * bb));
            s.fb[(size_t) (w & (fbLen - 1))] = (float) y;
            out[c] = y * choke;
        }
        ++w;

        // the lows go their own way, as late as the rest
        lowDelay[lowW] = lows * (1 + 0.5 * (throat - 1)) + thump + roar;
        lowW = (lowW + 1) % (kDelay + 1);
        const double late = lowDelay[lowW];
        olow = lowDc.high (fastTanh (late * lowGain + 0.12) - fastTanh (0.12)) * (0.15 + 0.85 * choke) * (0.35 + 0.65 * rail) * 0.8;

        const double level = 0.125 * drawn * choke;   // what the tubes pull, not what comes out
        load += (level - load) * std::min (1.0, dt / (level > load ? 0.008 : rest));
        ol = fastTanh (out[0] * 0.8) * 1.1 * throat; orr = fastTanh (out[1] * 0.8) * 1.1 * throat;
    }

    /** For the panel: how much supply is left, 0..1, and whether it is choking now. */
    double supply() const { return cap * choke; }

private:
    struct Side
    {
        HalfUp<16> u1; HalfUp<4> u2; HalfDown<4> d2; HalfDown<16> d1;
        double late = 0, way = 300, wayTo = 300;
        Svf split, ring, rumble, bite, top1, top2;
        std::vector<float> fb;
    };
    const HalfBand<16> h1 { 7.5 };
    const HalfBand<4> h2 { 5.0 };
    std::array<Side, 2> side;
    double lowDelay[kDelay + 1] {};
    int lowW = 0, fbLen = 1;
    long long w = 0;
    Svf lowDc;
    double sr = 44100, dt = 1.0 / 44100, gain = 1, fold = 1, lowGain = 1, sag = 0, shake = 0, refill = 10, rest = 0.06, throatHz = 55;
    double howl = 0, howlLevel = 0, bloomIn = 2, harmonic = 1, logTo = 4.7, logF = 4.7, wobble = 0;
    double bloom = 0, load = 0, cap = 1, choke = 1, mains = 0, gph = 0, stroke = 1;
    uint32_t noise = 0x1234567u;
    bool on = false, choked = false;
};
} // namespace temas
