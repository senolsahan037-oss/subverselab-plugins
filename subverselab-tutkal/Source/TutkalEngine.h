// TUTKAL engine: a drum and mix-bus compressor. Plain C++, no JUCE, so the prototype tool,
// the measurements and the plugin all run this one file.
//
// Feed-forward in the log domain: level -> static curve -> gain reduction -> attack/release
// on the gain reduction -> gain. Nothing is fed back from the output, so a transient cannot
// make the gain reduction overshoot. See SPEC.md.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>
#ifndef M_PI   // MSVC does not define it without _USE_MATH_DEFINES (Windows CI build, 2026-10-05)
#define M_PI 3.14159265358979323846
#endif

namespace tutkal
{
enum Voicing : int { kCore = 0, kGlue = 1, kLa = 2, kPump = 3 };

struct Params
{
    float thresholdDb = -18.0f;   // -40 .. 0
    float ratio       = 4.0f;     // 1.5 .. 20
    float attackMs    = 10.0f;    // 0.1 .. 30, time to 63 %
    float releaseMs   = 300.0f;   // 100 .. 1200, time to 63 %
    bool  autoRelease = false;    // two-path release with memory
    float makeupDb    = 0.0f;     // 0 .. 20
    float mix         = 1.0f;     // 0 .. 1
    float scHpfHz     = -1.0f;    // below 20: off (AUTO = off in every voicing, owner 2026-10-12: "no filter unless I turn it on"); 20 .. 300: that cutoff
    bool  ext         = false;    // the detector hears only the sidechain
    float drive       = 0.0f;     // 0 .. 1, output transformer
    bool  in          = true;     // false: bypass (the input, delayed by the latency)

    // VOICING (SPEC.md, CHARACTER). kCore is the plain measured engine (M1-M18); the shell defaults to kGlue.
    int   voicing       = kGlue;
    // LA: PEAK REDUCTION replaces THRESHOLD, GAIN is makeupDb, COMP/LIMIT is `limit`. RATIO/ATTACK/RELEASE/AUTO/SC are ignored.
    float peakReduction = 0.5f;   // 0 .. 1  (threshold -45 dB * value)
    bool  limit         = false;  // false COMPRESS (~3:1), true LIMIT (~12:1)
    // PUMP: THRESHOLD and EXT as usual, RATIO limited to 10 .. 20, ATTACK to <= 1 ms, RELEASE replaced by the note below.
    float bpm           = 120.0f; // host tempo
    float pumpNote      = 0.125f; // recovery length as a fraction of a whole note: 1/16 .. 1/2
    int   pumpShape     = 0;      // 0 exp, 1 linear, 2 swell
    float depthDb       = 12.0f;  // 0 .. 24, the duck never goes deeper than this

