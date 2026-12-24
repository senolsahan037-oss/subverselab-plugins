#pragma once

/*  The cassette engine. Plain C++, no JUCE, so the demo tool and the plugin
    run the same code.

    One pass is one trip onto tape and back:

        record EQ (treble pre-emphasis) -> tape saturation (soft, asymmetric)
        -> playback EQ (de-emphasis) -> head bump and low-end loss
        -> gap / spacing loss (the top end a slow cassette cannot hold)
        -> transport: wow (slow drift) and flutter (fast) as a moving read head
        -> hiss added on the way out, and dropouts where the oxide is worn.

    Generation N runs the pass N times: a copy of a copy of a copy. Each trip
    loses a little more top, adds its own hiss and its own speed errors, the
    way a dubbed cassette on a Turkish market stall did.

    TRACK (a switch on the panel) is the low-latency mode: the five trips share ONE read head centred at 1.5 ms instead of five heads at 3 ms
    plus a pad (66 samples at 44.1 kHz instead of 660). Their wow and flutter are summed into that head, and the WOW depth is capped so the
    head never leaves its room. The MIX path (switch off) is the code above, untouched.

    Deterministic: every "random" movement comes from a seeded generator, so
    the same input and settings give the same output, bit for bit.
*/

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <vector>

namespace kaset
{
constexpr float kPi = 3.14159265358979f;

struct Rng
{
    uint32_t s;
    explicit Rng (uint32_t seed = 1983u) : s (seed) {}
    float next() { s = s * 1664525u + 1013904223u; return (float) (s >> 8) / 16777216.0f; }   // 0..1
    float bipolar() { return next() * 2.0f - 1.0f; }
};

struct OnePole
{
    float a = 0.0f, z = 0.0f;
    void setLowpass (float hz, float sr) { a = std::exp (-2.0f * kPi * std::min (hz, 0.49f * sr) / sr); }
    float lp (float x) { z = x + a * (z - x); return z; }
    float hp (float x) { return x - lp (x); }
};

/** RBJ biquad: low/high shelf, peak, low/high pass. */
struct Biquad
{
    float b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
    enum Type { lowpass, highpass, peak, lowShelf, highShelf };

