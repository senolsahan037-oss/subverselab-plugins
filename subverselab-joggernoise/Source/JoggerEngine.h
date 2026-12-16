#pragma once
/*  JOGGERNOISE v0.4 engine: plain C++, no JUCE, no allocation after prepare(), deterministic (fixed seeds, per-sample
    state only, so any block size gives the same output).

    Dirt that lives inside the input: no input, no dirt. Built against measured references (reference/measurements.json):
    the signal itself is bent, nothing is laid over it, so the level stays and the dirt replaces the clean partials.
      DRIVE  saturation that takes its character from the engines that are up: TRACE round and soft, GRIT hard with a push in the
             mids, CRUSH squared off (its steps flatten out). Quiet comes up, loud is held, a hit keeps its punch; BIAS leans it (even harmonics).
             Four times oversampled. The engines then bend the saturated signal, and a last soft stage presses dirt and signal together.
      TRACE  the signal shifts its own reading time (a stylus tracing a groove): the delay follows the band around TONE of the
             signal and then of the traced signal (two passes), so a full harmonic series grows with level and frequency. PINCH: the square of the signal with
             opposite sign left and right (even harmonics, wide). CRACKLE: surface ticks whose size follows the input.
      GRIT   the reading time shaken by noise (or a sine) around FREQ, up to 0.2 ms rms: a pure time shake, no level change.
             NOISE = one shake for both sides, WIDE = its own shake per side, SINE = a clean tone shake.
      CRUSH  sample-and-hold down to DOWN Hz (JITTER shakes the clock) and cut to BITS on a companded scale (finer steps for
             quiet sounds): aliasing and steps that follow the input.
    JOG: a rhythmic envelope locked to the host's beat (RATE, SHAPE, SWING); depth JOG moves the effect amount per step.
    MIX: dry/processed; OUT: output gain. The dry is delayed by latency() samples (3 ms) and reported to the host; after that
    delay IN off (whatever OUT says), or MIX 0 at OUT 0 dB, is the input bit for bit. */
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace svl::jogger
{
enum GritMode { kNoise = 0, kWide, kSine, kNumModes };
constexpr int kNumRates = 7;
/** RATE choices in beats: 1/2, 1/4, 1/8, 1/16, 1/32, 1/8T, 1/16T. */
inline double rateBeats (int i)
{
    static const double b[kNumRates] = { 2.0, 1.0, 0.5, 0.25, 0.125, 1.0 / 3.0, 1.0 / 6.0 };
    return b[std::clamp (i, 0, kNumRates - 1)];
}

struct Controls
{
    bool in = true;
    float drive = 0.4f;      // 0..1, up to +30 dB into the saturation
    float bias = 0.25f;      // 0..1, asymmetry
    float trace = 0.4f;      // 0..1
    float tone = 2500.0f;    // Hz, centre of the traced band
    float pinch = 0.0f;      // 0..1
    float crackle = 0.0f;    // 0..1
    float grit = 0.35f;      // 0..1
    float gritFreq = 3000.0f;// Hz
    int gritMode = kNoise;
    float crush = 0.3f;      // 0..1, amount of the crushed signal
    float down = 11025.0f;   // Hz, hold rate
    float bits = 10.0f;      // 1..16
    float jitter = 0.0f;     // 0..1
    float jog = 0.5f;        // 0 steady .. 1 full
    int rate = 2;
    float shape = 0.3f;
    float swing = 0.0f;
    float mix = 1.0f;        // 0..1
    float outDb = 0.0f;
};

struct Transport
{
    double bpm = 120.0;
    double ppq = 0.0;     // host position in beats at the block start (used when playing)
    bool playing = false;
};

/** The gate's envelope (0..1) at a position in steps. Pure: the panel draws with it too. */
inline float gateEnvelope (double stepPos, float shape, float swing, double stepSeconds)
{
    double pair = std::fmod (stepPos, 2.0);
    if (pair < 0.0) pair += 2.0;
    const double split = 1.0 + 0.5 * (double) std::clamp (swing, 0.0f, 1.0f);
    double t, len;
    if (pair < split) { t = pair / split; len = split; }
    else              { t = (pair - split) / (2.0 - split); len = 2.0 - split; }
    const double sec = t * len * stepSeconds, span = len * stepSeconds;
    const double s = (double) std::clamp (shape, 0.0f, 1.0f);
    const double attack = std::max (0.001, s * s * 0.45 * span);
    const double tau = (0.04 + 0.9 * s) * span;
    if (sec < attack) return (float) (sec / attack);
    return (float) std::exp (-(sec - attack) / tau);
}

class Rng
{
public:
    explicit Rng (uint32_t seed = 1) : s (seed ? seed : 1u) {}
    float bi() noexcept { s ^= s << 13; s ^= s >> 17; s ^= s << 5; return (float) (int32_t) s * (1.0f / 2147483648.0f); }
    float uni() noexcept { return 0.5f * (bi() + 1.0f); }
private:
    uint32_t s;
};

/** Topology-preserving state-variable filter, band-pass output with unit peak gain. */
struct Svf
{
    float ic1 = 0, ic2 = 0;
    float bp (float x, float g, float k) noexcept
    {
        const float a1 = 1.0f / (1.0f + g * (g + k)), a2 = g * a1, a3 = g * a2;
        const float v3 = x - ic2, v1 = a1 * ic1 + a2 * v3, v2 = ic2 + a2 * ic1 + a3 * v3;
        ic1 = 2.0f * v1 - ic1; ic2 = 2.0f * v2 - ic2;
        return v1 * k;   // band-pass normalised to 1 at the centre
    }
};

/** A setting on its way: slides to a new value in about 10 ms and then stands exactly on it, so a turned knob or a preset does
    not click and a still setting sounds as if the slide were not there. */
struct Glide
{
    float v = 0.0f;
    float to (float target, float a) noexcept
    {
        if (v == target) return v;
        v += a * (target - v);
        if (std::abs (target - v) <= 1.0e-4f * std::abs (target) + 1.0e-7f) v = target;
        return v;
    }
};

/** Second-order bell (Simper SVF). The same bell with -dB is its exact inverse. */
struct Bell
{
    float a1 = 1, a2 = 0, a3 = 0, m1 = 0, ic1 = 0, ic2 = 0;
    void set (double f, double q, double dB, double fs) noexcept
    {
        const double A = std::pow (10.0, dB / 40.0), g = std::tan (3.14159265358979 * f / fs), k = 1.0 / (q * A);
        a1 = (float) (1.0 / (1.0 + g * (g + k))); a2 = (float) g * a1; a3 = (float) g * a2; m1 = (float) (k * (A * A - 1.0));
    }
    float run (float x) noexcept
    {
        const float v3 = x - ic2, v1 = a1 * ic1 + a2 * v3, v2 = ic2 + a2 * ic1 + a3 * v3;
        ic1 = 2.0f * v1 - ic1; ic2 = 2.0f * v2 - ic2;
        return x + m1 * v1;
    }
};

/** The saturation: what DRIVE does, one per channel, 4x oversampled (linear phase, kDelay samples late). */
class Saturator
{
public:
    static constexpr int kOver = 4, kTaps = 97, kPhase = 25, kDelay = (kTaps - 1) / kOver;
    static constexpr double kDcHz = 12.0;
    static constexpr float kRef = 0.32f;     // the level that keeps its level: below it comes up, above it is held

    struct Shape { float gain = 1, norm = 1, hard = 0, lean = 0, leanOut = 0;
        void slide (const Shape& to, float a) noexcept
        {
            gain += a * (to.gain - gain); norm += a * (to.norm - norm); hard += a * (to.hard - hard);
            lean += a * (to.lean - lean); leanOut += a * (to.leanOut - leanOut);
        }
    };
    static float curve (float u, float hard) noexcept
    {
        const float u2 = u * u;
        return (1.0f - hard) * std::tanh (u) + hard * u / std::sqrt (std::sqrt (1.0f + u2 * u2));
    }
    static Shape shapeFor (float drive, float bias, float hard) noexcept
    {
        Shape s;
        s.gain = std::pow (10.0f, 30.0f * drive / 20.0f);
        s.hard = hard; s.lean = 0.7f * bias; s.leanOut = curve (s.lean, hard);
        s.norm = 2.0f * kRef / (curve (s.gain * kRef + s.lean, hard) - curve (-s.gain * kRef + s.lean, hard));
        return s;
    }
    void prepare (double sampleRate)
    {
        fs = sampleRate;
        // Kaiser-windowed low-pass at 4x
        const double fc = 0.116, beta = 7.0; double sum = 0.0;
        auto i0 = [] (double x) { double s = 1, t = 1; for (int k = 1; k < 30; ++k) { t *= (x / (2 * k)) * (x / (2 * k)); s += t; } return s; };
        for (int i = 0; i < kTaps; ++i)
        {
            const double m = i - (kTaps - 1) / 2.0, r = m / ((kTaps - 1) / 2.0);
            const double sinc = m == 0.0 ? 2.0 * fc : std::sin (2.0 * 3.14159265358979 * fc * m) / (3.14159265358979 * m);
            h[i] = (float) (sinc * i0 (beta * std::sqrt (std::max (0.0, 1.0 - r * r))) / i0 (beta)); sum += h[i];
        }
        for (auto& v : h) v = (float) (v / sum);
        for (int p = 0; p < kOver; ++p) for (int j = 0; j < kPhase; ++j) { const int i = p + j * kOver; hp4[p][j] = i < kTaps ? (float) kOver * h[i] : 0.0f; }
        hp = (float) std::exp (-2.0 * 3.14159265358979 * kDcHz / fs);
        reset();
    }
    void reset() { std::fill (up, up + 2 * kPhase, 0.0f); std::fill (dn, dn + 2 * kTaps, 0.0f); pu = pd = 0; x1 = y1 = 0; pre = Bell(); post = Bell(); }
    /** The mid push before the curve and its exact inverse after it. */
    void setPush (float dB) noexcept { pre.set (1200.0, 0.5, dB, fs * kOver); post.set (1200.0, 0.5, -dB, fs * kOver); }
    float run (float x, const Shape& s) noexcept
    {
        pu = pu == 0 ? kPhase - 1 : pu - 1; up[pu] = up[pu + kPhase] = x;
        for (int p = 0; p < kOver; ++p)
        {
            float v = pre.run (dot (hp4[p], up + pu, kPhase));
            v = s.norm * (curve (s.gain * v + s.lean, s.hard) - s.leanOut);
            v = post.run (v);
            pd = pd == 0 ? kTaps - 1 : pd - 1; dn[pd] = dn[pd + kTaps] = v;
            if (p == 0) out = dot (h, dn + pd, kTaps);
        }
        y1 = out - x1 + hp * y1; x1 = out;    // BIAS brings DC: remove it
        return y1;
    }
private:
    double fs = 48000.0;
    static float dot (const float* a, const float* b, int n) noexcept
    {
        float s[8] {}; int i = 0;
        for (; i + 8 <= n; i += 8) for (int j = 0; j < 8; ++j) s[j] += a[i + j] * b[i + j];
        float t = 0.0f;
        for (; i < n; ++i) t += a[i] * b[i];
        return t + s[0] + s[1] + s[2] + s[3] + s[4] + s[5] + s[6] + s[7];
    }
    float h[kTaps] {}, hp4[kOver][kPhase] {}, up[2 * kPhase] {}, dn[2 * kTaps] {};
    int pu = 0, pd = 0;
    float hp = 0, x1 = 0, y1 = 0, out = 0;
    Bell pre, post;
};

class Engine
{
public:
    static constexpr double kLatencyMs = 3.0;     // room for the reading time to move both ways
    static constexpr double kGritRmsMs = 0.20;    // GRIT 100: rms of the time shake (measured references: 0.035 - 0.143 ms)
    static constexpr float  kTraceIndex = 86.0f; // TRACE 100: phase swing (rad) at TONE for a band level of 1.0

    static int latencyFor (double sampleRate) { return (int) std::ceil (kLatencyMs * 0.001 * (sampleRate > 0.0 ? sampleRate : 48000.0)); }
    int latency() const noexcept { return lat; }

    void prepare (double sampleRate)
    {
        fs = sampleRate > 0.0 ? sampleRate : 48000.0;
        lat = latencyFor (fs);
        int size = 1; while (size < lat * 2 + 16) size <<= 1;
        line[0].assign ((size_t) size, 0.0f); line[1].assign ((size_t) size, 0.0f); mask = size - 1;
        for (auto& d : driven) d.assign ((size_t) size, 0.0f);
        for (auto& s : sat) s.prepare (fs);
        maxShift = std::min ((float) (1.94e-3 * fs), (float) (lat - Saturator::kDelay - 3));
        slide = (float) (1.0 - std::exp (-1.0 / (0.010 * fs)));
        punchAtt = (float) std::exp (-1.0 / (0.002 * fs)); punchRel = (float) std::exp (-1.0 / (0.060 * fs));
        fitCoef = std::exp (-1.0 / (0.030 * fs)); lowCoef = std::exp (-2.0 * kPi * Saturator::kDcHz / fs);
        dcCoef = (float) std::exp (-2.0 * kPi * 60.0 / fs);
        tickG = (float) std::tan (kPi * 1500.0 / fs);
        envAtt = (float) std::exp (-1.0 / (0.002 * fs)); envRel = (float) std::exp (-1.0 / (0.040 * fs));
        msCoef = (float) std::exp (-1.0 / (0.030 * fs));
        reset();
    }

    void reset()
    {
        for (auto& l : line) std::fill (l.begin(), l.end(), 0.0f);
        for (auto& l : driven) std::fill (l.begin(), l.end(), 0.0f);
        for (auto& s : sat) s.reset();
        fitXY = fitXX = fitQQ = fitXQ = fitQY = lowHp = lowX = 0.0; shaped = false; gateLag = 0.0f; punchIn = punchOut = outPk = 0.0f;
        wp = 0; ownPpq = 0.0; lastPpq = 0.0; lastGate = 1.0f; lastDirt = 0.0f; lastIn = 0.0f;
        for (int k = 0; k < 2; ++k) ch[k] = Chan();
        rc = Rng (0x9E3779B9u); rl = Rng (0x85EBCA6Bu); rr = Rng (0xC2B2AE35u); rk = Rng (0x27D4EB2Fu);
        env = 0.0f; sinePhase = 0.0; holdPhase = 1.0; holdStep = 1.0;
    }

    /** in/out may alias. Mono: pass the same pointers for both channels. */
    void process (const float* inL, const float* inR, float* outL, float* outR, int n, const Controls& c, const Transport& tr, float* dirtOut = nullptr, float* cleanOut = nullptr) noexcept
    {
        const double bpm = std::clamp (tr.bpm > 0.0 ? tr.bpm : 120.0, 20.0, 999.0);
        const double beatsPerSample = bpm / 60.0 / fs;
        if (tr.playing) ownPpq = tr.ppq;
        const double stepBeats = rateBeats (c.rate);
        const double stepSeconds = stepBeats * 60.0 / bpm;
        const double late = lat * beatsPerSample;       // the audio leaving now entered this many beats ago
        const float outTo = c.in ? std::pow (10.0f, c.outDb / 20.0f) : 1.0f;   // IN off is the input itself, at its own level: OUT belongs to the effect
        const float mixTo = c.in ? std::clamp (c.mix, 0.0f, 1.0f) : 0.0f;

        // DRIVE: hardness and mid push follow the engines that are up
        const float drive = std::clamp (c.drive, 0.0f, 1.0f);
        const float wT = c.trace + 0.5f * c.pinch + 0.15f, wG = c.grit, wC = c.crush;
        const float hard = (0.1f * wT + 0.75f * wG + 0.95f * wC) / (wT + wG + wC);
        const auto aim = Saturator::shapeFor (drive, c.bias, hard);
        const bool first = ! shaped;                                // the first block starts on the setting, later turns slide there
        if (first) { shape = aim; shaped = true; gritMode = c.gritMode; }
        const float at = first ? 1.0f : slide;
        const float pushTo = 3.0f + 9.0f * hard, push = gPush.to (pushTo, first ? 1.0f : (float) (1.0 - std::exp (-n / (0.010 * fs))));
        for (auto& s : sat) s.setPush (push);
        const float wetTo = std::min (1.0f, drive * 10.0f);           // the first tenth of DRIVE fades the saturated signal in
        const float pressTo = 1.0f + 0.8f * drive, pressNormTo = kPressRef / std::tanh (pressTo * kPressRef);

        // TRACE: the same phase swing at TONE wherever TONE is, so the time swing shrinks as TONE rises
        const double tone = std::clamp ((double) c.tone, 40.0, 0.45 * fs);
        const float traceTo = kTraceIndex * (1.0f - 0.45f * drive) * c.trace * c.trace * (float) (fs / (2.0 * kPi * tone));
        const float traceMax = 0.5f * maxShift;
        const float svfTo = (float) std::tan (kPi * tone / fs);
        constexpr float svfK = 0.5f;                    // Q 2
        const float pinchTo = 0.9f * c.pinch * c.pinch;
        // GRIT
        const float gritTo = c.grit * std::sqrt (c.grit) * (float) (kGritRmsMs * 0.001 * fs);
        const double gf = std::clamp ((double) c.gritFreq, 20.0, 0.45 * fs);
        const float gTo = (float) std::tan (kPi * gf / fs);
        constexpr float gK = 0.8f;                      // Q 1.25: about one octave of shake
        const double sineInc = gf / fs;
        // CRUSH
        const double holdInc = std::clamp ((double) c.down, 50.0, fs) / fs;
        const float levels = std::pow (2.0f, std::clamp (c.bits, 1.0f, 16.0f) - 1.0f);
        const float flat = 1.6f - 0.75f * drive;                    // DRIVE flattens the steps: quiet steps come up
        const float flatNorm = std::pow (Saturator::kRef, 1.0f - 0.625f * flat);
        // CRACKLE: up to ~120 ticks a second, size follows the input envelope
        const float crackP = (float) ((6.0 + 114.0 * c.crackle) / fs);

        // a new RATE, SHAPE or SWING jumps inside the step: the gate leaves from where it was
        if (! first && (c.rate != lastRate || c.shape != lastShape || c.swing != lastSwing))
            gateLag = lastGenv - gateEnvelope ((ownPpq - late) / stepBeats, c.shape, c.swing, stepSeconds);
        lastRate = c.rate; lastShape = c.shape; lastSwing = c.swing;

        double dirtSq = 0.0;
        float inPk = 0.0f;
        for (int i = 0; i < n; ++i)
        {
            line[0][(size_t) wp] = inL[i]; line[1][(size_t) wp] = inR[i];
            shape.slide (aim, slide);
            const float out = gOut.to (outTo, at), mix = gMix.to (mixTo, at), wet = gWet.to (wetTo, at), press = gPress.to (pressTo, at), pressNorm = gPressNorm.to (pressNormTo, at);
            const float traceK = gTrace.to (traceTo, at), svfG = gTone.to (svfTo, at), pinchK = gPinch.to (pinchTo, at), gG = gFreq.to (gTo, at);
            const float gritDev = gGrit.to (gritMode == c.gritMode ? gritTo : 0.0f, at), crush = gCrush.to (c.crush, at), jog = gJog.to (c.jog, at);
            if (gritMode != c.gritMode && gritDev == 0.0f) gritMode = c.gritMode;          // the shake stops, changes its kind, comes back
            const bool driving = drive > 0.0f || wet > 0.0f;
            if (driving) for (int k = 0; k < 2; ++k) driven[k][(size_t) wp] = sat[k].run (line[k][(size_t) wp], shape);
            const size_t dp = (size_t) ((wp - lat) & mask);
            const float x[2] = { line[0][dp], line[1][dp] };   // the dry, in time with the output
            const float a = std::max (std::abs (x[0]), std::abs (x[1]));
            inPk = std::max (inPk, a);
            env = a > env ? a + (env - a) * envAtt : a + (env - a) * envRel;

            float genv = gateEnvelope ((ownPpq - late) / stepBeats, c.shape, c.swing, stepSeconds);
            if (gateLag != 0.0f) { genv += gateLag; gateLag *= 1.0f - slide; if (std::abs (gateLag) < 1.0e-4f) gateLag = 0.0f; }
            lastGenv = genv;
            const float gate = 1.0f - jog * (1.0f - genv);
            ownPpq += beatsPerSample;

            // shared random draws, every sample whatever the settings (so changing a control never changes the seed path)
            const float wc = rc.bi(), wl = rl.bi(), wr = rr.bi();
            const float ev = rk.uni(), evSize = rk.bi(), jit = rk.bi(), evPan = rk.bi();
            sinePhase += sineInc; if (sinePhase >= 1.0) sinePhase -= 1.0;
            const float sine = (float) std::sin (2.0 * kPi * sinePhase) * 1.41421356f;
            const float cenv = env > 0.002f ? env : 0.0f;      // ticks as big as the input's envelope at most; none below -54 dBFS
            const float tick = ev < crackP ? evSize * std::abs (evSize) * cenv * c.crackle * tickGain() : 0.0f;

            holdPhase += holdStep;
            const bool take = holdPhase >= 1.0;
            float edge = 1.0f;                                 // how much of this sample lies after the new step (soft clock edges)
            if (take) { holdPhase -= 1.0; edge = holdInc > 0.999 ? 1.0f : (float) std::clamp (holdPhase / holdStep, 0.0, 1.0); holdStep = holdInc * (1.0 + 0.9 * (double) (c.jitter * jit)); }

            // DRIVE gives part of the input's own loud / quiet movement back, so a hit still hits (reference: Overdrive's Dynamics)
            punchIn = follow (punchIn, a); punchOut = follow (punchOut, outPk); outPk = 0.0f;
            const float punch = driving ? std::clamp (std::pow ((punchIn + 1.0e-4f) / (punchOut + 1.0e-4f), kPunch), 0.25f, 2.5f) : 1.0f;

            for (int k = 0; k < 2; ++k)
            {
                auto& h = ch[k];
                // TRACE: the band of the signal moves its own reading time; done twice, the second time from the traced signal
                // (the groove's harmonics bend too), never fed back, so a hot input stays a distortion and does not ring
                const auto swing = [&] (float b) { return traceMax * std::tanh (gate * traceK * b / traceMax); };
                const float lean = swing (h.band.bp (x[k], svfG, svfK));
                const float tShift = swing (h.band2.bp (traceK > 0.0f ? read (line[k], (float) lat + lean) : x[k], svfG, svfK));
                // GRIT
                float shake = sine;
                if (gritMode != kSine)
                {
                    const float w = (gritMode == kWide) ? (k == 0 ? wl : wr) : wc;
                    shake = h.shakeBand.bp (w, gG, gK);
                    h.ms = msCoef * h.ms + (1.0f - msCoef) * shake * shake;
                    shake = std::clamp (shake / std::sqrt (h.ms + 1.0e-12f), -4.0f, 4.0f);
                }
                const float shift = std::clamp (tShift + gate * gritDev * shake, -maxShift, maxShift);
                float v = shift != 0.0f ? read (line[k], (float) lat + shift) : x[k];
                if (driving) v += gate * wet * (read (driven[k], (float) (lat - Saturator::kDelay) + shift) - v);
                // PINCH: the square, opposite signs left and right; a high-pass takes its DC away
                const float e = (k == 0 ? pinchK : -pinchK) * softSquare (v);
                h.dc = e - h.dcX + dcCoef * h.dc; h.dcX = e;
                v += gate * h.dc;
                // CRACKLE: a damped 1.5 kHz tick, a little different on each side
                v += gate * h.tick.bp (tick * (1.0f + (k == 0 ? 0.6f : -0.6f) * evPan), tickG, 1.4f);
                // CRUSH
                const float now = v;
                float step = h.held;
                if (take)
                {
                    const float next = quantise (holdInc > 0.999 ? now : now + (h.last - now) * edge, levels, flat) * flatNorm;
                    step = h.held + (next - h.held) * edge;
                    h.held = next;
                }
                h.last = now;
                v += gate * crush * (step - v);

                // the last stage presses the dirt and the signal together
                if (driving)
                {
                    const float pressed = pressNorm * std::tanh (press * v);
                    outPk = std::max (outPk, std::abs (pressed));
                    v += gate * wet * (punch * pressed - v);
                }

                const float d = mix * (v - x[k]);
                // what the panel calls dirt: what is left when the input, at its best-fitting level, is taken out. The saturation's 12 Hz DC filter
                // turns the phase of the lows, which nobody hears as dirt: so the input's own share of that filter is fitted and taken out too
                if (k == 0)
                {
                    const float y = x[0] + d;
                    const double p = x[0]; lowHp = p - lowX + lowCoef * lowHp; lowX = p;
                    const double q = p - lowHp, c0 = fitCoef, c1 = 1.0 - fitCoef;
                    fitXX = c0 * fitXX + c1 * p * p; fitXY = c0 * fitXY + c1 * p * y;
                    fitQQ = c0 * fitQQ + c1 * q * q; fitXQ = c0 * fitXQ + c1 * p * q; fitQY = c0 * fitQY + c1 * q * y;
                    double ga = fitXX > 1.0e-10 ? fitXY / fitXX : 1.0, gb = 0.0;
                    const double det = fitXX * fitQQ - fitXQ * fitXQ;
                    if (fitXX > 1.0e-10 && fitQQ > 1.0e-9 * fitXX && det > 1.0e-4 * fitXX * fitQQ) { ga = (fitXY * fitQQ - fitQY * fitXQ) / det; gb = (fitQY * fitXX - fitXY * fitXQ) / det; }
                    const float left = (float) (y - ga * p - gb * q);
                    dirtSq += (double) left * left;
                    if (dirtOut != nullptr) dirtOut[i] = left;
                    if (cleanOut != nullptr) cleanOut[i] = y - left;   // what is still the input in the output (the panel's snow is dirt against this)
                }
                (k == 0 ? outL : outR)[i] = (x[k] + d) * out;
            }
            wp = (wp + 1) & mask;
            lastGate = gate;
        }
        lastPpq = ownPpq;
        lastDirt = n > 0 ? (float) std::sqrt (dirtSq / n) : 0.0f;
        lastIn = inPk;
    }

    float gate() const noexcept { return lastGate; }
    double position() const noexcept { return lastPpq; }
    float dirtRms() const noexcept { return lastDirt; }
    float inputPeak() const noexcept { return lastIn; }

private:
    static constexpr double kPi = 3.14159265358979;
    struct Chan
    {
        Svf band, band2, shakeBand, tick;
        float dc = 0, dcX = 0, ms = 1.0e-4f, held = 0, last = 0;
    };

    /** One-sample ticks through the 1.5 kHz band-pass lose level with the sample rate: make it up. */
    float tickGain() const noexcept { return 0.65f / (tickG * 1.4f); }

    /** x^2 up to about full scale, then straight (never runs away on a hot input). */
    static float softSquare (float v) noexcept { const float a = std::abs (v); return a < 1.0f ? a * a : 2.0f * a - 1.0f; }

    /** Mid-tread steps on a companded scale: v^(1/1.6) is rounded, so quiet sounds keep finer steps;
        back = 1.6 undoes the scale, less leaves the steps flattened. Silence stays silent. */
    static float quantise (float v, float levels, float back) noexcept
    {
        if (v == 0.0f) return 0.0f;
        const float m = std::pow (std::abs (v), 0.625f);
        return std::copysign (std::pow (std::round (m * levels) / levels, back), v);
    }

    float follow (float e, float a) const noexcept { return a + (e - a) * (a > e ? punchAtt : punchRel); }

    /** Hermite read d samples back from the newest one (exact at whole samples). */
    float read (const std::vector<float>& L, float d) const noexcept
    {
        const double pos = (double) wp - (double) d;       // double: a float loses the smallest shifts at the far end of the buffer
        const double fl = std::floor (pos);
        const float t = (float) (pos - fl);
        const int i = (int) fl;
        const float xm1 = L[(size_t) ((i - 1) & mask)], x0 = L[(size_t) (i & mask)], x1 = L[(size_t) ((i + 1) & mask)], x2 = L[(size_t) ((i + 2) & mask)];
        const float c1 = 0.5f * (x1 - xm1), c2 = xm1 - 2.5f * x0 + 2.0f * x1 - 0.5f * x2, c3 = 0.5f * (x2 - xm1) + 1.5f * (x0 - x1);
        return ((c3 * t + c2) * t + c1) * t + x0;
    }

    double fs = 48000.0;
    int lat = 96;
    float maxShift = 93.0f;
    std::vector<float> line[2], driven[2];
    Saturator sat[2];
    Saturator::Shape shape;
    Glide gOut, gMix, gWet, gPress, gPressNorm, gPush, gTrace, gTone, gPinch, gFreq, gGrit, gCrush, gJog;
    int gritMode = kNoise, lastRate = 2;
    float lastShape = 0.3f, lastSwing = 0.0f, lastGenv = 1.0f, gateLag = 0.0f;
    bool shaped = false;
    float slide = 1.0f;
    static constexpr float kPressRef = 0.35f;
    static constexpr float kPunch = 0.45f;
    float punchIn = 0, punchOut = 0, outPk = 0, punchAtt = 0, punchRel = 0;
    double fitXY = 0, fitXX = 0, fitQQ = 0, fitXQ = 0, fitQY = 0, lowHp = 0, lowX = 0, fitCoef = 0, lowCoef = 0;
    int mask = 0, wp = 0;
    float dcCoef = 0, tickG = 0, envAtt = 0, envRel = 0, msCoef = 0;
    Chan ch[2];
    Rng rc, rl, rr, rk;
    float env = 0.0f;
    double sinePhase = 0.0, holdPhase = 1.0, holdStep = 1.0, ownPpq = 0.0, lastPpq = 0.0;
    float lastGate = 1.0f, lastDirt = 0.0f, lastIn = 0.0f;
};
}