    // 1.1.0. gen 1 is the sound of 1.0.3 bit for bit (projects saved by it keep it); gen 2 is the new GLUE. LA, PUMP and CORE are the same in both.
    int    gen          = 1;
    bool   autoGain     = false;  // the compressed signal is brought back to the loudness of the input; MAKEUP is added on top
    bool   pumpClock    = false;  // PUMP: the host's beat is the kick, no sidechain needed
    double beat         = -1.0;   // song position in quarter notes at the first sample of the block; < 0: the host is not playing
    // TOLERANCE (owner 27 Dec 2026: an analog unit's parts are never matched; not a knob, the engine's own behaviour). Each instance draws
    // a seed once and keeps it in the project, so a project sounds the same on every bounce. The left and right halves of the unit differ
    // a little and stay so: gain reduction, the core's push and its colour, one side up and the other down by the same share, so the
    // loudness does not move. 0 = matched parts (the sound of 1.0.3 and of projects saved before this).
    uint32_t tolSeed    = 0;
};

// The part spread of a seed: one share per stage, +- 0.5 .. 1 of the stage's range, left gets +, right gets -.
// Gain reduction: +-2.5 % a side up to 10 dB of it (0.5 dB between left and right at most); DRIVE +-5 %; colour +-10 %.
struct Tolerance
{
    float gr = 0.0f, drive = 0.0f, colour = 0.0f;
    static constexpr float kGr = 0.025f, kGrCapDb = 10.0f, kDrive = 0.05f, kColour = 0.10f;
    static Tolerance of (uint32_t seed) noexcept
    {
        Tolerance t;
        if (seed == 0) return t;
        uint32_t z = seed;
        auto next = [&z]() noexcept { z += 0x9e3779b9u; uint32_t v = z; v = (v ^ (v >> 16)) * 0x85ebca6bu; v = (v ^ (v >> 13)) * 0xc2b2ae35u; return v ^ (v >> 16); };
        auto share = [&]() noexcept { const uint32_t v = next(); const float m = 0.5f + 0.5f * (float) (v >> 8) / 16777215.0f; return (v & 1u) ? m : -m; };
        t.gr = kGr * share(); t.drive = kDrive * share(); t.colour = kColour * share();
        return t;
    }
};

constexpr int   kLatency  = 63;       // samples, at every sample rate
constexpr float kMaxGrDb  = 60.0f;    // a ceiling for the envelope states

// Voicing constants. Every number here is placed by a measurement in tools/measure.py (G*, L*, P*).
constexpr float kGlueRmsMs = 5.0f, kGlueSlowRmsMs = 100.0f;                      // GLUE detector: two mean-square windows
constexpr float kGlueWPeak = 0.05f, kGlueWRms = 0.10f;                              // ... blended with the peak; the rest (0.85) is the 100 ms mean square
constexpr float kGlueCapDb = 1.5f;                                                  // the fast stage may add at most this much gain reduction over the slow one (AUTO, and a manual release >= 1.2 s)
// GLUE v4, punch via the release knob (manual release only; AUTO and a release >= kGlueRelLong are the v3 numbers above, bit-exact). Both the
// fast-stage cap and the detector weights move with the knob, log-time between the points.
constexpr float kGlueRelShort = 0.1f, kGlueRelMid = 0.3f, kGlueRelLong = 1.2f;      // release knob points (s)
constexpr float kGlueCapShortDb = 9.0f, kGlueCapMidDb = 4.0f;                        // cap at 0.1 s (and below) / 0.3 s; 1.5 dB (kGlueCapDb) at 1.2 s and above
constexpr float kGlueSlowScaleShort = 0.50f;                                        // share of the slow stage that still counts at release <= 0.1 s (1 at >= 1.2 s). Not in the first design: the slow stage (release >= 1.6 s) followed the programme's mean GR and was a floor under every hit, p10 of the GR stayed at 3.7 dB on DED2
constexpr float kGlueWPeakShort = 0.85f, kGlueWRmsShort = 0.12f;                    // detector weights at release <= 0.1 s: peak 0.85, 5 ms mean square 0.12, 100 ms mean square the rest (0.03). The first design (0.30 / 0.45 / 0.25) gave an attack knob 3 vs 30 ms difference of only 1.0-1.4 dB on the hits (G10 wants >= 2)
constexpr float kGlueAutoFastS = 0.4f, kGlueSlowAttackS = 0.8f, kGlueSlowReleaseS = 1.6f, kGlueSlowReleaseK = 4.0f;   // stage times (tau, s)
constexpr float kGlueDetDb = 0.0f;                                                  // GLUE detector level offset (0 since 2026-10-12, was 11 dB with the old 200 Hz AUTO HPF; G8). Old note: the RMS-weighted, SC-HPF'd level reads ~11 dB under a peak bus compressor's; with it THRESHOLD/RATIO give the GR of a classic bus comp at the same settings (owner 2026-10-04: "Glue at -18 compresses, TUTKAL barely does")
// GLUE keyed (EXT on), 1.0.2: the detector is the key's peak with no level offset and no slow stage, i.e. a peak compressor on the key
// with the attack / release knobs (AUTO: kGlueAutoFastS). Owner 2026-10-12: kick keyed into GLUE gave ~1 dB on a -2 dBFS kick at -18;
// the 200 Hz AUTO HPF took 99 % of the kick and the 100 ms mean square held the GR flat between hits (no duck, no release).
// ATTACK authority at 0.1 ms (none at kGlueAttRefMs and above, log-time between). Scanned 2026-10-12 on the drum bus (-18, 4:1, 0.3 s):
// attack 0.1 -> 30 ms moves the GR on the first 2.5 ms of each hit by -3.45 dB (plain peak comp -4.2; before -1.77); median GR 2.63 dB unchanged.
constexpr float kGlueAttRefMs = 10.0f, kGlueAttCapDb = 12.0f, kGlueAttPeak = 1.0f, kGlueAttSlow = 0.5f;
constexpr float kGlueC2 = 0.0034f, kGlueC3 = 0.0072f;                                 // GLUE colour per 4 dB of gain reduction
// GLUE 2. The attack and release times are those of a classic bus compressor's circuit (fitted to measured renders, STATUS.md); what it does with
// them is TUTKAL's own. Two reservoirs: a hit fills the first; as it empties, a part SETS into the second instead of being let go. So the longer a
// groove runs the more of the hold is standing and the less is made again on every hit, the total staying where THRESHOLD and RATIO put it.
// When the music stops the second one lets go too, in a third of a second. The colour follows the part that has set.
constexpr float kG2AttMs[6]   { 0.1f, 0.3f, 1.0f, 3.0f, 10.0f, 30.0f }, kG2AttTau[6] { 0.42f, 0.72f, 1.35f, 3.4f, 8.7f, 23.7f };   // ms, at 4:1
constexpr float kG2RelS[4]    { 0.1f, 0.2f, 0.6f, 1.2f },               kG2RelTau[4] { 0.0824f, 0.1196f, 0.2255f, 0.4137f };         // s
constexpr float kG2AutoFastS = 0.06f, kG2HoldS = 3.5f;   // AUTO: the hit, the part that has set
constexpr float kG2Set = 0.5f, kG2SetS = 0.35f;         // share of a leaving hit that sets; how fast a held squeeze sets
constexpr float kG2SetShort = 0.25f;                     // of that share at RELEASE 0.1 s (all of it at 1.2 s and in AUTO)
constexpr float kG2GoneS = 0.7f, kG2LetGoS = 0.33f;      // nothing over the threshold for this long: the music stopped
constexpr float kAgTauS = 1.5f, kAgMaxDb = 18.0f;                                                   // AUTO GAIN: averaging time, range
constexpr float kLaRmsMs = 6.0f, kLaAttackMs = 12.0f, kLaFastMs = 55.0f;         // LA detector, slowest attack, fast release stage (tau)
constexpr float kLaChargeS = 0.25f, kLaMemS = 3.0f, kLaForgetS = 30.0f;          // slow stage fills, press memory fills, press memory fades
constexpr float kLaSlowMinS = 1.0f, kLaSlowSpanS = 11.0f;                        // slow stage tau = min + span * memory
constexpr float kLaPeakRedDb = 45.0f, kLaCompRatio = 3.0f, kLaLimitRatio = 12.0f, kLaCompKnee = 18.0f, kLaLimitKnee = 10.0f;
constexpr float kLaC2 = 0.011f, kLaC3 = 0.0024f;                                     // LA colour per 6 dB of gain reduction
constexpr float kColourFloor = 0.02f, kColourEnvMs = 60.0f;                      // colour reference: recent peak, never below -34 dBFS
constexpr float kPumpKeyHz = 150.0f, kPumpKeyGain = 2.82f;                                                 // PUMP: the key is read below this (the kick)
constexpr float kPumpDecayMs = 2.0f, kPumpHoldMs = 15.0f, kPumpAttackMs = 0.7f;   // PUMP detector, attack ceiling                        // PUMP detector

/** Knee width for a ratio: wide at gentle ratios, tight at steep ones. */
inline float kneeFor (float ratio) noexcept
{
    return std::clamp (10.0f * std::pow (2.0f / ratio, 0.7f), 1.5f, 12.0f);
}

/** Gain reduction in dB for a level `over` dB above the threshold. */
inline float staticGr (float over, float ratio, float knee) noexcept
{
    const float slope = 1.0f - 1.0f / ratio;
    if (2.0f * over < -knee) return 0.0f;
    if (2.0f * over <= knee) { const float t = over + 0.5f * knee; return slope * t * t / (2.0f * knee); }
    return slope * over;
}

/** Linear-phase FIR used by the 4x oversampler: a Kaiser-windowed half-band low-pass. */
class HalfBand
{
public:
    void design (int taps, double beta, double gain)
    {
        h.assign ((size_t) taps, 0.0f);
        const int mid = (taps - 1) / 2;
        auto bessel = [] (double x) { double s = 1.0, t = 1.0; for (int k = 1; k < 40; ++k) { t *= (x / (2.0 * k)) * (x / (2.0 * k)); s += t; } return s; };
        double sum = 0.0;
        std::vector<double> d ((size_t) taps);
        for (int n = 0; n < taps; ++n)
        {
            const double m = n - mid;
            const double sinc = m == 0 ? 0.5 : std::sin (0.5 * M_PI * m) / (M_PI * m);
            const double r = (double) m / mid;
            d[(size_t) n] = sinc * bessel (beta * std::sqrt (std::max (0.0, 1.0 - r * r))) / bessel (beta);
            sum += d[(size_t) n];
        }
        for (int n = 0; n < taps; ++n) h[(size_t) n] = (float) (d[(size_t) n] / sum * gain);
        z.assign ((size_t) taps, 0.0f);
        pos = 0;
    }
    void reset() noexcept { std::fill (z.begin(), z.end(), 0.0f); pos = 0; }
    inline void push (float x) noexcept { z[(size_t) pos] = x; if (++pos == (int) z.size()) pos = 0; }
    inline float out() const noexcept
    {
        // z[pos] is the oldest sample.
        const int n = (int) z.size();
        float acc = 0.0f;
        int k = pos;
        for (int i = 0; i < n; ++i) { acc += h[(size_t) (n - 1 - i)] * z[(size_t) k]; if (++k == n) k = 0; }
        return acc;
    }

private:
    std::vector<float> h, z;
    int pos = 0;
};

/** One channel of the output stage: low shelf -> 4x oversampled tanh -> inverse shelf.
    Its latency is kLatency samples whatever the sample rate. */
class DriveStage
{
public:
    void prepare (double fs)
    {
        // Counted in samples at 4x: stage A (1x <-> 2x, 115 taps) delays 114 going up and 114 coming
        // down; stage B (2x <-> 4x, 23 taps) 11 and 11. Each decimator hands over its newest output,
        // which is one sample early at its own rate (1 and 2 at 4x). 114 + 11 + 11 - 1 + 114 - 2 = 247;
        // five more at 4x make 252 = 63 samples at 1x.
        upA.design (115, 9.0, 2.0); downA.design (115, 9.0, 1.0);
        upB.design (23, 9.0, 2.0);  downB.design (23, 9.0, 1.0);
        shelfA = 1.0f - (float) std::exp (-2.0 * M_PI * 150.0 / fs);
        meanA  = 1.0f - (float) std::exp (-2.0 * M_PI * 8.0 / (4.0 * fs));
        reset();
    }
    void reset() noexcept
    {
        upA.reset(); downA.reset(); upB.reset(); downB.reset();
        pre = post = eMean = 0.0f;
        std::fill (std::begin (pad), std::end (pad), 0.0f);
        std::fill (std::begin (preLine), std::end (preLine), 0.0f);
        prePos = 0;
    }