    void set (Type t, float hz, float q, float db, float sr)
    {
        hz = std::min (hz, 0.47f * sr);
        const float A = std::pow (10.0f, db / 40.0f);
        const float w = 2.0f * kPi * hz / sr, c = std::cos (w), s = std::sin (w), al = s / (2.0f * q);
        float B0, B1, B2, A0, A1, A2;
        switch (t)
        {
            case lowpass:  B0 = (1 - c) / 2; B1 = 1 - c; B2 = B0; A0 = 1 + al; A1 = -2 * c; A2 = 1 - al; break;
            case highpass: B0 = (1 + c) / 2; B1 = -(1 + c); B2 = B0; A0 = 1 + al; A1 = -2 * c; A2 = 1 - al; break;
            case peak:     B0 = 1 + al * A; B1 = -2 * c; B2 = 1 - al * A; A0 = 1 + al / A; A1 = -2 * c; A2 = 1 - al / A; break;
            case lowShelf:
            {
                const float r = 2 * std::sqrt (A) * al;
                B0 = A * ((A + 1) - (A - 1) * c + r); B1 = 2 * A * ((A - 1) - (A + 1) * c); B2 = A * ((A + 1) - (A - 1) * c - r);
                A0 = (A + 1) + (A - 1) * c + r;       A1 = -2 * ((A - 1) + (A + 1) * c);    A2 = (A + 1) + (A - 1) * c - r;
                break;
            }
            case highShelf:
            {
                const float r = 2 * std::sqrt (A) * al;
                B0 = A * ((A + 1) + (A - 1) * c + r); B1 = -2 * A * ((A - 1) + (A + 1) * c); B2 = A * ((A + 1) + (A - 1) * c - r);
                A0 = (A + 1) - (A - 1) * c + r;        A1 = 2 * ((A - 1) - (A + 1) * c);      A2 = (A + 1) - (A - 1) * c - r;
                break;
            }
        }
        b0 = B0 / A0; b1 = B1 / A0; b2 = B2 / A0; a1 = A1 / A0; a2 = A2 / A0;
    }
    float process (float x)
    {
        const float y = b0 * x + z1;
        z1 = b1 * x - a1 * y + z2;
        z2 = b2 * x - a2 * y;
        return y;
    }
    void reset() { z1 = z2 = 0.0f; }
};

/** What the plugin can change while playing. */
enum class TapeType { normal, chrome, metal };

struct Controls
{
    int generation = 3;        // 1 = master .. 5 = fourth dub
    TapeType tape = TapeType::normal;
    float wow = 0.5f;          // 0..1, slow speed drift
    float flutter = 0.5f;      // 0..1, fast speed wobble
    float drive = 0.5f;        // 0..1, how hard the tape is hit
    float hiss = 0.5f;         // 0..1
    float wear = 0.3f;         // 0..1, dropouts and worn oxide
    bool strong = false;       // the 2.0 tape (Dec 2026). false = the tape of 1.1.0, bit for bit: sessions saved with it keep their sound
};

/** Two times oversampling: a half-band filter made of two all-pass chains (after de Soras' polyphase IIR). Costs a few samples of delay. */
class HalfBand
{
public:
    static constexpr int kCoefs = 6;
    HalfBand()
    {
        // Elliptic design, transition band 0.08 of the doubled rate.
        const double pi = 3.14159265358979323846;
        double k = std::tan ((1.0 - 0.08 * 2.0) * pi / 4.0); k *= k;
        const double kk = std::pow (1.0 - k * k, 0.25), e = 0.5 * (1.0 - kk) / (1.0 + kk), e4 = e * e * e * e;
        const double q = e * (1.0 + e4 * (2.0 + e4 * (15.0 + 150.0 * e4)));
        const int order = kCoefs * 2 + 1;
        for (int n = 0; n < kCoefs; ++n)
        {
            double num = 0.0, den = 0.5;
            for (int i = 0; i < 12; ++i) num += (i & 1 ? -1.0 : 1.0) * std::pow (q, i * (i + 1)) * std::sin ((i * 2 + 1) * (n + 1) * pi / order);
            for (int i = 1; i < 12; ++i) den += (i & 1 ? -1.0 : 1.0) * std::pow (q, i * i) * std::cos (i * 2 * (n + 1) * pi / order);
            const double w = num * std::pow (q, 0.25) / den, ww = w * w;
            const double x = std::sqrt ((1.0 - ww * k) * (1.0 - ww / k)) / (1.0 + ww);
            coef[n] = (float) ((1.0 - x) / (1.0 + x));
        }
        reset();
    }
    void reset() { for (auto* s : { &ux, &uy, &dx, &dy }) s->fill (0.0f); }
    void up (float in, float& a, float& b)   { a = b = in; chain (a, b, ux, uy); }
    float down (float a, float b)            { float p = b, q = a; chain (p, q, dx, dy); return 0.5f * (p + q); }
    /** Delay of up() followed by down() for low frequencies, in samples of the base rate. */
    float delay() const
    {
        double d = 0.0;
        for (int n = 0; n < kCoefs; ++n) d += (1.0 - coef[n]) / (1.0 + coef[n]);   // each section, in samples of the doubled rate over two chains
        return (float) d;
    }

private:
    using Mem = std::array<float, kCoefs>;
    void chain (float& a, float& b, Mem& x, Mem& y)
    {
        for (int n = 0; n < kCoefs; n += 2)
        {
            const float ta = x[(size_t) n] + (a - y[(size_t) n]) * coef[n], tb = x[(size_t) n + 1] + (b - y[(size_t) n + 1]) * coef[n + 1];
            x[(size_t) n] = a; x[(size_t) n + 1] = b;
            y[(size_t) n] = a = ta; y[(size_t) n + 1] = b = tb;
        }
    }
    float coef[kCoefs];
    Mem ux, uy, dx, dy;
};

/** One trip onto tape and back, for one channel. */
class Pass
{
public:
    /** transportSeed is shared by both channels (one tape, one motor); noiseSeed is per channel. */
    void prepare (float sampleRate, uint32_t transportSeed, uint32_t noiseSeed, int index)
    {
        sr = sampleRate;
        rng = Rng (transportSeed);
        noise = Rng (noiseSeed);
        pass = index;
        baseDelay = std::round (0.003f * sr);
        delay.assign ((size_t) (0.02f * sr) + 8, 0.0f);
        w = 0;

        // Each copy was made on a different deck: slightly different corners.
        const float spread = 1.0f + 0.06f * rng.bipolar();
        preEmph.set (Biquad::highShelf, 3200.0f * spread, 0.7f, 9.0f, sr);
        deEmph.set (Biquad::highShelf, 3200.0f * spread, 0.7f, -9.0f, sr);
        headBump.set (Biquad::peak, 85.0f * spread, 1.1f, 2.2f, sr);
        lowLoss.set (Biquad::highpass, 32.0f * spread, 0.6f, 0.0f, sr);

        wowRate = 0.55f + 0.25f * rng.next();
        flutterRate = 6.5f + 3.0f * rng.next();
        wowPhase = rng.next();
        flutterPhase = rng.next();
        driftLp.setLowpass (0.35f, sr);
        hissLp.setLowpass (7500.0f, sr);
        hissHp.setLowpass (900.0f, sr);
        // prepare() starts a new run: the filters must not carry what the previous run left in them (controlproof: 1 s of silence after a
        // chord on the same instance began with a decaying copy of the chord, up to -5 dBFS at full settings). A fresh instance already holds zeros.
        preEmph.reset(); deEmph.reset(); headBump.reset(); lowLoss.reset(); gap1.reset(); gap2.reset();
        driftLp.z = hissLp.z = hissHp.z = 0.0f;
        dropEnv = 1.0f;
        dropLeft = 0;
        depthInit = 0;

        // The 2.0 tape.
        half.reset();
        u1 = kRest; F1 = logCosh (kRest);   // the curve starts at its resting point: from zero the first sample would be a step
        air = 0.0f;
        strongDelay = half.delay() + 0.07f;   // + the averaging and its pole
        depthGlide = 1.0f - std::exp (-1.0f / (0.02f * sr));
    }

    void setTop (float hz)
    {
        // Gap and spacing loss: two gentle poles, the second well above the first.
        gap1.set (Biquad::lowpass, hz, 0.58f, 0.0f, sr);
        gap2.set (Biquad::lowpass, hz * 1.7f, 0.5f, 0.0f, sr);
    }

