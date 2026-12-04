// KIYMA engine v6: the ChopperLab step engine, reading the channel instead of a dropped file. Plain C++, no JUCE.
// Specification: docs/DSP_V6_CHOPPER.md. The sound is the owner's first ChopperLab Max device (2026-08-26, recovered in
// recovered_chopperlab/): the material is squeezed into one bar on the transport grid, the bar is cut into steps, and a fixed map says
// which slice each step reads. The map comes from chopper.js's generator (mulberry32, density, reach, seed), so seed 1 here is seed 1 there.
//
//   in -> ring (the channel's own past)
//   for each output sample at bar phase phi:  step = floor (phi * S), frac = phi * S - step
//       read = blockStart + (map[step] + frac) / S * W          W = LENGTH bars of material, so the speed (and the pitch) is LENGTH x;
//                                                               blockStart = the start of the last complete LENGTH-bar block on the grid
//   wet = read (hard cuts at the bar line and at every displaced step, optionally rounded by EDGE)
//   out = dry (1 - mix) + wet mix -> output gain
//
// The material is always the LENGTH bars that ended at the current bar line, so everything read has already arrived: no lookahead and no
// latency. Until that much of the channel has been heard the wet path passes the dry signal through. There is no randomness in the audio
// path: the map is a pure function of (density, reach, pattern, steps) and the position is a pure function of the transport.
//
// 2.0 (docs/DSP_V6_CHOPPER.md, "2.0"):
//  - A knob move no longer jumps the read position in the middle of a step: DENSITY, REACH, PATTERN and SHUFFLE take effect at the next
//    step line, LENGTH and STEPS (which change the grid) at the next bar line. A static setting renders exactly as 1.x.
//  - The ring is indexed without a 64-bit modulo per sample.
//  - HOLD: at the next bar line the current material is kept (copied out of the ring a slice per block) and chopped for as long as
//    HOLD is on; at the bar line after HOLD is released the chop reads the live channel again. The ring keeps recording throughout.
//  - REV: a displaced step (map[step] != step) reads its slice backwards. ROLL: the map's seed also takes the bar number, so the pattern
//    changes every bar and the same bar of the song always gets the same map. Both take effect at the next step line.
//  - Three sound options, OFF by default (1.x sound) until the owner has compared them by ear (Options below).
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <vector>