    /** k: drive (0 = linear). c2, c3: the voicing colour, a 2nd and a 3rd order term (0 = none), shaped on the
        signal normalised by `ref` (its recent peak), so the harmonics are a fixed share of the signal at any level.
        Always run, so the path is warm when DRIVE leaves zero. */
    inline float process (float x, float k, float c2 = 0.0f, float c3 = 0.0f, float ref = 1.0f, float norm = 1.0f) noexcept
    {
        // Transformer cores saturate on flux, which grows as the frequency falls: lift the lows
        // into the nonlinearity and take the same lift out after it.
        pre += shelfA * (x - pre);
        if (std::abs (pre) < 1.0e-20f) pre = 0.0f;            // silence in must become exact silence out
        const float u = x + shelfE * pre;
        const float preDelayed = preLine[prePos];            // `pre`, kLatency samples ago: lines up with the oversampled output
        preLine[prePos] = pre;
        if (++prePos == kLatency) prePos = 0;
        const bool colour = c2 != 0.0f || c3 != 0.0f;

        float y = 0.0f;
        for (int a = 0; a < 2; ++a)                 // 1x -> 2x
        {
            upA.push (a == 0 ? u : 0.0f);
            const float a2 = upA.out();
            for (int b = 0; b < 2; ++b)             // 2x -> 4x
            {
                upB.push (b == 0 ? a2 : 0.0f);
                const float v = upB.out();
                float s = k > 1.0e-4f ? (norm == 1.0f ? std::tanh (k * v) / k : norm * std::tanh (k * v / norm) / k) : v;   // norm < 1: DRIVE's top half, the core read against the recent peak
                if (colour)
                {
                    // The colour is taken from the signal without the low lift, so it does not run away on bass.
                    const float q = std::clamp ((v - shelfE * preDelayed) / ref, -2.0f, 2.0f);
                    const float e = ref * c2 * q * q;
                    eMean += meanA * (e - eMean);            // the square has a DC part; only its 2nd harmonic stays
                    if (std::abs (eMean) < 1.0e-20f) eMean = 0.0f;
                    s += (e - eMean) + ref * c3 * q * q * q;
                }
                else
                {
                    eMean += meanA * (0.0f - eMean);
                    if (std::abs (eMean) < 1.0e-20f) eMean = 0.0f;
                }
                downB.push (pad[kPad - 1]);
                for (int i = kPad - 1; i > 0; --i) pad[i] = pad[i - 1];
                pad[0] = s;
            }
            downA.push (downB.out());               // 4x -> 2x, every second sample
        }
        y = downA.out();                            // 2x -> 1x

        // Exact inverse of the shelf, with no delay: y = w + e lp(w)  =>  w.
        const float w = (y - shelfE * (1.0f - shelfA) * post) / (1.0f + shelfE * shelfA);
        post += shelfA * (w - post);
        if (std::abs (post) < 1.0e-20f) post = 0.0f;
        return w;
    }

private:
    static constexpr float shelfE = 2.0f;           // lows enter the core 3x (+9.5 dB) hotter
    HalfBand upA, downA, upB, downB;
    static constexpr int kPad = 5;
    float shelfA = 0.0f, meanA = 0.0f, pre = 0.0f, post = 0.0f, eMean = 0.0f, pad[kPad] {};
    float preLine[kLatency] {};
    int prePos = 0;
};

class Engine
{
public:
    void prepare (double sampleRate)
    {
        fs = sampleRate > 0.0 ? sampleRate : 48000.0;
        for (auto& d : drive) d.prepare (fs);
        smooth = 1.0f - (float) std::exp (-1.0 / (0.020 * fs));
        fade   = 1.0f - (float) std::exp (-1.0 / (0.005 * fs));
        aAutoFast   = (float) std::exp (-1.0 / (0.090 * fs));
        aAutoCharge = (float) std::exp (-1.0 / (0.800 * fs));
        aAutoSlow   = (float) std::exp (-1.0 / (1.600 * fs));
        cMsGlue  = 1.0f - (float) std::exp (-1.0 / (kGlueRmsMs * 0.001 * fs));
        cMsLa    = 1.0f - (float) std::exp (-1.0 / (kLaRmsMs * 0.001 * fs));
        cMsGlueSlow = 1.0f - (float) std::exp (-1.0 / (kGlueSlowRmsMs * 0.001 * fs));
        cMsGlueMid  = 1.0f - (float) std::exp (-1.0 / (0.040 * fs));
        aGluePkEnv  = (float) std::exp (-1.0 / (0.100 * fs));
        cGlueSteady = 1.0f - (float) std::exp (-1.0 / (0.005 * fs));
        aGlueSlowA = (float) std::exp (-1.0 / (kGlueSlowAttackS * fs));
        aGlueFastAuto = (float) std::exp (-1.0 / (kGlueAutoFastS * fs));
        // (AUTO <-> manual glides with the other controls, so the punch weights and the cap never jump)
        aGlueSlowAuto = (float) std::exp (-1.0 / (kGlueSlowReleaseS * fs));
        aLaFast  = (float) std::exp (-1.0 / (kLaFastMs * 0.001 * fs));
        cLaCharge = 1.0f - (float) std::exp (-1.0 / (kLaChargeS * fs));
        cLaMem   = 1.0f - (float) std::exp (-1.0 / (kLaMemS * fs));
        cLaMemDown = 1.0f - (float) std::exp (-1.0 / (kLaForgetS * fs));
        aPumpDec = (float) std::exp (-1.0 / (kPumpDecayMs * 0.001 * fs));
        pumpHoldN = (int) (kPumpHoldMs * 0.001 * fs);
        aEnvC = (float) std::exp (-1.0 / (kColourEnvMs * 0.001 * fs));
        cDriveLvl = (float) (1.0 - std::exp (-1.0 / (0.3 * fs)));
        cMsPump = (float) (1.0 - std::exp (-1.0 / (0.03 * fs)));
        cPumpKey = (float) (1.0 - std::exp (-2.0 * M_PI * kPumpKeyHz / fs));
        aEnvD = (float) std::exp (-1.0 / (1.0 * fs));
        agHp = 1.0f - (float) std::exp (-2.0 * M_PI * 90.0 / fs);
        reset();
    }

    void reset() noexcept
    {
        g2V = g2W = agDb = agIn = agOut = 0.0f; agN = 0; agLpIn[0] = agLpIn[1] = agLpOut[0] = agLpOut[1] = 0.0f; lastBeat = -1;
        for (auto& d : drive) d.reset();
        for (auto& l : dryLine) std::fill (std::begin (l), std::end (l), 0.0f);
        for (auto& l : wetLine) std::fill (std::begin (l), std::end (l), 0.0f);
        linePos = 0;
        for (auto& s : hp) s = {};
        y1 = yFast = ySlow = yL = 0.0f;
        msGlue = msGlueSlow = msGlueMid = gPkEnv = gSteadyS = msLa = laFast = laSlow = laMem = 0.0f; gFast = gSlow = 0.0f;
        pkEnv = pumpY = pumpY0 = pumpP = 0.0f; pumpHold = 0; envC[0] = envC[1] = 0.0f; dEA = dEB = 0.0f; envD[0] = envD[1] = 0.0f; msPump = 0.0f; pumpArmed = true; pumpSince = 0; kLp1[0] = kLp1[1] = kLp2[0] = kLp2[1] = 0.0f;
        voicingPrev = -1;
        first = true;
        count = 0;
        grDb = inPeak = outPeak = 0.0f;
    }