    // ---- The 2.0 tape ------------------------------------------------------------------------------------------------------
    /** The tape of 1.1.0, step for step, with one difference: the saturation runs at twice the rate with its antiderivative, so a hot treble
        no longer folds back as false tones. An earlier 2.0 also had noise that followed the signal, an oxide memory, an irregular flutter and a
        leaning azimuth; the owner heard a "fıss" on every dub and wanted the old dubbing back (24 Dec 2026), so they are gone. */
    float strongChain (float x, const Controls& c, bool oversample)
    {
        const float headroom = c.tape == TapeType::normal ? 1.0f : c.tape == TapeType::chrome ? 0.85f : 0.72f;
        const float drive = (0.5f + 1.9f * c.drive) * (pass < 3 ? 1.0f : 0.7f) * headroom;
        float y = preEmph.process (x);
        if (oversample)
        {
            float a, b;
            half.up (y, a, b);
            a = magnetise (a, drive); b = magnetise (b, drive);
            y = half.down (a, b);
        }
        else
        {
            const float bias = 0.08f;
            y = (std::tanh (drive * y + bias) - std::tanh (bias)) / drive;
        }
        y = deEmph.process (y);
        y = lowLoss.process (headBump.process (y));

        return gap2.process (gap1.process (y));
    }

    /** Dropouts, then the hiss of this trip. */
    float strongOut (float y, const Controls& c)
    {
        if (dropLeft > 0)
        {
            --dropLeft;
            dropEnv += (dropDepth - dropEnv) * 0.004f;
        }
        else
        {
            dropEnv += (1.0f - dropEnv) * 0.002f;
            if (rng.next() < c.wear * c.wear * 1.6f / sr)
            {
                dropLeft = (int) ((0.02f + 0.07f * rng.next()) * sr);
                dropDepth = 1.0f - (0.25f + 0.55f * rng.next()) * c.wear;
            }
        }
        y *= dropEnv;

        const float n = hissLp.lp (noise.bipolar());
        const float hissScale = c.tape == TapeType::normal ? 1.0f : c.tape == TapeType::chrome ? 0.63f : 0.5f;
        return y + (n - hissHp.lp (n)) * c.hiss * 0.0035f * hissScale;
    }

    float processStrong (float x, const Controls& c)
    {
        delay[(size_t) w] = strongChain (x, c, true);
        if (++w == (int) delay.size()) w = 0;

        wowPhase += wowRate / sr;         if (wowPhase >= 1.0f) wowPhase -= 1.0f;
        flutterPhase += flutterRate / sr; if (flutterPhase >= 1.0f) flutterPhase -= 1.0f;
        const float drift = driftLp.lp (rng.bipolar());
        const float later = pass < 3 ? 1.0f : 0.6f;
        glideDepths (c);
        const float wowSec = later * wowDepth * 0.0035f / (2.0f * kPi * wowRate);
        const float flutSec = later * flutDepth * 0.0012f / (2.0f * kPi * flutterRate);
        const float d = baseDelay - strongDelay
                      + sr * (wowSec * (std::sin (2.0f * kPi * wowPhase) + 6.0f * drift)
                              + flutSec * std::sin (2.0f * kPi * flutterPhase));
        return strongOut (readCubic (d), c);
    }

    float process (float x, const Controls& c)
    {
        if (c.strong) return processStrong (x, c);
        // Record: pre-emphasis, then the tape itself. Past the second dub each copy is
        // recorded lower, so saturation stops piling up and the far end stays usable.
        float y = preEmph.process (x);
        // Chrome and metal take more level before they compress.
        const float headroom = c.tape == TapeType::normal ? 1.0f : c.tape == TapeType::chrome ? 0.85f : 0.72f;
        const float drive = (0.5f + 1.9f * c.drive) * (pass < 3 ? 1.0f : 0.7f) * headroom;
        const float bias = 0.08f;   // a slightly asymmetric curve: even harmonics, like real oxide
        y = (std::tanh (drive * y + bias) - std::tanh (bias)) / drive;
        y = deEmph.process (y);
        y = lowLoss.process (headBump.process (y));
        y = gap2.process (gap1.process (y));

        // Transport: write, then read back from a head whose position wobbles.
        delay[(size_t) w] = y;
        if (++w == (int) delay.size()) w = 0;

        wowPhase += wowRate / sr;       if (wowPhase >= 1.0f) wowPhase -= 1.0f;
        flutterPhase += flutterRate / sr; if (flutterPhase >= 1.0f) flutterPhase -= 1.0f;
        const float drift = driftLp.lp (rng.bipolar());   // slow random wander on top of the wow cycle

        // Depth in seconds of head travel: 0.35 % wow and 0.12 % flutter at full, per pass.
        const float later = pass < 3 ? 1.0f : 0.6f;   // past the second dub, speed errors stop piling up
        // The depths come from controls that a host moves once per block; used as they arrive, every step is a jump of the read head
        // (an audible click on sustained material at large blocks: controlproof, WOW ramp at block 512). A 20 ms glide per sample; a constant setting
        // stays bit-identical because the glide starts on the first value it sees and adds exactly 0 once there.
        if (depthInit == 0) { wowDepth = c.wow; flutDepth = c.flutter; depthInit = 1; }
        const float glide = 1.0f - std::exp (-1.0f / (0.02f * sr));
        wowDepth += (c.wow - wowDepth) * glide;
        flutDepth += (c.flutter - flutDepth) * glide;
        const float wowSec = later * wowDepth * 0.0035f / (2.0f * kPi * wowRate);
        const float flutSec = later * flutDepth * 0.0012f / (2.0f * kPi * flutterRate);
        const float d = baseDelay
                      + sr * (wowSec * (std::sin (2.0f * kPi * wowPhase) + 6.0f * drift)
                              + flutSec * std::sin (2.0f * kPi * flutterPhase));
        y = readCubic (d);

        // Worn oxide: now and then the level sags for a few tens of ms.
        if (dropLeft > 0)
        {
            --dropLeft;
            dropEnv += (dropDepth - dropEnv) * 0.004f;
        }
        else
        {
            dropEnv += (1.0f - dropEnv) * 0.002f;
            const float chancePerSec = c.wear * c.wear * 1.6f;
            if (rng.next() < chancePerSec / sr)
            {
                dropLeft = (int) ((0.02f + 0.07f * rng.next()) * sr);
                dropDepth = 1.0f - (0.25f + 0.55f * rng.next()) * c.wear;
            }
        }
        y *= dropEnv;

        // Hiss of this trip: band-shaped noise, about -62 dB at full per pass.
        const float n = hissLp.lp (noise.bipolar());
        const float shaped = n - hissHp.lp (n);
        const float hissScale = c.tape == TapeType::normal ? 1.0f : c.tape == TapeType::chrome ? 0.63f : 0.5f;   // -4 dB, -6 dB
        y += shaped * c.hiss * 0.0035f * hissScale;
        return y;
    }