namespace kiyma
{
constexpr double kPi = 3.14159265358979323846;
constexpr int kLatency = 0;                  // reads only the past: nothing to report
constexpr int kMaxSteps = 32;
constexpr double kRingSeconds = 48.0;        // 4 bars at 20 BPM in 4/4; longer windows are clamped to the ring

struct Params
{
    float glitch = 0.40f;      // DENSITY 0..1 = 0..100 % of the steps displaced
    float brutal = 1.0f / 3.0f;// REACH 0..1 -> 1..16 steps (round (1 + 15 b)); 1/3 = 6
    float offset = 0.0f;       // PATTERN stepped 0..1 -> seed 1..16
    float envelope = 2.0f / 3.0f; // LENGTH stepped 0..1 -> 1/2, 1, 2, 4 bars of material per bar
    float attackMs = 0.0f;     // EDGE 0..10 ms: rounds the cuts; 0 = hard, as the Max device
    float releaseMs = 0.5f;    // STEPS stepped 0..1 -> 8, 16, 32
    float mix = 1.0f;          // 0..1 linear dry / wet
    float crank = 0.0f;        // SHUFFLE 0..1 -> +0..15 on the pattern number: turning the crank re-rolls
    float outputDb = 0.0f;     // -24..+6
    float rev = 0.0f;          // REV (2.0): > 0.5 = every displaced step plays its slice backwards
    float roll = 0.0f;         // ROLL (2.0): > 0.5 = a new map every bar, from the bar number (the same bar always gets the same map)
    float hold = 0.0f;         // HOLD (2.0): > 0.5 = keep chopping the material held at the bar line it was pressed in; the song goes on
};

/** Sound options for the 2.0 listening comparison. All false = the 1.x sound. */
struct Options
{
    bool xfadeEdge = false;    // EDGE crossfades the old slice into the new one (2 x EDGE long) instead of dipping both to zero
    bool antiAlias = false;    // band-limited reading (windowed sinc, cutoff = Nyquist / speed) instead of linear interpolation
    bool wideShuffle = false;  // SHUFFLE picks one of 16 new seeds per pattern (seed = pattern + 16 x shuffle, 256 maps) instead of rotating the 16
};

struct Transport
{
    double bpm = 120.0;
    double ppq = -1.0;           // quarter-note position at the start of the block; < 0 when unknown
    double beatsPerBar = 4.0;
    bool playing = true;
};

// ---- the selectors ---------------------------------------------------------------------------------------------------------------------
inline int lengthIndex (float v) noexcept { return std::clamp ((int) std::lround (v * 3.0f), 0, 3); }
inline const char* lengthName (int index) noexcept
{
    static const char* const names[4] { "1/2 BAR", "1 BAR", "2 BARS", "4 BARS" };
    return names[std::clamp (index, 0, 3)];
}
inline double lengthBars (int index) noexcept
{
    static const double bars[4] { 0.5, 1.0, 2.0, 4.0 };
    return bars[std::clamp (index, 0, 3)];
}
inline int patternIndex (float v) noexcept { return std::clamp ((int) std::lround (v * 15.0f), 0, 15); }   // seed = index + 1
inline int shuffleOf (float crank) noexcept { return std::clamp ((int) std::floor (crank * 15.999f), 0, 15); }
inline int seedOf (float pattern, float crank) noexcept { return (patternIndex (pattern) + shuffleOf (crank)) % 16 + 1; }
/** wideShuffle: shuffle 0 is the pattern's own seed (1..16, as 1.x); every crank stage adds 16 new maps per pattern (seeds 1..256). */
inline int seedOfWide (float pattern, float crank) noexcept { return patternIndex (pattern) + 1 + 16 * shuffleOf (crank); }
inline int stepsIndex (float v) noexcept { return std::clamp ((int) std::lround (v * 2.0f), 0, 2); }
inline int stepsOf (int index) noexcept { return 8 << std::clamp (index, 0, 2); }
inline int reachOf (float b) noexcept { return std::clamp ((int) std::lround (1.0f + 15.0f * b), 1, 16); }
inline int densityOf (float g) noexcept { return std::clamp ((int) std::lround (g * 100.0f), 0, 100); }

// ---- the map: chopper.js generate(), line for line -------------------------------------------------------------------------------------
struct Mulberry32
{
    uint32_t state;
    explicit Mulberry32 (int32_t seed) : state ((uint32_t) seed) {}
    double next() noexcept
    {
        state += 0x6D2B79F5u;
        uint32_t t = state;
        t = (t ^ (t >> 15)) * (1u | t);
        t = (t + ((t ^ (t >> 7)) * (61u | t))) ^ t;
        return (double) (t ^ (t >> 14)) / 4294967296.0;
    }
};

/** For each step, the step to read instead. density 0..100, reach >= 1, any seed; steps <= kMaxSteps. */
inline void buildMap (int* map, int steps, int density, int reach, int seed) noexcept
{
    Mulberry32 random (seed);
    for (int step = 0; step < steps; ++step)
    {
        int target = step;
        if (random.next() * 100.0 < (double) density)
        {
            const int jump = (int) std::floor ((random.next() * 2.0 - 1.0) * (double) reach + 0.5);   // JS Math.round
            target = ((step + jump) % steps + steps) % steps;
        }
        map[step] = target;
    }
}

// ---- band-limited reading (Options::antiAlias) -----------------------------------------------------------------------------------------
/** A Blackman-windowed sinc, kZeros zero crossings each side, tabulated at kRes points per crossing (linear interpolation in between). */
struct SincTable
{
    static constexpr int kZeros = 8, kRes = 256, kSize = kZeros * kRes + 2;
    std::array<float, kSize> t {};
    SincTable()
    {
        for (int i = 0; i < kSize; ++i)
        {
            const double x = (double) i / kRes;   // 0 .. kZeros (+ guard)
            const double s = x < 1.0e-9 ? 1.0 : std::sin (kPi * x) / (kPi * x);
            const double u = std::min (1.0, x / kZeros);   // 0 at the centre, 1 at the edge
            const double w = 0.42 + 0.5 * std::cos (kPi * u) + 0.08 * std::cos (2.0 * kPi * u);
            t[(size_t) i] = (float) (s * w);
        }
    }
    float at (double x) const noexcept   // x >= 0, in zero crossings
    {
        const double p = x * kRes;
        if (p >= (double) (kSize - 2)) return 0.0f;
        const int i = (int) p;
        const float a = (float) (p - i);
        return t[(size_t) i] + (t[(size_t) i + 1] - t[(size_t) i]) * a;
    }
};

class Engine
{
public:
    static constexpr int kMaxChannels = 2;