    static constexpr int latency() noexcept { return kLatency; }

    /** In place. `io` holds 1 or 2 channels; `key` (may be null) holds 0, 1 or 2 channels of
        sidechain. `grOut` (may be null) receives the gain reduction in dB for every sample. */
    void process (float* const* io, int numChannels, const float* const* key, int keyChannels,
                  int numSamples, const Params& p, float* grOut = nullptr) noexcept
    {
        numChannels = std::clamp (numChannels, 1, 2);
        if (key == nullptr) keyChannels = 0;
        keyChannels = std::clamp (keyChannels, 0, 2);

        const float tThr   = std::clamp (p.thresholdDb, -60.0f, 0.0f);
        const float tRatio = std::clamp (p.ratio, 1.0f, 100.0f);
        const float tMake  = std::clamp (p.makeupDb, -24.0f, 24.0f);
        const float tMix   = std::clamp (p.mix, 0.0f, 1.0f);
        const float tDrive = std::clamp (p.drive, 0.0f, 1.0f);
        const float tIn    = p.in ? 1.0f : 0.0f;
        const float tAtt   = std::clamp (p.attackMs, 0.02f, 200.0f);
        const float tRel   = std::clamp (p.releaseMs, 20.0f, 5000.0f);
        const float hpfReq = std::max (p.scHpfHz, 0.0f);
        const float tExt   = p.ext ? 1.0f : 0.0f;
        const float tHpf   = hpfReq < 20.0f ? 0.0f : std::min (hpfReq, 1000.0f);
        const float tPr    = std::clamp (p.peakReduction, 0.0f, 1.0f);
        const float tAuto  = p.autoRelease ? 1.0f : 0.0f;
        const float tDepth = std::clamp (p.depthDb, 0.0f, 48.0f);
        rBpm = std::clamp (p.bpm, 20.0f, 300.0f); rNote = std::clamp (p.pumpNote, 0.01f, 2.0f);
        pumpShape = std::clamp (p.pumpShape, 0, 2);

        if (first)
        {
            sThr = tThr; sRatio = tRatio; sMake = tMake; sMix = tMix; sDrive = tDrive; sIn = tIn;
            sAtt = tAtt; sRel = tRel; sHpf = tHpf; sPr = tPr; sDepth = tDepth; sAuto = tAuto; sRelP = tRel; sExt = tExt;
            first = false;
            refresh();
        }

        float peakIn = 0.0f, peakOut = 0.0f, peakKey = 0.0f;
        for (int i = 0; i < numSamples; ++i)
        {
            // Controls glide; everything is keyed to the sample count, never to the block, so
            // any block size renders the same bits.
            sThr   += smooth * (tThr - sThr);
            sRatio += smooth * (tRatio - sRatio);
            sMake  += smooth * (tMake - sMake);
            sMix   += smooth * (tMix - sMix);
            sDrive += smooth * (tDrive - sDrive);
            sIn    += fade * (tIn - sIn);
            sAtt   += smooth * (tAtt - sAtt);
            sRel   += smooth * (tRel - sRel);
            sHpf   += smooth * (tHpf - sHpf);
            sPr    += smooth * (tPr - sPr);
            sDepth += smooth * (tDepth - sDepth);
            sAuto  += smooth * (tAuto - sAuto);
            if (std::abs (tAuto - sAuto) < 1.0e-4f) sAuto = tAuto;   // lands exactly: AUTO is then the v3 numbers bit for bit
            sExt   += smooth * (tExt - sExt);
            if (std::abs (tExt - sExt) < 1.0e-4f) sExt = tExt;       // lands exactly: EXT off is the unkeyed GLUE bit for bit
            sRelP  += smooth * (tRel - sRelP);                          // the release the punch weights follow: its own glide, snapped, so the weights are the same bits however the knob got there
            if (std::abs (tRel - sRelP) < 1.0e-4f * tRel) sRelP = tRel;
            if ((count++ & 15) == 0)
                refresh();

            float x[2];
            for (int c = 0; c < numChannels; ++c)
            {
                const float v = io[c][i];
                x[c] = std::isfinite (v) ? std::clamp (v, -100.0f, 100.0f) : 0.0f;   // a host may send anything
                peakIn = std::max (peakIn, std::abs (x[c]));
            }
            if (numChannels == 1) x[1] = x[0];

            // Detector: the programme, or with EXT only the sidechain (nothing routed: silence).
            float d[2] { x[0], x[1] };
            if (p.ext)
            {
                d[0] = keyChannels > 0 ? sane (key[0][i]) : 0.0f;
                d[1] = keyChannels > 1 ? sane (key[1][i]) : d[0];
            }
            if (hpOn)
                for (int c = 0; c < 2; ++c)
                    d[c] = hp[c].tick (d[c], hpB0, hpB1, hpB2, hpA1, hpA2);
            const float pk = std::max (std::abs (d[0]), std::abs (d[1]));
            // PUMP hears the kick: the key through two poles at kPumpKeyHz (runs always, so a switch to PUMP finds it warm).
            for (int c = 0; c < 2; ++c) { kLp1[c] += cPumpKey * (d[c] - kLp1[c]); kLp2[c] += cPumpKey * (kLp1[c] - kLp2[c]); if (std::abs (kLp2[c]) < 1.0e-20f) kLp1[c] = kLp2[c] = 0.0f; }
            const float pkK = kPumpKeyGain * std::max (std::abs (kLp2[0]), std::abs (kLp2[1]));   // +9 dB: a kick's lows read about as high as its full peak, so THRESHOLD keeps its scale
            peakKey = std::max (peakKey, pk);

            // A voicing change hands the gain reduction over, so the gain does not jump.
            if (p.voicing != voicingPrev)
            {
                y1 = yFast = ySlow = laFast = laSlow = pumpY = pumpY0 = gFast = gSlow = g2V = yL; g2W = 0.0f;
                pumpP = 0.0f; laMem = 0.0f; voicingPrev = p.voicing;
            }
            const int voicing = std::clamp (p.voicing, 0, 3);

            // Mean-square trackers run always, so a voicing switch finds them warm.
            msGlue += cMsGlue * (pk * pk - msGlue);
            msLa   += cMsLa   * (pk * pk - msLa);
            msGlueSlow += cMsGlueSlow * (pk * pk - msGlueSlow);
            msGlueMid += cMsGlueMid * (pk * pk - msGlueMid);
            if (msGlueMid < 1.0e-30f) msGlueMid = 0.0f;
            if (msGlue < 1.0e-30f) msGlue = 0.0f;
            if (msGlueSlow < 1.0e-30f) msGlueSlow = 0.0f;
            if (msLa   < 1.0e-30f) msLa   = 0.0f;

            float c2 = 0.0f, c3 = 0.0f;       // voicing colour for this sample

            if (voicing == kLa)
            {
                // Opto cell. PEAK REDUCTION sets how hard the cell is driven; ratio is fixed by COMP/LIMIT, the knee is very soft.
                const float lvl = std::sqrt (2.0f * msLa);
                const float lvlDb = 20.0f * std::log10 (std::max (lvl, 1.0e-7f));
                const float ratio = p.limit ? kLaLimitRatio : kLaCompRatio;
                const float kn = p.limit ? kLaLimitKnee : kLaCompKnee;
                const float target = std::min (staticGr (lvlDb + kLaPeakRedDb * sPr, ratio, kn), kMaxGrDb);

                // Two-stage release with memory: a fast stage (about 60 ms to half) and a slow stage that
                // fills while the cell is pressed and then lets go with a time constant of 1 .. 12 s by how long and how hard.
                laFast = std::max (target, aLaFast * laFast + (1.0f - aLaFast) * target);
                const float half = 0.5f * target;
                if (half > laSlow) laSlow += cLaCharge * (half - laSlow);
                else               laSlow = half + aLaSlow * (laSlow - half);
                if (target > 0.5f) laMem += cLaMem * std::min (1.0f, target / 6.0f) * (1.0f - laMem);
                else               laMem -= cLaMemDown * laMem;
                y1 = std::max (laFast, laSlow);
                if (y1 < 1.0e-5f && target <= 0.0f) { laFast = laSlow = y1 = 0.0f; }
                // Program-dependent attack: about 12 ms for a gentle push, a few ms for a hard one.
                const float tauA = std::clamp (kLaAttackMs / (1.0f + y1 / 6.0f), 3.0f, kLaAttackMs);
                const float aA = std::exp (-1.0f / (0.001f * tauA * (float) fs));
                yL = aA * yL + (1.0f - aA) * y1;
                yFast = ySlow = y1;
                if (yL < 1.0e-5f && y1 < 1.0e-5f) yL = 0.0f;
                const float g = std::clamp (yL / 6.0f, 0.0f, 3.0f);
                c2 = kLaC2 * g; c3 = kLaC3 * g;
            }
            else if (voicing == kPump)
            {
                // Peak hold keeps a kick's own cycles from re-triggering the recovery; then a fast drop.
                if (pkK >= pkEnv) { pkEnv = pkK; pumpHold = pumpHoldN; }
                else if (pumpHold > 0) --pumpHold;
                else pkEnv *= aPumpDec;
                if (pkEnv < 1.0e-9f) pkEnv = 0.0f;
                const float lvlDb = 20.0f * std::log10 (std::max (pkEnv, 1.0e-7f));
                const float ratio = std::clamp (sRatio, 10.0f, 20.0f);
                float target = std::min (staticGr (lvlDb - sThr, ratio, kneeFor (ratio)), sDepth);
                if (p.pumpClock)
                {
                    // The beat is the kick: every quarter note of the song presses the duck once.
                    target = 0.0f;
                    if (p.beat >= 0.0)
                    {
                        const int64_t b = (int64_t) std::floor (p.beat + (double) i * rBpm / (60.0 * fs) + 1.0e-7);
                        if (b != lastBeat) { lastBeat = b; pumpP = 0.0f; pumpY = pumpY0 = sDepth; }
                    }
                    else lastBeat = -1;
                }

                // A hit in the key (owner 27 Dec 2026, knobs that turn and do nothing): a programme that never goes quiet (a whole kit) used
                // to hold the duck at DEPTH for good, so NOTE, SHAPE and THRESHOLD did nothing. Now each hit presses the duck again, and the duck
                // may stand on the key for one note value at most before it comes back. A key that lets go sooner (a kick) is the 1.1.0 duck.
                if (! p.pumpClock)
                {
                    msPump += cMsPump * (pkK * pkK - msPump);
                    if (msPump < 1.0e-30f) msPump = 0.0f;
                    if (pkK * pkK < 2.0f * msPump) pumpArmed = true;
                    if (pumpArmed && target > 0.0f && pkK * pkK > 8.0f * msPump) { pumpArmed = false; pumpSince = 0; pumpY0 = pumpY = std::max (pumpY, target); pumpP = 0.0f; }
                    // Continuous listening (owner 27 Dec 2026: "ducka bir sürekli dinleme eklersin"): a key that stays over THRESHOLD with no new
                    // hit (a pad, a held bass) presses the duck again as soon as the last one has come back (90 %, one note value), so PUMP
                    // keeps pumping on the note grid; DEPTH, THRESHOLD, NOTE and SHAPE all act on it. A new hit still presses at once.
                    else if (target > 0.0f && pumpP >= 1.0f && (float) pumpSince * pumpStep >= 1.0f) { pumpY0 = pumpY = target; pumpP = 0.0f; pumpSince = (int64_t) 1 << 40; }
                    else if (pumpSince < (int64_t) 1 << 40) ++pumpSince;
                }
                // Recovery on a clock: from the moment the key lets go, the duck falls on the chosen shape and is 90 % gone
                // after exactly one note value.
                const bool held = p.pumpClock || (float) pumpSince * pumpStep < 1.0f;
                if (held && target >= pumpY) { pumpY = target; pumpY0 = target; pumpP = 0.0f; }
                else
                {
                    pumpP += pumpStep;
                    float sh;
                    if (pumpShape == 1)      sh = std::max (0.0f, 1.0f - 0.9f * pumpP);
                    else if (pumpShape == 2) sh = std::max (0.0f, 1.0f - 0.9f * pumpP * pumpP);
                    else                     sh = std::exp (-2.30258509f * pumpP);
                    pumpY = held ? std::max (target, pumpY0 * sh) : pumpY0 * sh;
                    if (pumpY < 1.0e-4f && target <= 0.0f) pumpY = pumpY0 = 0.0f;
                }
                yL = aAttPump * yL + (1.0f - aAttPump) * pumpY;
                y1 = yFast = ySlow = pumpY;
                if (yL < 1.0e-5f && pumpY < 1.0e-5f) yL = 0.0f;
            }
            else if (voicing == kGlue && p.gen >= 2)
            {
                // A held tone is read at its peak, not at every half cycle's fall to zero: there THRESHOLD and RATIO mean exactly what they say.
                gPkEnv = std::max (pk, aGluePkEnv * gPkEnv);
                if (gPkEnv < 1.0e-9f) gPkEnv = 0.0f;
                gSteadyS += cGlueSteady * (std::clamp ((1.995f - gPkEnv * gPkEnv / std::max (2.0f * msGlueSlow, 1.0e-14f)) / (1.995f - 1.259f), 0.0f, 1.0f) - gSteadyS);
                const float level = std::sqrt (pk * pk + gSteadyS * (1.0f - sExt) * (std::max (pk * pk, 2.0f * msGlueMid) - pk * pk));
                const float target = std::min (staticGr (20.0f * std::log10 (std::max (level, 1.0e-7f)) - sThr, sRatio, knee), kMaxGrDb);
                const float need = target - g2V - g2W;
                g2Quiet = target > 0.0f ? 0 : std::min (g2Quiet + 1, 1 << 28);
                const float share = g2Share * (1.0f - sExt);                          // keyed: it ducks and comes back, nothing sets
                if (need > 0.0f)
                {
                    g2V += g2Att * need;
                    const float m = g2SetRate * (1.0f - sExt) * g2V; g2V -= m; g2W += m;
                }
                else
                {
                    const float out = std::min (g2Leak * std::max (0.0f, g2V - sExt * target), -need / (1.0f - share));     // never past the target
                    g2V -= out; g2W += share * out;
                    g2W -= std::min ((g2Quiet > g2GoneN ? g2LetGo : g2LeakHold) * g2W, std::max (0.0f, g2V + g2W - target));
                }
                if (target <= 0.0f && g2V + g2W < 1.0e-4f) g2V = g2W = 0.0f;
                yL = y1 = yFast = ySlow = g2V + g2W;
                const float g = std::clamp ((0.6f * g2V + 1.4f * g2W) / 4.0f, 0.0f, 2.5f);
                c2 = kGlueC2 * g; c3 = kGlueC3 * g;
            }
            else if (voicing == kGlue)
            {
                // Two stages on one detector. The detector is mostly a 100 ms mean square (the programme, not the single hit), with a
                // little 5 ms mean square and peak. The SLOW stage follows the programme (attack 0.8 s, release 1.6 s or 4 x the knob):
                // it is the glue, a gain reduction that does not swing back to zero between hits. The FAST stage (attack knob,
                // release knob, AUTO 0.4 s) may add at most kGlueCapDb over the slow one: the hit's own grab, bounded,
                // so a hit never leaves its own ducked shadow. Both rise and fall toward the target (attack before release).
                // Static rule on sustained signal (2026-10-12, K3: GLUE sat up to 2.3 dB under (level - threshold) x (1 - 1/ratio) at a manual release).
                // gSteady is 1 on a sustained signal (crest of the last 100 ms <= 1 dB) and 0 on hits (crest >= 3 dB); only then do the two corrections
                // below act, so drums keep the punch and the glue exactly as before. (1) The peak weight a short release adds over the AUTO share reads
                // max(peak, 40 ms RMS x sqrt 2): a waveform reads its peak, not each half cycle's fall to zero. AUTO (gWPeak == kGlueWPeak) is the 1.0.1 detector (G11).
                gPkEnv = std::max (pk, aGluePkEnv * gPkEnv);
                if (gPkEnv < 1.0e-9f) gPkEnv = 0.0f;
                // crest^2 = peak^2 / (2 x mean square): 1.259 (1 dB) -> steady 1, 1.995 (3 dB) -> 0; smoothed over 5 ms (G12: no step on control moves; longer lags into the hit, G10).
                const float crest2 = gPkEnv * gPkEnv / std::max (2.0f * msGlueSlow, 1.0e-14f);
                gSteadyS += cGlueSteady * (std::clamp ((1.995f - crest2) / (1.995f - 1.259f), 0.0f, 1.0f) - gSteadyS);
                const float steady = gSteadyS;
                const float pkR = pk * pk + steady * (std::max (pk * pk, 2.0f * msGlueMid) - pk * pk);
                const float level = std::sqrt (kGlueWPeak * pk * pk + (gWPeak - kGlueWPeak) * pkR + gWRms * 2.0f * msGlue + gWSlow * 2.0f * msGlueSlow);
                const float levelDb = 20.0f * std::log10 (std::max (level, 1.0e-7f)) + kGlueDetDb;
                // Keyed (EXT): the glue's level and the key's peak cross-fade with sExt, so the switch glides. At sExt = 1 it is a peak
                // compressor on the key (no offset, no slow floor); the slow stage keeps following so a switch back is warm.
                // At sExt = 0 both blends add an exact zero: the unkeyed GLUE, bit for bit.
                const float detDb = sExt > 0.0f ? levelDb + sExt * (20.0f * std::log10 (std::max (pk, 1.0e-7f)) - levelDb) : levelDb;
                const float target = std::min (staticGr (detDb - sThr, sRatio, knee), kMaxGrDb - gCap);   // slow + cap never passes kMaxGrDb
                const float aFastRel = p.autoRelease ? aGlueFastAuto : aRel;
                const float aSlowRel = p.autoRelease ? aGlueSlowAuto : aGlueSlowKnob;
                gFast += (1.0f - (target > gFast ? aAtt : aFastRel)) * (target - gFast);
                gSlow += (1.0f - (target > gSlow ? aGlueSlowA : aSlowRel)) * (target - gSlow);
                // (2) gSlowK < 1 (punch mode) scales the slow stage down; on a sustained signal the whole of it counts again, so the curve holds.
                const float sl = gSlowK < 1.0f ? gSlowK * gSlow + steady * (1.0f - gSlowK) * std::min (gSlow, gFast) : gSlow;   // gSlowK = 1 (AUTO, release >= 1.2 s): the v3 numbers
                const float ex = std::max (0.0f, gFast - sl);
                // On a steady signal both stages sit on the target, so the static curve holds: THRESHOLD and RATIO mean what they say
                // (owner 2026-10-12: GLUE gave 15.7 dB where (-6 - (-30)) x (1 - 1/4) = 18 dB, because the punch mode scales the slow stage
                // down). min(gFast, gSlow) is the target on a steady tone and falls with the fast stage between hits, so no floor comes back.
                const float glue = sl + gCap * std::tanh (ex / gCap);
                y1 = yFast = ySlow = sExt > 0.0f ? glue + sExt * (gFast - glue) : glue;
                yL = y1;
                if (yL < 1.0e-5f && target <= 0.0f) { yL = y1 = yFast = ySlow = gFast = gSlow = 0.0f; }   // no denormal tails
                const float g = std::clamp (yL / 4.0f, 0.0f, 2.5f);
                c2 = kGlueC2 * g; c3 = kGlueC3 * g;
            }
            else
            {
                // CORE: the plain measured engine (M1-M18).
                const float level = pk;
                const float levelDb = 20.0f * std::log10 (std::max (level, 1.0e-7f));
                const float target = std::min (staticGr (levelDb - sThr, sRatio, knee), kMaxGrDb);

                // Release, then attack, both on the gain reduction (smooth decoupled detector).
                if (p.autoRelease)
                {
                    yFast = std::max (target, aAutoFast * yFast + (1.0f - aAutoFast) * target);
                    const float a = target > ySlow ? aAutoCharge : aAutoSlow;
                    ySlow = a * ySlow + (1.0f - a) * target;
                    y1 = std::max (yFast, ySlow);
                }
                else
                {
                    y1 = std::max (target, aRel * y1 + (1.0f - aRel) * target);
                    yFast = ySlow = y1;       // AUTO takes over from where the knob left off
                }
                yL = aAtt * yL + (1.0f - aAtt) * y1;
                if (yL < 1.0e-5f && y1 < 1.0e-5f) { yL = 0.0f; if (target <= 0.0f) y1 = yFast = ySlow = 0.0f; }   // no denormal tails
            }

            const float gain = yL > 0.0f ? std::exp2 (-yL * kDbToLog2) : 1.0f;
            float make = sMake != 0.0f ? std::exp2 (sMake * kDbToLog2) : 1.0f;
            if (p.autoGain || agDb != 0.0f)
            {
                // Loudness in against loudness compressed, lows weighted down; it waits while nothing plays.
                float eIn = 0.0f, eOut = 0.0f;
                for (int c = 0; c < numChannels; ++c)
                {
                    agLpIn[c] += agHp * (x[c] - agLpIn[c]); agLpOut[c] += agHp * (x[c] * gain - agLpOut[c]);
                    const float a = x[c] - agLpIn[c], b = x[c] * gain - agLpOut[c]; eIn += a * a; eOut += b * b;
                }
                if (eIn > 1.0e-6f)                                                      // -60 dBFS
                {
                    if (agN < (int64_t) (kAgTauS * fs)) ++agN;
                    const float w = 1.0f / (float) std::max<int64_t> (agN, (int64_t) (0.05 * fs));   // the first seconds: a plain average
                    agIn += w * (eIn - agIn); agOut += w * (eOut - agOut);
                }
                const float want = p.autoGain && agOut > 1.0e-9f ? std::clamp (10.0f * std::log10 (agIn / agOut), 0.0f, kAgMaxDb) : 0.0f;
                agDb += smooth * (want - agDb);
                if (! p.autoGain && agDb < 1.0e-3f) { agDb = agIn = agOut = 0.0f; agN = 0; }
                make *= std::exp2 (agDb * kDbToLog2);
            }
            // DRIVE (owner 27 Dec 2026: "boşa dönüyormuş gibi görünen hiç bir iş yapmayan knoblardan her zaman nefret etmişimdir"):
            // 0..50 % is the 1.1.0 core bit for bit; above 50 % the core is read more and more against the recent peak (so it works at any level)
            // and pushed up to kDriveTop, with the level it takes given back.
            const float dTop = sDrive > 0.5f ? std::sqrt ((sDrive - 0.5f) * 2.0f) : 0.0f;   // square root: the first steps past 50 % are already heard
            const float k = sDrive > 1.0e-4f ? (dTop > 0.0f ? kDriveMax * 0.5f + dTop * (kDriveTop - kDriveMax * 0.5f) : sDrive * kDriveMax) : 0.0f;
            const float driveBack = dTop > 0.0f && dEB > 1.0e-12f ? std::pow (std::clamp (std::sqrt (dEA / dEB), 1.0f, 4.0f), dTop) : 1.0f;   // what the core took, given back (0.3 s loudness)
            float dSumA = 0.0f, dSumB = 0.0f;
            const float wetMix = sMix * sIn;
            const bool coloured = c2 != 0.0f || c3 != 0.0f;

            if (p.tolSeed != tolSeedNow) { tolSeedNow = p.tolSeed; tol = Tolerance::of (p.tolSeed); }
            const bool tolOn = numChannels == 2 && p.tolSeed != 0;   // one channel: there is no other half to differ from
            // The two halves press by +-tol.gr of the gain reduction (at most +-0.25 dB a side, so left and right never part by more than 0.5 dB);
            // their power sum is kept, so the loudness does not move with it.
            float tolUp = 1.0f, tolKeep = 1.0f;
            if (tolOn && yL > 0.0f) { tolUp = std::exp2 (-std::min (yL, Tolerance::kGrCapDb) * tol.gr * kDbToLog2); tolKeep = std::sqrt (2.0f / (tolUp * tolUp + 1.0f / (tolUp * tolUp))); }
            for (int c = 0; c < numChannels; ++c)
            {
                const float side = c == 0 ? 1.0f : -1.0f;
                const float gainC = tolOn && yL > 0.0f ? gain * tolKeep * (c == 0 ? tolUp : 1.0f / tolUp) : gain;
                const float kC = tolOn ? k * (1.0f + side * tol.drive) : k;
                const float colC = tolOn ? 1.0f + side * tol.colour : 1.0f;
                const float comp = x[c] * gainC * make;
                envC[c] = std::max (std::abs (comp), aEnvC * envC[c]);
                envD[c] = std::max (std::abs (comp), aEnvD * envD[c]); if (envD[c] < 1.0e-20f) envD[c] = 0.0f;   // DRIVE's reference: the peak of the last second
                if (envC[c] < 1.0e-20f) envC[c] = 0.0f;
                const float driven = dTop > 0.0f ? driveBack * drive[c].process (comp, kC, c2 * colC, c3 * colC, std::max (envC[c], kColourFloor), std::pow (std::max (envD[c], kColourFloor), dTop))
                                                  : drive[c].process (comp, kC, c2 * colC, c3 * colC, std::max (envC[c], kColourFloor));
                float& wd = wetLine[c][linePos];
                const float delayed = wd;                 // comp, kLatency samples ago
                wd = comp;
                float& dd = dryLine[c][linePos];
                const float dry = dd;
                dd = x[c];

                const float wet = (k > 0.0f || coloured) ? driven : delayed;
                if (dTop > 0.0f) { const float raw = driven / driveBack; dSumA += delayed * delayed; dSumB += raw * raw; }
                const float out = wetMix >= 1.0f ? wet : (wetMix <= 0.0f ? dry : dry + wetMix * (wet - dry));
                io[c][i] = out;
                peakOut = std::max (peakOut, std::abs (out));
            }
            if (++linePos == kLatency) linePos = 0;
            if (dTop > 0.0f) { dEA += cDriveLvl * (dSumA - dEA); dEB += cDriveLvl * (dSumB - dEB); if (dEA < 1.0e-20f) dEA = 0.0f; if (dEB < 1.0e-20f) dEB = 0.0f; }
            else dEA = dEB = 0.0f;
            // The meters show what is done to the sound: IN down (bypass) is 0 dB, following the same fade as the sound (owner 26 Dec 2026).
            if (grOut != nullptr) grOut[i] = yL * sIn;
        }
        grDb = yL * sIn;
        inPeak = peakIn;
        outPeak = peakOut;
        keyPeak = peakKey;
    }

