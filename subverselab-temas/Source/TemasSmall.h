// TemasSmall.h: HI-FI, the small music set.
//
// What the other three systems do not have: two little boxes, an amp that leaves the wave alone, loops that do not fold back
// when a high key plays them, and a hand on the volume instead of a compressor. The boxes follow the recording of a touched
// plug on small speakers (reference/jack/04): fullest at 250-350 Hz, little under 100. Plain C++, no allocation.
#pragma once

#include <algorithm>
#include <cmath>
#include <vector>

namespace temas
{
//==============================================================================
/** One second-order filter section (formulas: Audio EQ Cookbook). */
struct Section
{
    double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;

    void clear() { z1 = z2 = 0; }
    double run (double x) { const double y = b0 * x + z1; z1 = b1 * x - a1 * y + z2; z2 = b2 * x - a2 * y; return y; }

    void low (double f, double q, double sr)
    {
        const Turn t (f, q, sr);
        put ((1 - t.c) / 2, 1 - t.c, (1 - t.c) / 2, 1 + t.a, -2 * t.c, 1 - t.a);
    }
    void high (double f, double q, double sr)
    {
        const Turn t (f, q, sr);
        put ((1 + t.c) / 2, -(1 + t.c), (1 + t.c) / 2, 1 + t.a, -2 * t.c, 1 - t.a);
    }
    void bell (double f, double q, double db, double sr)
    {
        const Turn t (f, q, sr);
        const double g = std::pow (10.0, db / 40);
        put (1 + t.a * g, -2 * t.c, 1 - t.a * g, 1 + t.a / g, -2 * t.c, 1 - t.a / g);
    }

private:
    struct Turn
    {
        double c, a;
        Turn (double f, double q, double sr) { const double w = 6.283185307179586 * std::min (f, sr * 0.45) / sr; c = std::cos (w); a = std::sin (w) / (2 * q); }
    };
    void put (double B0, double B1, double B2, double A0, double A1, double A2) { b0 = B0 / A0; b1 = B1 / A0; b2 = B2 / A0; a1 = A1 / A0; a2 = A2 / A0; }
};

/** A little box with one little cone in it. size: 1, or a few hundredths off, so the two are not twins. */
struct Cone
{
    Section under, box, nose, air, top;

    void set (double sr, double size)
    {
        under.high (88 * size, 0.85, sr);
        box.bell (270 * size, 0.9, 3.5, sr);
        nose.bell (2800 * size, 0.9, -3.0, sr);
        air.bell (7000 * size, 0.8, 1.5, sr);
        top.low (13000, 0.707, sr);
    }
    void clear() { for (auto* s : { &under, &box, &nose, &air, &top }) s->clear(); }
    double run (double x) { return top.run (air.run (nose.run (box.run (under.run (x))))); }
};

/** The set's amp. DRIVE is how far it is turned up: louder and as clean as before, up to 7; only then does it begin to give in. */
struct SmallAmp
{
    double level, push, k, back;
    explicit SmallAmp (double drive)
        : level (std::pow (10.0, (std::min (drive, 0.7) - 0.52) * 28 / 20)), push (std::clamp ((drive - 0.7) / 0.3, 0.0, 1.0)),
          k (1 + 5 * push * push), back (0.5 / std::tanh (0.5 * k)) {}
    double run (double x) const { x *= level; return push <= 0 ? x : x + (std::tanh (k * x) * back - x) * std::min (1.0, push * 1.5); }
};

/** The hand on the volume: turns loud chords down and lets them up again slowly. It follows how loud the sound is, not the wave,
    and waits longer than one swing of the lowest note, so it never changes the shape; a tick is over before it counts.
    A hand that only listens comes 15 ms late for a chord, and the ceiling would cut the first swings: so it is told of every note. */
struct Hand
{
    void prepare (double sr)
    {
        auto pace = [sr] (double seconds) { return (float) (1 - std::exp (-1 / (seconds * sr))); };
        wait = (int) (0.06 * sr); ear = pace (0.010); grip = pace (0.005); snap = pace (0.0015); letUp = pace (0.35); rise = pace (0.09); back = pace (0.06);
        reset();
    }
    void reset() { power = 0; coming = 0; loud = 0; now = 1; stop = 1; left = 0; }

    /** A key went down: the power its note is going to have (1 = full scale). */
    void expect (float p) { coming += p; }