    // ---- TRACK mode (low latency) ------------------------------------------------------------------------------------------
    // The five trips of a dub no longer each have their own moving head. Every trip still runs its record/playback chain, wow and flutter
    // oscillators, dropouts and hiss exactly as in process(), but its head movement is only ADDED to `offset`; the engine reads ONE head
    // for all trips (KasetEngine::processTrack). process() above is not touched by any of this: TRACK off stays bit-exact.

    /** Full-depth head travel of this trip in samples (wow, with room for the slow drift on top; flutter), for the engine's WOW cap. */
    float wowUnitSamples() const { return (pass < 3 ? 1.0f : 0.6f) * sr * 0.0035f / (2.0f * kPi * wowRate) * kDriftAllowance; }
    float flutUnitSamples() const { return (pass < 3 ? 1.0f : 0.6f) * sr * 0.0012f / (2.0f * kPi * flutterRate); }
    /** The flutter depth this trip is really using now (the glided one). */
    float flutterDepthNow (const Controls& c) const { return depthInit != 0 ? flutDepth : c.flutter; }
    /** Empties the head's delay line (entering MIX from TRACK: it must not replay audio from long ago). */
    void clearDelay() { std::fill (delay.begin(), delay.end(), 0.0f); w = 0; }

    /** process() without the read head: same chain, same random draws in the same order, same dropouts and hiss. The head movement of this
        trip (samples, around zero) is added to `offset`. `wowCap` limits the WOW depth used (0..1). */
    float processTrack (float x, const Controls& c, float wowCap, float& offset)
    {
        float y;
        if (c.strong) y = strongChain (x, c, false);   // no oversampling here: its delay is what TRACK exists to avoid
        else
        {
        y = preEmph.process (x);
        const float headroom = c.tape == TapeType::normal ? 1.0f : c.tape == TapeType::chrome ? 0.85f : 0.72f;
        const float drive = (0.5f + 1.9f * c.drive) * (pass < 3 ? 1.0f : 0.7f) * headroom;
        const float bias = 0.08f;
        y = (std::tanh (drive * y + bias) - std::tanh (bias)) / drive;
        y = deEmph.process (y);
        y = lowLoss.process (headBump.process (y));
        y = gap2.process (gap1.process (y));
        }

        wowPhase += wowRate / sr;       if (wowPhase >= 1.0f) wowPhase -= 1.0f;
        flutterPhase += flutterRate / sr; if (flutterPhase >= 1.0f) flutterPhase -= 1.0f;
        const float drift = driftLp.lp (rng.bipolar());

        const float later = pass < 3 ? 1.0f : 0.6f;
        if (depthInit == 0) { wowDepth = c.wow; flutDepth = c.flutter; depthInit = 1; }
        const float glide = 1.0f - std::exp (-1.0f / (0.02f * sr));
        wowDepth += (c.wow - wowDepth) * glide;
        flutDepth += (c.flutter - flutDepth) * glide;
        const float wowUsed = std::min (wowDepth, wowCap);
        const float wowSec = later * wowUsed * 0.0035f / (2.0f * kPi * wowRate);
        const float flutSec = later * flutDepth * 0.0012f / (2.0f * kPi * flutterRate);
        offset += sr * (wowSec * (std::sin (2.0f * kPi * wowPhase) + 6.0f * drift)
                        + flutSec * std::sin (2.0f * kPi * flutterPhase));

        if (c.strong) return strongOut (y, c);
        if (dropLeft > 0)
        {
            --dropLeft;
            dropEnv += (dropDepth - dropEnv) * 0.004f;
        }
        else
        {
            dropEnv += (1.0f - dropEnv) * 0.002f;
            const float chancePerSec = c.wear * c.wear * 1.6f;
            if (rng.next() < chancePerSec / sr)
            {
                dropLeft = (int) ((0.02f + 0.07f * rng.next()) * sr);
                dropDepth = 1.0f - (0.25f + 0.55f * rng.next()) * c.wear;
            }
        }
        y *= dropEnv;

        const float n = hissLp.lp (noise.bipolar());
        const float shaped = n - hissHp.lp (n);
        const float hissScale = c.tape == TapeType::normal ? 1.0f : c.tape == TapeType::chrome ? 0.63f : 0.5f;
        y += shaped * c.hiss * 0.0035f * hissScale;
        return y;
    }