    // Meters, as of the last block.
    float gainReductionDb() const noexcept { return grDb; }
    float autoGainDb() const noexcept      { return agDb; }
    float inputPeak() const noexcept       { return inPeak; }
    float outputPeak() const noexcept      { return outPeak; }
    float detectorPeak() const noexcept    { return keyPeak; }     // what the detector heard, after KEY and SC LOW CUT

private:
    static constexpr float kDbToLog2 = 0.16609640474f;   // log2(10) / 20
    static constexpr float kDriveMax = 1.5f;
    static constexpr float kDriveTop = 4.0f;   // DRIVE 100 %: the core's push
    float kLp1[2] {}, kLp2[2] {}, cPumpKey = 0.0f;
    float msPump = 0.0f, cMsPump = 0.0f; bool pumpArmed = true; int64_t pumpSince = 0;   // PUMP: hits in the key
    float dEA = 0.0f, dEB = 0.0f, cDriveLvl = 0.0f, aEnvD = 0.0f, envD[2] {};   // DRIVE top half: loudness before and after the core
    uint32_t tolSeedNow = 0; Tolerance tol;                                      // the part spread of the seed in use

    struct Biquad
    {
        float z1 = 0.0f, z2 = 0.0f;
        inline float tick (float x, float b0, float b1, float b2, float a1, float a2) noexcept
        {
            const float y = b0 * x + z1;
            z1 = b1 * x - a1 * y + z2;
            z2 = b2 * x - a2 * y;
            if (! (std::abs (z1) < 1.0e6f) || std::abs (z1) < 1.0e-20f) z1 = 0.0f;   // NaN, runaway, denormal
            if (! (std::abs (z2) < 1.0e6f) || std::abs (z2) < 1.0e-20f) z2 = 0.0f;
            return y;
        }
    };