    struct Probe
    {
        std::vector<double> read;     // the read position (absolute input sample) of each output sample; < 0 = dry passthrough
        std::vector<int> step;        // the step each output sample is in
    };

    void prepare (double sampleRate, int numChannels)
    {
        sr = sampleRate > 0.0 ? sampleRate : 48000.0;
        channels = std::clamp (numChannels, 1, kMaxChannels);
        size = (int64_t) std::ceil (sr * kRingSeconds) + 8;
        for (auto& r : ring)
            r.assign ((size_t) size, 0.0f);
        for (auto& h : holdBuf)
            h.assign ((size_t) size, 0.0f);
        (void) sinc();   // build the table here, never on the audio thread
        reset();
    }

    void reset() noexcept
    {
        for (auto& r : ring)
            std::fill (r.begin(), r.end(), 0.0f);
        written = 0;
        wIdx = 0;
        kPos = 0;
        mapKey = -1;
        cutLevel = 0.0f;
        needSnap = true;
        curBar = kNoBar;
        curStep = -1;
        fadeOn = false;
        prevValid = false;
        holding = false;
        holdCopied = 0;
        rev = false;
    }

    void setOptions (const Options& o) noexcept { opt = o; }
    const Options& getOptions() const noexcept { return opt; }
    void setProbe (Probe* p) noexcept { probe = p; }
    float envelopeLevel() const noexcept { return cutLevel; }   // 1 at every cut, decaying: the editor's pulse
    const int* currentMap() const noexcept { return map.data(); }
    int currentSteps() const noexcept { return steps; }
    bool isHolding() const noexcept { return holding; }