    /** Headroom factor for the slow random drift on top of the wow sine (drift is a 0.35 Hz low-pass of white noise: measured peaks stay
        far under 0.05; 6 * 0.05 = 0.3 of the sine's depth). */
    static constexpr float kDriftAllowance = 1.3f;

private:
    /** ln cosh from a table: cubic between points 1/64 apart, with tanh as the slope. Error under 1e-9, at a fraction of the cost of exp + log1p. */
    struct LogCosh
    {
        static constexpr int kPerUnit = 64, kSize = 16 * kPerUnit;
        double c[kSize][4];
        LogCosh()
        {
            const double h = 1.0 / kPerUnit;
            for (int i = 0; i < kSize; ++i)
            {
                const double a = i * h, b = a + h, y0 = exact (a), y1 = exact (b), m0 = std::tanh (a) * h, m1 = std::tanh (b) * h;
                c[i][0] = y0; c[i][1] = m0; c[i][2] = 3.0 * (y1 - y0) - 2.0 * m0 - m1; c[i][3] = 2.0 * (y0 - y1) + m0 + m1;
            }
        }
        static double exact (double a) { return a + std::log1p (std::exp (-2.0 * a)) - 0.69314718055994531; }
    };
    static double logCosh (double u)
    {
        static const LogCosh table;
        const double a = std::abs (u), x = a * LogCosh::kPerUnit;
        if (x >= (double) LogCosh::kSize) return a - 0.69314718055994531;   // past 16 the curve is a straight line to the last bit
        const int i = (int) x;
        const double f = x - i, *k = table.c[i];
        return k[0] + f * (k[1] + f * (k[2] + f * k[3]));
    }

    static constexpr double kRest = 0.08, kRestOut = 0.07982976911113136;   // the bias, and tanh of it

    /** One sample of saturation at the doubled rate: the mean of tanh over the step from the last input to this one. */
    float magnetise (float x, float drive)
    {
        const double u = (double) (drive * x) + kRest;
        const double F = logCosh (u), du = u - u1;
        const double m = std::abs (du) > 1.0e-4 ? (F - F1) / du : std::tanh (0.5 * (u + u1));
        u1 = u; F1 = F;
        const float out = (float) (m - kRestOut);
        // Averaging over the step costs a little treble; this pole puts it back.
        air = 1.55f * out - 0.55f * air;
        return air / drive;
    }

    void glideDepths (const Controls& c)
    {
        if (depthInit == 0) { wowDepth = c.wow; flutDepth = c.flutter; depthInit = 1; }
        wowDepth += (c.wow - wowDepth) * depthGlide;
        flutDepth += (c.flutter - flutDepth) * depthGlide;
    }

    float readCubic (float d) const
    {
        const int N = (int) delay.size();
        const int i = (int) d;
        const float f = d - (float) i;
        auto at = [&] (int k) { int j = w - k; while (j < 0) j += N; return delay[(size_t) j]; };
        const float y0 = at (i - 1), y1 = at (i), y2 = at (i + 1), y3 = at (i + 2);
        const float c1 = 0.5f * (y2 - y0), c2 = y0 - 2.5f * y1 + 2.0f * y2 - 0.5f * y3, c3 = 0.5f * (y3 - y0) + 1.5f * (y1 - y2);
        return ((c3 * f + c2) * f + c1) * f + y1;
    }

    float sr = 44100.0f, baseDelay = 132.0f;
    Rng rng, noise;
    int pass = 0;
    Biquad preEmph, deEmph, headBump, lowLoss, gap1, gap2;
    std::vector<float> delay;
    int w = 0;
    float wowRate = 0.6f, flutterRate = 7.0f, wowPhase = 0.0f, flutterPhase = 0.0f;
    OnePole driftLp, hissLp, hissHp;
    float dropEnv = 1.0f, dropDepth = 1.0f;
    int dropLeft = 0;
    float wowDepth = 0.0f, flutDepth = 0.0f; int depthInit = 0;

    // The 2.0 tape
    HalfBand half;
    double u1 = 0.0, F1 = 0.0;
    float air = 0.0f, strongDelay = 0.0f, depthGlide = 0.001f;
};

class KasetEngine
{
public:
    static constexpr int kMaxGen = 5;