    static inline float sane (float v) noexcept { return std::isfinite (v) ? std::clamp (v, -100.0f, 100.0f) : 0.0f; }

    /** Coefficients that follow the smoothed controls; called every 16 samples. */
    void refresh() noexcept
    {
        knee = kneeFor (sRatio);
        aAtt = (float) std::exp (-1.0 / (0.001 * sAtt * fs));
        aRel = (float) std::exp (-1.0 / (0.001 * sRel * fs));
        aGlueSlowKnob = (float) std::exp (-1.0 / (0.001 * std::max ((double) kGlueSlowReleaseS * 1000.0, (double) kGlueSlowReleaseK * sRel) * fs));
        aAttPump = (float) std::exp (-1.0 / (0.001 * std::min (sAtt, kPumpAttackMs) * fs));
        aLaSlow  = (float) std::exp (-1.0 / ((kLaSlowMinS + kLaSlowSpanS * laMem) * fs));
        pumpStep = (float) (1.0 / (std::clamp ((double) rNote * 240.0 / rBpm, 0.02, 8.0) * fs));
        {
            // GLUE v4: with a manual release the knob sets how much the fast stage may move (cap) and how peaky the detector is (weights).
            // u = 1 at a release <= 0.1 s, 0 at >= 1.2 s, in log-time; AUTO (sAuto = 1) gives u = 0 and the v3 cap.
            const float relS = std::max (sRelP * 0.001f, kGlueRelShort);
            const float u = std::clamp (std::log (kGlueRelLong / relS) / std::log (kGlueRelLong / kGlueRelShort), 0.0f, 1.0f);
            float capKnob;
            if (relS >= kGlueRelLong)      capKnob = kGlueCapDb;
            else if (relS >= kGlueRelMid)  capKnob = kGlueCapMidDb + (kGlueCapDb - kGlueCapMidDb) * std::log (relS / kGlueRelMid) / std::log (kGlueRelLong / kGlueRelMid);
            else                           capKnob = kGlueCapShortDb + (kGlueCapMidDb - kGlueCapShortDb) * std::log (relS / kGlueRelShort) / std::log (kGlueRelMid / kGlueRelShort);
            const float man = 1.0f - sAuto, uw = u * man;
            gCap   = kGlueCapDb + (capKnob - kGlueCapDb) * man;
            gWPeak = kGlueWPeak + (kGlueWPeakShort - kGlueWPeak) * uw;
            gWRms  = kGlueWRms  + (kGlueWRmsShort  - kGlueWRms)  * uw;
            gWSlow = 1.0f - gWPeak - gWRms;
            gSlowK = 1.0f + (kGlueSlowScaleShort - 1.0f) * uw;
            // ATTACK authority (2026-10-12, owner: every knob must move the sound like it does on any compressor). ua = 1 at 0.1 ms,
            // 0 at kGlueAttRefMs and above (log-time): a fast attack lets the fast stage grab more over the glue (cap), hears the
            // hit's peak more (weight taken from the 100 ms mean square) and leans less on the slow floor.
            const float ua = std::clamp (std::log (kGlueAttRefMs / std::max (sAtt, 0.1f)) / std::log (kGlueAttRefMs / 0.1f), 0.0f, 1.0f);
            if (ua > 0.0f)
            {
                gCap   += kGlueAttCapDb * ua;
                const float take = kGlueAttPeak * ua * gWSlow;
                gWPeak += take; gWSlow -= take;
                gSlowK *= 1.0f - kGlueAttSlow * ua;
            }
        }
        {
            auto read = [] (const float* x, const float* y, int n, float v)     // between two marks: straight in log-log; beyond them the end holds
            {
                int k = 1; while (k < n - 1 && v > x[k]) ++k;
                const float t = std::clamp (std::log (std::max (v, 1.0e-4f) / x[k - 1]) / std::log (x[k] / x[k - 1]), 0.0f, 1.0f);
                return y[k - 1] * std::pow (y[k] / y[k - 1], t);
            };
            const float man = 1.0f - sAuto, relS = std::clamp (sRelP * 0.001f, 0.1f, 1.2f), longer = std::log (relS / 0.1f) / std::log (12.0f);   // 0 at 0.1 s, 1 at 1.2 s
            const double att = 0.001 * read (kG2AttMs, kG2AttTau, 6, sAtt) * std::clamp (4.0f / std::max (sRatio, 1.0f), 0.4f, 1.6f) * (1.0f - 0.65f * sExt);   // a higher ratio grabs sooner; a key wants it down at once
            const float knob = read (kG2RelS, kG2RelTau, 4, relS), fast = kG2AutoFastS + man * (knob + sExt * (relS - knob) - kG2AutoFastS), hold = kG2HoldS + man * (std::max (0.4f, 2.0f * relS) - kG2HoldS);
            auto rate = [&] (double tau) { return (float) (1.0 - std::exp (-1.0 / (tau * fs))); };
            g2Att = rate (att); g2Leak = rate (fast); g2LeakHold = rate (hold); g2LetGo = rate (std::min (hold, kG2LetGoS)); g2SetRate = rate (kG2SetS + man * 1.2f * (1.0f - longer));
            g2Share = kG2Set * (1.0f + man * (kG2SetShort - 1.0f) * (1.0f - longer)); g2GoneN = (int) (kG2GoneS * fs);
        }
        hpOn = sHpf >= 19.0f;
        if (hpOn)
        {
            const double w = 2.0 * M_PI * std::min ((double) sHpf, 0.45 * fs) / fs;
            const double c = std::cos (w), alpha = std::sin (w) / (2.0 * 0.70710678);
            const double a0 = 1.0 + alpha;
            hpB0 = (float) ((1.0 + c) * 0.5 / a0); hpB1 = (float) (-(1.0 + c) / a0); hpB2 = hpB0;
            hpA1 = (float) (-2.0 * c / a0); hpA2 = (float) ((1.0 - alpha) / a0);
        }
    }