    void process (float* const* io, int numChannels, int numSamples, const Params& p, const Transport& t)
    {
        const int nch = std::min (std::min (numChannels, channels), kMaxChannels);
        if (numSamples <= 0 || nch <= 0)
            return;

        // What the knobs ask for now. It takes effect at the next step line (the map) or bar line (the grid: STEPS, LENGTH).
        want.steps = stepsOf (stepsIndex (clamp01 (p.releaseMs)));
        want.density = densityOf (clamp01 (p.glitch));
        want.reach = reachOf (clamp01 (p.brutal));
        want.seed = opt.wideShuffle ? seedOfWide (clamp01 (p.offset), clamp01 (p.crank)) : seedOf (clamp01 (p.offset), clamp01 (p.crank));
        want.lenBars = lengthBars (lengthIndex (clamp01 (p.envelope)));
        want.hold = finite (p.hold) > 0.5f;
        want.rev = finite (p.rev) > 0.5f;
        want.roll = finite (p.roll) > 0.5f;

        const double edgeMs = std::clamp (finite (p.attackMs), 0.0f, 10.0f);
        mixS.tgt = clamp01 (p.mix);
        gainS.tgt = std::pow (10.0, (double) std::clamp (finite (p.outputDb), -24.0f, 6.0f) / 20.0);
        if (needSnap)
        {
            mixS.v = mixS.tgt;
            gainS.v = gainS.tgt;
            needSnap = false;
        }
        const double smoothK = 1.0 - std::exp (-1.0 / (0.02 * sr));

        // The position: sample k of the transport is k / spb beats, k an integer, so the grid is the same at any block size. A stopped
        // transport (or none) free-runs from the last position.
        const double bpm = std::clamp (t.bpm > 0.0 && std::isfinite (t.bpm) ? t.bpm : 120.0, 20.0, 999.0);
        const double spb = sr * 60.0 / bpm;
        const double beatsPerBar = t.beatsPerBar > 0.0 && std::isfinite (t.beatsPerBar) ? t.beatsPerBar : 4.0;
        const double barLen = beatsPerBar * spb;   // samples
        if (t.playing && t.ppq >= 0.0 && std::isfinite (t.ppq))
            kPos = (int64_t) std::llround (t.ppq * spb);
        const double edge = edgeMs * 0.001 * sr;
        const float cutDecay = (float) std::exp (-1.0 / (0.08 * sr));

        // HOLD: copy the held material out of the ring, a slice per block, long before the ring could overwrite it
        if (holding && holdCopied < holdLen && written > 0)
        {
            const int64_t n = written - 1, nIdx = wIdx == 0 ? size - 1 : wIdx - 1;
            const int64_t todo = std::min<int64_t> (kHoldCopyPerBlock, holdLen - holdCopied);
            for (int64_t j = 0; j < todo; ++j)
            {
                const int64_t a = std::clamp<int64_t> (holdStart + holdCopied + j, firstValid(), n);
                const auto slot = (size_t) slotOf (a, n, nIdx);
                for (int c = 0; c < nch; ++c)
                    holdBuf[(size_t) c][(size_t) (holdCopied + j)] = ring[(size_t) c][slot];
            }
            holdCopied += todo;
        }

        for (int i = 0; i < numSamples; ++i)
        {
            const int64_t n = written;
            const int64_t nIdx = wIdx;
            for (int c = 0; c < nch; ++c)
                ring[(size_t) c][(size_t) nIdx] = finite (io[c][i]);
            ++written;
            if (++wIdx == size) wIdx = 0;

            const int64_t k = kPos + i;
            const double barIdx = std::floor ((double) k / barLen);
            if (barIdx != curBar)
            {   // a bar line (or a jump of the transport): everything the knobs ask for takes effect
                curBar = barIdx;
                steps = want.steps;
                lenBars = want.lenBars;
                rev = want.rev;
                rebuildMap();
                curStep = -1;
                engageHold = want.hold && ! holding;
                if (! want.hold)
                    holding = false;
            }
            const double inBar = (double) k - barIdx * barLen;           // samples since the bar line
            const double stepLen = barLen / (double) steps;
            const int step = std::min ((int) (inBar / stepLen), steps - 1);
            if (step != curStep)
            {   // a step line: a new map (DENSITY, REACH, PATTERN, SHUFFLE) may start here; the grid waits for the bar line
                curStep = step;
                rev = want.rev;
                if (want.steps == steps)
                    rebuildMap();
            }

            double window = std::min (lenBars * barLen, (double) (size - 8));
            const double barStart = (double) n - inBar;                  // the bar line, in input samples
            // The material is the last complete LENGTH-bar block on the bar grid (blocks start at bar 0, LENGTH bars apart), so like the
            // dropped file it always starts at the top of a phrase: with 2 BARS, bars 2j and 2j+1 both play bars 2j-2 .. 2j.
            const double endBar = lenBars >= 1.0 ? std::floor (barIdx / lenBars) * lenBars : barIdx;
            double windowStart = barStart - (barIdx - endBar) * barLen - window;
            if (engageHold)
            {   // HOLD starts here: the material this bar would read is kept until HOLD is released
                engageHold = false;
                if (windowStart >= (double) firstValid())
                {
                    holding = true;
                    holdStart = (int64_t) std::floor (windowStart);
                    holdFrac = windowStart - (double) holdStart;
                    holdWindow = window;
                    holdLen = std::min<int64_t> ((int64_t) std::ceil (window) + 2, size);
                    holdCopied = 0;
                }
            }
            if (holding)
            {
                window = holdWindow;
                windowStart = (double) holdStart + holdFrac;
            }
            const double speed = window / barLen;
            const double frac = (inBar - step * stepLen) / stepLen;
            const bool back = rev && moved (step);
            const double read = windowStart + ((double) map[(size_t) step] + (back ? 1.0 - frac : frac)) / (double) steps * window;
            const double dirSpeed = back ? -speed : speed;

            // EDGE, 1.x: a raised-cosine dip either side of a cut (the bar line, or a step boundary where the read position jumps).
            float g = 1.0f;
            if (edge > 0.5 && ! opt.xfadeEdge)
            {
                const double toStart = inBar - step * stepLen, toEnd = (step + 1) * stepLen - inBar;
                const bool cutIn = step == 0 || map[(size_t) step] != map[(size_t) step - 1] + 1 || (rev && (moved (step) || moved (step - 1)));
                const bool cutOut = step == steps - 1 || map[(size_t) step + 1] != map[(size_t) step] + 1 || (rev && (moved (step) || moved (step + 1)));
                double d = 1e9;
                if (cutIn) d = std::min (d, toStart);
                if (cutOut) d = std::min (d, toEnd);
                if (d < edge)
                    g = (float) (0.5 - 0.5 * std::cos (kPi * d / edge));
            }
            if (inBar - step * stepLen < 1.0 && (step == 0 || map[(size_t) step] != map[(size_t) step - 1] + 1 || (rev && (moved (step) || moved (step - 1)))))
                cutLevel = 1.0f;
            else
                cutLevel *= cutDecay;

            const bool valid = holding || (read >= (double) firstValid() && read <= (double) n);

            // EDGE, crossfade option: a jump of the read position starts a fade from where the old slice would have gone on.
            if (opt.xfadeEdge && edge > 0.5 && valid && prevValid && std::abs (read - (prevRead + prevDir)) > 0.5)
            {
                fadeOn = true;
                fadeOld = prevRead + prevDir;
                fadeDir = prevDir;
                fadeN = 0;
                fadeLen = std::max (1, (int) std::lround (2.0 * edge));
            }
            prevRead = read;
            prevDir = dirSpeed;
            prevValid = valid;

            mixS.v += (mixS.tgt - mixS.v) * smoothK;
            gainS.v += (gainS.tgt - gainS.v) * smoothK;
            const float m = (float) mixS.v, gn = (float) gainS.v;
            float wNew = 1.0f;
            double oldPos = 0.0;
            if (fadeOn)
            {
                wNew = (float) (0.5 - 0.5 * std::cos (kPi * (double) fadeN / (double) fadeLen));
                oldPos = std::min (fadeOld, (double) n);
            }
            for (int c = 0; c < nch; ++c)
            {
                const float dry = io[c][i];
                float wet = dry;
                if (valid)
                {
                    wet = sampleAt (c, read, n, nIdx, speed) * g;
                    if (fadeOn)
                        wet = wet * wNew + sampleAt (c, oldPos, n, nIdx, speed) * (1.0f - wNew);
                }
                io[c][i] = (dry * (1.0f - m) + wet * m) * gn;
            }
            if (fadeOn)
            {
                fadeOld += fadeDir;
                if (++fadeN >= fadeLen)
                    fadeOn = false;
            }
            if (probe != nullptr)
            {
                probe->read.push_back (valid ? read : -1.0);
                probe->step.push_back (step);
            }
        }
        kPos += numSamples;
    }

private:
    struct Smooth { double v = 0.0, tgt = 0.0; };
    struct Want { int steps = 16, density = 40, reach = 6, seed = 1; double lenBars = 2.0; bool hold = false, rev = false, roll = false; };
    static constexpr int64_t kHoldCopyPerBlock = 16384;   // 4 bars at 20 BPM (48 s at 48 kHz) are copied in 141 blocks
    static constexpr double kNoBar = -1.0e300;
    static float finite (float v) noexcept { return std::isfinite (v) ? v : 0.0f; }
    static float clamp01 (float v) noexcept { return std::clamp (finite (v), 0.0f, 1.0f); }
    int64_t firstValid() const noexcept { return std::max<int64_t> (0, written - size + 8); }