    void prepare (double sampleRate)
    {
        sr = (float) sampleRate;
        for (int ch = 0; ch < 2; ++ch)
            for (int g = 0; g < kMaxGen; ++g)
                // Left and right share the deck's speed and dropouts, not its hiss.
                passes[ch][g].prepare (sr, 1983u + 7919u * (uint32_t) g, 5501u + 7919u * (uint32_t) g + (uint32_t) ch * 104729u, g);
        applyTape (TapeType::normal);

        // Azimuth: the right head sits a hair behind the left.
        azimuth.assign ((size_t) (0.001f * sr) + 4, 0.0f);
        aw = 0;
        azimuthSamples = 0.00004f * sr;

        // Fewer generations wait in a plain delay, so the total latency never changes.
        passDelay = (int) std::round (0.003f * sr);
        for (auto& p : pad) p.assign ((size_t) (kMaxGen * passDelay) + 4, 0.0f);
        for (auto& p : padNext) p.assign (pad[0].size(), 0.0f);
        genNow = 0;
        pw = 0;

        // TRACK mode: ONE head centred at 1.5 ms, no pad. Its room is [kHeadMin, 2 * centre - kHeadMin]; the cubic reader needs
        // d >= 2, so kHeadMin = 3 keeps one sample of margin at the near end, and the line is longer than the far end by more than the reader's reach.
        trackCentre = (int) std::round (0.0015f * sr);
        trackRoom = std::max (1.0f, (float) trackCentre - kHeadMin);
        for (auto& l : trackLine) l.assign ((size_t) (2 * trackCentre) + 16, 0.0f);
        for (auto& l : trackLineNext) l.assign ((size_t) (2 * trackCentre) + 16, 0.0f);
        tGenNow = tGenNext = 0; tCap[0] = tCap[1] = -1.0f;
        tlw = 0;
        // Worst-case head travel at full WOW and full FLUTTER, per generation (sum over the trips that run).
        float ww = 0.0f, ff = 0.0f;
        for (int g = 0; g < kMaxGen; ++g)
        {
            ww += passes[0][g].wowUnitSamples();
            ff += passes[0][g].flutUnitSamples();
            trackWowFull[g] = ww;
            trackFlutFull[g] = ff;
        }
        track = false;
        resetTrackStats();
    }

    /** In place, stereo. */
    void process (float* L, float* R, int n, const Controls& c)
    {
        if (c.tape != currentTape)
            applyTape (c.tape);
        if (track)
        {
            processTrack (L, R, n, c);
            return;
        }
        const int gen = std::clamp (c.generation, 1, kMaxGen);
        if (genNow == 0) genNow = genNext = gen;
        const int N = (int) pad[0].size();

        for (int s = 0; s < n; ++s)
        {
            float x[2] = { L[s], R[s] };
            const float m = dubFade (gen, kMaxGen * passDelay);
            for (int ch = 0; ch < 2; ++ch)
            {
                auto behind = [&] (const std::vector<float>& p, int by) { int j = pw - by; if (j < 0) j += N; return p[(size_t) j]; };
                // Both tapes change dubs the same way (24 Dec 2026; the 1.1.0 tape clicked there). While the number holds, this is the
                // 1.1.0 chain sample for sample: the same trips, written to pad and read the same distance behind.
                float y = x[ch], now = 0.0f, next = 0.0f;
                for (int g = 1, last = std::max (genNow, genNext); g <= last; ++g)
                {
                    y = passes[ch][g - 1].process (y, c);
                    if (g == genNow) now = y;
                    if (g == genNext) next = y;
                }
                pad[ch][(size_t) pw] = now;
                padNext[ch][(size_t) pw] = next;
                x[ch] = behind (pad[ch], (kMaxGen - genNow) * passDelay);
                if (genNext != genNow) x[ch] += m * (behind (padNext[ch], (kMaxGen - genNext) * passDelay) - x[ch]);
            }
            if (++pw == N) pw = 0;

            // Azimuth error on the right channel: a tiny delay that dulls the stereo top.
            azimuth[(size_t) aw] = x[1];
            const int M = (int) azimuth.size();
            const float az = azimuthSamples;
            const int i = (int) az;
            const float f = az - (float) i;
            auto at = [&] (int k) { int q = aw - k; while (q < 0) q += M; return azimuth[(size_t) q]; };
            const float r = at (i) + f * (at (i + 1) - at (i));
            if (++aw == M) aw = 0;
            L[s] = x[0];
            R[s] = r;
        }
    }

    /** What the tape does to a quiet tone, in dB, for the screen: the same filters, corners and per-deck spread the trips run (generation 1 = master).
        Saturation, wow and azimuth are not in it. */
    static float responseDb (float hz, int generation, TapeType t, float sampleRate)
    {
        const double w = 2.0 * 3.14159265358979 * hz / sampleRate;
        double power = 1.0;
        auto through = [&] (const Biquad& b)
        {
            auto sq = [w] (double k0, double k1, double k2) { const double re = k0 + k1 * std::cos (w) + k2 * std::cos (2 * w), im = k1 * std::sin (w) + k2 * std::sin (2 * w); return re * re + im * im; };
            power *= sq (b.b0, b.b1, b.b2) / sq (1.0, b.a1, b.a2);
        };
        for (int g = 0; g < std::clamp (generation, 1, kMaxGen); ++g)
        {
            Rng r (1983u + 7919u * (uint32_t) g);
            const float spread = 1.0f + 0.06f * r.bipolar(), top = topHz (g, t);
            Biquad b;
            b.set (Biquad::peak, 85.0f * spread, 1.1f, 2.2f, sampleRate);      through (b);
            b.set (Biquad::highpass, 32.0f * spread, 0.6f, 0.0f, sampleRate);  through (b);
            b.set (Biquad::lowpass, top, 0.58f, 0.0f, sampleRate);             through (b);
            b.set (Biquad::lowpass, top * 1.7f, 0.5f, 0.0f, sampleRate);       through (b);
        }
        return (float) (10.0 * std::log10 (power + 1.0e-20));
    }