    double fs = 48000.0;
    DriveStage drive[2];
    float dryLine[2][kLatency] {}, wetLine[2][kLatency] {};
    int linePos = 0;
    Biquad hp[2];
    float hpB0 = 1.0f, hpB1 = 0.0f, hpB2 = 0.0f, hpA1 = 0.0f, hpA2 = 0.0f;
    bool hpOn = false, first = true;
    uint64_t count = 0;

    float smooth = 0.0f, fade = 0.0f, aAutoFast = 0.0f, aAutoCharge = 0.0f, aAutoSlow = 0.0f;
    float aAtt = 0.0f, aRel = 0.0f, knee = 6.0f;
    float aGlueSlowKnob = 0.0f, aAttPump = 0.0f, aLaSlow = 0.0f, pumpStep = 0.0f, rBpm = 120.0f, rNote = 0.125f;
    float cMsGlue = 0.0f, cMsLa = 0.0f, aLaFast = 0.0f, cLaCharge = 0.0f, cLaMem = 0.0f, cLaMemDown = 0.0f, aPumpDec = 0.0f;
    float sPr = 0.5f, sDepth = 12.0f, aEnvC = 0.0f, envC[2] {};
    float msGlueMid = 0.0f, cMsGlueMid = 0.0f, gPkEnv = 0.0f, aGluePkEnv = 0.0f, gSteadyS = 0.0f, cGlueSteady = 0.0f;
    float msGlueSlow = 0.0f, gFast = 0.0f, gSlow = 0.0f, cMsGlueSlow = 0.0f, aGlueSlowA = 0.0f, aGlueFastAuto = 0.0f, aGlueSlowAuto = 0.0f;
    float msGlue = 0.0f, msLa = 0.0f, laFast = 0.0f, laSlow = 0.0f, laMem = 0.0f, pkEnv = 0.0f, pumpY = 0.0f, pumpY0 = 0.0f, pumpP = 0.0f;
    int pumpHoldN = 0, pumpHold = 0, pumpShape = 0, voicingPrev = -1;
    float sThr = -18.0f, sRatio = 4.0f, sMake = 0.0f, sMix = 1.0f, sDrive = 0.0f, sIn = 1.0f;
    float sAtt = 10.0f, sRel = 300.0f, sRelP = 300.0f, sHpf = 0.0f, sAuto = 0.0f, sExt = 0.0f;
    float gCap = kGlueCapDb, gWPeak = kGlueWPeak, gWRms = kGlueWRms, gWSlow = 1.0f - kGlueWPeak - kGlueWRms, gSlowK = 1.0f;
    float y1 = 0.0f, yFast = 0.0f, ySlow = 0.0f, yL = 0.0f;
    float grDb = 0.0f, inPeak = 0.0f, outPeak = 0.0f, keyPeak = 0.0f;
    float g2V = 0.0f, g2W = 0.0f, g2Att = 0.0f, g2Leak = 0.0f, g2LeakHold = 0.0f, g2LetGo = 0.0f, g2SetRate = 0.0f, g2Share = 0.0f;   // GLUE 2: the two reservoirs, dB
    int g2Quiet = 0, g2GoneN = 0;
    float agHp = 0.0f, agDb = 0.0f, agIn = 0.0f, agOut = 0.0f, agLpIn[2] {}, agLpOut[2] {};                                              // AUTO GAIN
    int64_t agN = 0, lastBeat = -1;                                                                                                     // ... and the PUMP clock
};
} // namespace tutkal