    bool moved (int step) const noexcept { return step >= 0 && step < steps && map[(size_t) step] != step; }

    void rebuildMap() noexcept
    {
        const int reach = std::min (want.reach, steps);
        // ROLL: the bar number goes into the seed (bar 0 of the song = the plain seed + 1 x 7919, and so on), wrapped to 31 bits
        const int64_t barNo = curBar > -1.0e15 && curBar < 1.0e15 ? (int64_t) curBar : 0;
        const int32_t seed = want.roll ? (int32_t) (((int64_t) want.seed + 7919 * (((barNo % 262144) + 262144) % 262144 + 1)) & 0x7fffffff) : want.seed;
        const int64_t key = ((((int64_t) steps * 101 + want.density) * 17 + reach) << 32) ^ (int64_t) (uint32_t) seed;
        if (key != mapKey)
        {
            buildMap (map.data(), steps, want.density, reach, seed);
            mapKey = key;
        }
    }

    /** The ring slot of absolute input sample j (n - size < j <= n), without a 64-bit modulo: n sits in slot nIdx. */
    int64_t slotOf (int64_t j, int64_t n, int64_t nIdx) const noexcept
    {
        int64_t s = nIdx - (n - j);
        if (s < 0) s += size;
        return s;
    }

    /** Input sample j: from the held copy while HOLD is on (as far as it is copied, else still from the ring), else from the ring. */
    float fetch (int c, int64_t j, int64_t n, int64_t nIdx) const noexcept
    {
        if (holding)
        {
            const int64_t o = std::clamp<int64_t> (j - holdStart, 0, holdLen - 1);
            if (o < holdCopied)
                return holdBuf[(size_t) c][(size_t) o];
            j = holdStart + o;
        }
        j = std::clamp<int64_t> (j, firstValid(), n);
        return ring[(size_t) c][(size_t) slotOf (j, n, nIdx)];
    }