    /** Fixed for every generation: five trips' worth of head delay (MIX), or the single head's centre (TRACK). */
    int latency() const { return track ? trackCentre : kMaxGen * passDelay; }

    /** The latency of each mode at a sample rate, without an engine at hand (same float arithmetic as prepare()). */
    static int latencyFor (double sampleRate, bool trackMode)
    {
        const float s = (float) sampleRate;
        return trackMode ? (int) std::round (0.0015f * s) : kMaxGen * (int) std::round (0.003f * s);
    }

    /** TRACK (true) = one low-latency head; MIX (false) = the five-trip transport, bit-exact with before. Switching empties the lines the
        new mode is about to read, so nothing from the other mode's past replays. The caller fades the output around the switch. */
    void setTrack (bool on)
    {
        if (on == track)
            return;
        track = on;
        if (on)
        {
            for (auto& l : trackLine) std::fill (l.begin(), l.end(), 0.0f);
            for (auto& l : trackLineNext) std::fill (l.begin(), l.end(), 0.0f);
            tlw = 0;
            tGenNow = tGenNext = 0; tCap[0] = tCap[1] = -1.0f;
        }
        else
        {
            for (auto& ch : passes) for (auto& p : ch) p.clearDelay();
            for (auto& pd : pad) std::fill (pd.begin(), pd.end(), 0.0f);
            for (auto& pd : padNext) std::fill (pd.begin(), pd.end(), 0.0f);
            pw = 0;
        }
        genNow = 0;
        std::fill (azimuth.begin(), azimuth.end(), 0.0f);
        aw = 0;
    }
    bool isTrack() const { return track; }

    /** The largest WOW depth (0..1) TRACK allows for a generation and a flutter depth so the head keeps its room. */
    float trackWowCap (int gen, float flutterDepth) const
    {
        const int g = std::clamp (gen, 1, kMaxGen) - 1;
        const float avail = trackRoom - flutterDepth * trackFlutFull[g] - 1.0f;   // 1 sample kept free for float rounding
        return std::clamp (avail / trackWowFull[g], 0.0f, 1.0f);
    }

    // Head statistics since the last reset, for the tests: where the single head has been (samples of delay) and how often the hard clamp had to act.
    void resetTrackStats() { headMin = 1.0e9f; headMax = -1.0e9f; clampHits = 0; }
    float trackHeadMin() const { return headMin; }
    float trackHeadMax() const { return headMax; }
    long trackClampHits() const { return clampHits; }
    float trackHeadLowLimit() const { return kHeadMin; }
    float trackHeadHighLimit() const { return 2.0f * (float) trackCentre - kHeadMin; }

private:
    void applyTape (TapeType t)
    {
        currentTape = t;
        for (int ch = 0; ch < 2; ++ch)
            for (int g = 0; g < kMaxGen; ++g)
                passes[ch][g].setTop (topHz (g, t));
    }

    /** Top end each trip can hold. Type I at 4.76 cm/s; chrome and metal hold more.
        The first dubs lose the most; later ones lose less, so the far end still works on a mix bus. */
    static float topHz (int g, TapeType t)
    {
        const float type = t == TapeType::normal ? 1.0f : t == TapeType::chrome ? 1.18f : 1.3f;
        const float loss = g <= 2 ? std::pow (0.86f, (float) g) : 0.7396f * std::pow (0.95f, (float) (g - 2));
        return 15500.0f * loss * type;
    }