    /** a: how far the louder side is out now, 1 = full scale. Gives the gain. */
    float gain (float a)
    {
        power += (a * a - power) * ear;
        const float heard = 1.6f * std::sqrt (power);
        if (heard >= loud) { loud = heard; left = wait; }
        else if (left > 0) --left;
        else loud += (heard - loud) * letUp;
        coming -= coming * ear;                                   // fades as the ear begins to hear it
        const float level = std::max (loud, 1.6f * std::sqrt (power + coming));
        const float want = level <= from ? 1.0f : std::pow (level / from, 1.0f / 4.0f - 1.0f);  // four in, one out
        now += (want - now) * (want < now ? (coming > power ? snap : grip) : rise);
        stop += (1 - stop) * back;
        if (a * after * now * stop > top) stop = top / (a * after * now);       // nothing but the wildest chord gets this far
        return after * now * stop;
    }

private:
    static constexpr float from = 0.28f, after = 1.15f, top = 0.93f;
    float power = 0, coming = 0, loud = 0, now = 1, stop = 1, ear = 0, grip = 0, snap = 0, letUp = 0, rise = 0, back = 0;
    int left = 0, wait = 1;
};

//==============================================================================
/** The same loop for higher keys: level k is free of all that would fold back when it is played up to 2^k times as fast.
    Level 0 is the loop itself; the others are kept at twice the points they need, so reading between two points stays exact. */
struct Layers
{
    static constexpr int count = 9;

    static int sizeOf (int k, int len) { return k < 2 ? len : std::max (8, (int) std::lround ((double) len / (1 << (k - 1)))); }
    static int levelFor (double rate) { return rate <= 1 ? 0 : std::min (count - 1, (int) std::ceil (std::log2 (rate) - 1e-9)); }

    /** Level k (1 or more) from the one below it. Both are closed loops. */
    static void make (const float* from, int fromLen, int k, float* to, int toLen)
    {
        static const std::vector<double> shape = [] // half of a sinc in a Kaiser window: crossings * steps points
        {
            std::vector<double> t ((size_t) (crossings * steps) + 2, 0.0);
            auto i0 = [] (double x) { double s = 1, v = 1; for (int n = 1; n < 40; ++n) { v *= (x / (2 * n)) * (x / (2 * n)); s += v; } return s; };
            for (int i = 0; i < crossings * steps; ++i)
            {
                const double x = (double) i / steps, r = x / crossings;
                t[(size_t) i] = (i == 0 ? 1.0 : std::sin (3.141592653589793 * x) / (3.141592653589793 * x)) * i0 (7.0 * std::sqrt (1 - r * r)) / i0 (7.0);
            }
            return t;
        }();
        const double step = (double) fromLen / toLen, cut = 2 * (k == 1 ? 0.5 : 0.25) * 0.41;      // cut: crossings per point of the level below
        const int reach = (int) std::ceil (crossings / cut);
        for (int i = 0; i < toLen; ++i)
        {
            const double at = i * step;
            const int ip = (int) at;
            const double fr = at - ip;
            double sum = 0, all = 0;
            for (int j = 1 - reach; j <= reach; ++j)
            {
                const double x = std::abs (j - fr) * cut * steps;
                if (x >= crossings * steps) continue;
                const int n = (int) x;
                const double w = shape[(size_t) n] + (shape[(size_t) n + 1] - shape[(size_t) n]) * (x - n);
                int at2 = (ip + j) % fromLen; if (at2 < 0) at2 += fromLen;
                sum += w * from[at2]; all += w;
            }
            to[i] = (float) (sum / all);
        }
    }

    /** Between the points of a closed loop: a curve through the four around it. at: 0 .. len. */
    static double read (const float* d, int len, double at)
    {
        int i = (int) at;
        const double x = at - i;
        if (i >= len) i -= len;
        const double a = d[i == 0 ? len - 1 : i - 1], b = d[i], c = d[i + 1 >= len ? i + 1 - len : i + 1], e = d[i + 2 >= len ? i + 2 - len : i + 2];
        return ((((e - a) * 0.5 + (b - c) * 1.5) * x + a - 2.5 * b + 2 * c - 0.5 * e) * x + (c - a) * 0.5) * x + b;
    }

private:
    static constexpr int crossings = 12, steps = 256;
};
} // namespace temas