    float sampleAt (int c, double pos, int64_t n, int64_t nIdx, double speed) const noexcept
    {
        if (! opt.antiAlias)
        {   // 1.x: linear interpolation
            const int64_t r0 = (int64_t) std::floor (pos);
            const float a = (float) (pos - (double) r0);
            const float s0 = fetch (c, r0, n, nIdx);
            const float s1 = (holding || r0 + 1 <= n) ? fetch (c, r0 + 1, n, nIdx) : s0;
            return s0 + (s1 - s0) * a;
        }
        // windowed sinc, cutoff at Nyquist / speed when reading faster than real time (LENGTH 2 and 4 bars)
        const double cut = speed > 1.0 ? 0.92 / speed : 1.0;   // a little under Nyquist, so the transition band is above it
        const double half = (double) SincTable::kZeros / cut;   // input samples each side
        const int64_t lo = (int64_t) std::floor (pos - half) + 1;
        const int64_t hi = (int64_t) std::floor (pos + half);
        double acc = 0.0, wsum = 0.0;
        for (int64_t j = lo; j <= hi; ++j)
        {
            const double w = sinc().at (std::abs (pos - (double) j) * cut);
            acc += w * fetch (c, j, n, nIdx);   // fetch clamps: the future is not there yet (the newest sample is held)
            wsum += w;
        }
        return wsum > 1.0e-9 ? (float) (acc / wsum) : 0.0f;
    }
    static const SincTable& sinc() noexcept { static const SincTable t; return t; }

    double sr = 48000.0;
    int channels = 2;
    int64_t size = 0, written = 0, wIdx = 0, kPos = 0, mapKey = -1;
    std::array<std::vector<float>, kMaxChannels> ring;
    std::array<int, kMaxSteps> map {};
    int steps = 16;
    double lenBars = 2.0;
    Want want;
    double curBar = kNoBar;
    int curStep = -1;
    Options opt;
    bool fadeOn = false, prevValid = false;
    std::array<std::vector<float>, kMaxChannels> holdBuf;
    bool holding = false, engageHold = false;
    int64_t holdStart = 0, holdLen = 0, holdCopied = 0;
    double holdFrac = 0.0, holdWindow = 0.0;
    double fadeOld = 0.0, prevRead = 0.0, prevDir = 0.0, fadeDir = 0.0;
    bool rev = false;
    int fadeN = 0, fadeLen = 1;
    Smooth mixS, gainS;
    float cutLevel = 0.0f;
    bool needSnap = true;
    Probe* probe = nullptr;
};
} // namespace kiyma