    /** TRACK: every trip's chain without its own head, then one head (centre 1.5 ms) moved by the sum of the trips' wow and flutter. */
    void processTrack (float* L, float* R, int n, const Controls& c)
    {
        const int gen = std::clamp (c.generation, 1, kMaxGen);
        if (tGenNow == 0) tGenNow = tGenNext = gen;
        const float lo = kHeadMin, hi = trackHeadHighLimit();
        // A change of dubs (24 Dec 2026; it clicked): the new chain runs alongside for 30 ms, so the trips it adds settle on the music,
        // then a 20 ms cross-fade, each chain read through its own head. While the number holds, the chain of before sample for sample.
        const int fill = (int) (0.03f * sr), len = std::max (1, (int) (0.02f * sr));
        const float capGlide = 1.0f - std::exp (-1.0f / (0.05f * sr));
        for (int s = 0; s < n; ++s)
        {
            if (tGenNext != tGenNow && tFade >= fill + len)
            {
                for (int ch = 0; ch < 2; ++ch) std::swap (trackLine[ch], trackLineNext[ch]);
                tGenNow = tGenNext;
            }
            if (tGenNext == tGenNow && gen != tGenNow) { tGenNext = gen; tFade = 0; }
            float m = 0.0f;
            if (tGenNext != tGenNow)
            {
                const float u = std::clamp ((float) (tFade++ - fill) / (float) len, 0.0f, 1.0f);
                m = u * u * (3.0f - 2.0f * u);
            }
            const int last = std::max (tGenNow, tGenNext);

            float x[2] = { L[s], R[s] };
            float off[2] = { 0.0f, 0.0f }, offNext[2] = { 0.0f, 0.0f };
            for (int ch = 0; ch < 2; ++ch)
            {
                // The WOW room shrinks with every trip: glided (50 ms), or a change of dubs moves the head at once and clicks.
                const float want = trackWowCap (last, passes[ch][0].flutterDepthNow (c));
                tCap[ch] = tCap[ch] < 0.0f ? want : tCap[ch] + (want - tCap[ch]) * capGlide;
                const float cap = tCap[ch];
                float y = x[ch], acc = 0.0f, now = 0.0f, next = 0.0f;
                for (int g = 1; g <= last; ++g)
                {
                    y = passes[ch][g - 1].processTrack (y, c, cap, acc);
                    if (g == tGenNow) { now = y; off[ch] = acc; }
                    if (g == tGenNext) { next = y; offNext[ch] = acc; }
                }
                trackLine[ch][(size_t) tlw] = now;
                trackLineNext[ch][(size_t) tlw] = next;
            }
            if (++tlw == (int) trackLine[0].size()) tlw = 0;

            for (int ch = 0; ch < 2; ++ch)
            {
                float d = (float) trackCentre + off[ch];
                if (d < lo || d > hi) { d = std::clamp (d, lo, hi); ++clampHits; }
                headMin = std::min (headMin, d);
                headMax = std::max (headMax, d);
                x[ch] = readCubicAt (trackLine[ch], tlw, d);
                if (tGenNext != tGenNow)
                {
                    const float dn = std::clamp ((float) trackCentre + offNext[ch], lo, hi);
                    x[ch] += m * (readCubicAt (trackLineNext[ch], tlw, dn) - x[ch]);
                }
            }

            // Azimuth error on the right channel, as in MIX.
            azimuth[(size_t) aw] = x[1];
            const int M = (int) azimuth.size();
            const float az = azimuthSamples;
            const int i = (int) az;
            const float f = az - (float) i;
            auto at = [&] (int k) { int q = aw - k; while (q < 0) q += M; return azimuth[(size_t) q]; };
            const float r = at (i) + f * (at (i + 1) - at (i));
            if (++aw == M) aw = 0;
            L[s] = x[0];
            R[s] = r;
        }
    }

    /** A change of the number of dubs without a click (the 2.0 tape since Dec 2026, the 1.1.0 tape and TRACK since 24 Dec): the new chain fills while the old one still plays (15 ms), then a 20 ms
        cross-fade. Returns the weight of the new one. A further change waits until this one is over. */
    float dubFade (int want, int fill)
    {
        const int len = std::max (1, (int) (0.02f * sr));
        if (genNext != genNow && fadePos >= fill + len)
        {
            for (int ch = 0; ch < 2; ++ch) std::swap (pad[ch], padNext[ch]);
            genNow = genNext;
        }
        if (genNext == genNow)
        {
            if (want == genNow) return 0.0f;
            genNext = want;
            fadePos = 0;
            for (auto& ch : passes) for (int g = genNow; g < want; ++g) ch[g].clearDelay();   // what stood there is old sound
        }
        const float u = std::clamp ((float) (fadePos++ - fill) / (float) len, 0.0f, 1.0f);
        return u * u * (3.0f - 2.0f * u);
    }

    /** Cubic read `d` samples behind the write position `wpos` (the index the NEXT sample goes to), same convention as Pass::readCubic. */
    static float readCubicAt (const std::vector<float>& line, int wpos, float d)
    {
        const int N = (int) line.size();
        const int i = (int) d;
        const float f = d - (float) i;
        auto at = [&] (int k) { int j = wpos - k; while (j < 0) j += N; return line[(size_t) j]; };
        const float y0 = at (i - 1), y1 = at (i), y2 = at (i + 1), y3 = at (i + 2);
        const float c1 = 0.5f * (y2 - y0), c2 = y0 - 2.5f * y1 + 2.0f * y2 - 0.5f * y3, c3 = 0.5f * (y3 - y0) + 1.5f * (y1 - y2);
        return ((c3 * f + c2) * f + c1) * f + y1;
    }

    static constexpr float kHeadMin = 3.0f;

    float sr = 44100.0f;
    Pass passes[2][kMaxGen];
    TapeType currentTape = TapeType::normal;
    std::vector<float> azimuth, pad[2], padNext[2];
    int genNow = 0, genNext = 0, fadePos = 0;   // the 2.0 tape's change of dub; 0 = take the first value seen
    int aw = 0, pw = 0, passDelay = 132;
    float azimuthSamples = 0.0f;

    // TRACK
    bool track = false;
    int trackCentre = 66, tlw = 0;
    float trackRoom = 63.0f;
    float trackWowFull[kMaxGen] {}, trackFlutFull[kMaxGen] {};
    std::vector<float> trackLine[2], trackLineNext[2];
    int tGenNow = 0, tGenNext = 0, tFade = 0;
    float tCap[2] { -1.0f, -1.0f };   // TRACK's change of dub, as genNow / genNext / fadePos in MIX
    float headMin = 1.0e9f, headMax = -1.0e9f;
    long clampHits = 0;
};
} // namespace kaset
