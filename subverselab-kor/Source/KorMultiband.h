// ALEV (folder name kor): three heat bands (LOW / MID / HIGH), a phase-coherent dry/wet (the ember) and a true-peak
// output limiter at -1 dBTP. Plain C++17, no JUCE. See SPEC.md "KOR v2" (1.x) and SPEC_V2.md sections 3 and 6 (2.0).
//
//   x * IN -> LR4 crossover xlo / xhi -> per band, TYPE:
//       CLASSIC = the 1.x path, bit-identical: heat gain (-18 .. +24 dB, heat^0.4 taper) -> kor::Engine -> band trim
//       CONSOLE = kor::Console (AlevConsole.h): pad / T1 / class-A amp / T2, drive from the heat (consoleDriveDb),
//                 loudness: static table (pink) x programme correction (band RMS clean vs processed, ~0.7 s)
//     -> BMIX against the band's own clean signal -> LVL -> BYP crossfade to the clean band -> sum = wet
//   x -> the same crossover summed untouched (allpass), through an engine at -60 dB = dry (same latency and fraction)
//   out = dry + mix (wet - dry)        (any SOLO: out = sum over audible bands of clean_b + mix (wet_b - clean_b))
//   out * OUT -> true-peak limiter (4x interpolated detection, lookahead) -> clamp -1 dBFS
//
// The clean band (for BMIX, BYP, SOLO) is the band through an FIR equal to the engines' linear response (up/down
// half-band chain + ADAA half-sample), measured from an Engine at prepare(): it lines up with both types to < -120 dB.
// With every 2.0 parameter at its default and TYPE = CLASSIC the arithmetic is exactly 1.0.1's (tools/measure_v2.py G1).
#pragma once

#include "KorEngine.h"
#include "AlevConsole.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

namespace kor
{
// Per-band loudness trim (dB) vs heat 0, 0.1, ..., 1, by tools/make_bandtrim.py: the engine's auto-gain table was
// made on full-band pink, a single band needs this on top so one ring 0 -> 100 keeps the loudness (N4). CLASSIC only.
static constexpr int kTrimN = 11;
static constexpr float kBandTrimDb[3][kTrimN] = {
    { 0.000f, 0.014f, -0.031f, -0.133f, -0.332f, -0.618f, -0.971f, -1.366f, -1.815f, -2.250f, -2.629f },
    { 0.000f, 0.020f, -0.077f, -0.295f, -0.700f, -1.245f, -1.860f, -2.434f, -2.945f, -3.380f, -3.734f },
    { 0.000f, 0.018f, -0.096f, -0.349f, -0.812f, -1.434f, -2.143f, -2.801f, -3.350f, -3.788f, -4.127f },
};
// CONSOLE static loudness trim (dB) vs heat, same grid, by tools/make_bandtrim.py --console (pink -18 dBFS RMS, the
// programme correction off). The programme correction then follows the material (drums, a master) on top.
static constexpr float kConsoleTrimDb[3][kTrimN] = {
    { 0.000f, 0.020f, 0.057f, 0.136f, 0.326f, 0.710f, 1.309f, 2.089f, 2.995f, 3.975f, 4.998f },
    { 0.000f, 0.000f, 0.000f, 0.004f, 0.051f, 0.225f, 0.587f, 1.141f, 1.851f, 2.673f, 3.568f },
    { 0.000f, 0.000f, 0.000f, 0.001f, 0.026f, 0.144f, 0.429f, 0.910f, 1.574f, 2.380f, 3.286f },
};
inline float trimLookup (const float (&t)[3][kTrimN], int b, float heat) noexcept
{
    const float f = std::clamp (heat, 0.0f, 1.0f) * (float) (kTrimN - 1);
    const int i = std::min ((int) f, kTrimN - 2);
    return t[b][i] + (f - (float) i) * (t[b][i + 1] - t[b][i]);
}
inline float bandTrimDb (int b, float heat) noexcept { return trimLookup (kBandTrimDb, b, heat); }
inline float consoleTrimDb (int b, float heat) noexcept { return trimLookup (kConsoleTrimDb, b, heat); }

/** CLASSIC heat -> drive (dB), 1.x taper (2026-10-08): -18 + 42 heat^0.4. */
inline float classicDriveDb (float heat) noexcept { return -18.0f + 42.0f * std::pow (std::clamp (heat, 0.0f, 1.0f), 0.4f); }
/** CONSOLE heat -> drive into the module (dB): -6 + 37 heat^0.4 (heat 0 -6 dB = clean, 0.3 +16.9 dB, 1.0 +31 dB).
    Calibrated 2026-12-05 so the change vs dry (loudness-matched residual against MIX 0) follows CLASSIC's: drum loop
    0.3 -31.8 dB (CLASSIC -29.5), 1.0 -7.7 (-7.8); master (bag_asis) 0.3 -24.8 (-25.3), 1.0 -7.8 (-7.4); heat 0.1
    is cleaner than CLASSIC (-60.5 vs -46.8 on drums). Drive 0 dB = heat (6/37)^2.5 = 0.0106. */
static constexpr float kConDriveLo = -6.0f, kConDriveSpan = 37.0f;
inline float consoleDriveDb (float heat) noexcept { return kConDriveLo + kConDriveSpan * std::pow (std::clamp (heat, 0.0f, 1.0f), 0.4f); }

enum class BandType { Console = 0, Classic = 1 };

struct MbParams
{
    float low = 0.30f, mid = 0.30f, high = 0.20f;   // DRIVE (heat) 0 .. 1
    float mix = 1.0f;                                  // 0 .. 1 (the ember)
    BandType type[3] { BandType::Console, BandType::Console, BandType::Console };
    float bmix[3] { 1, 1, 1 };                         // per band: saturated vs clean band, 0 .. 1
    float lvlDb[3] { 0, 0, 0 };                        // per band output level, -12 .. +12 dB (not touched by auto)
    bool solo[3] { false, false, false }, byp[3] { false, false, false };
    float xoLowHz = 200.0f, xoHighHz = 3000.0f;       // 60 .. 600, 1500 .. 10000; xoHigh >= 2.5 xoLow
    float inDb = 0.0f, outDb = 0.0f;                   // -12 .. +12
    bool autoGain = true;
    float dyn = 0.0f;                                  // -1 .. +1
};

class Multiband
{
public:
    static constexpr int kBands = 3;
    static constexpr double kXoLow = 200.0, kXoHigh = 3000.0;
    static constexpr float kCharacter = 0.35f;
    static constexpr float kCeilingDb = -1.0f;                  // true peak
    static constexpr int kTpTaps = 8, kTpPhases = 4;            // 4x interpolated peak detection
    static constexpr int kTpDelay = kTpTaps / 2;                // samples
    static constexpr int kLook = 32;                            // limiter lookahead (samples, every rate)
    static constexpr int latencySamples() noexcept { return Engine::latencySamples() + kTpDelay + kLook - 1; }
    static_assert (Console::latencySamples() == Engine::latencySamples(), "both band types must share one latency");

    /** Tools only: false = CONSOLE loudness from the static table alone (make_bandtrim.py --console). */
    bool progAuto = true;

    void prepare (double sampleRate, int maxBlock, int channels)
    {
        fs = sampleRate > 0.0 ? sampleRate : 48000.0; maxBlk = std::max (1, maxBlock);
        (void) channels; numCh = Engine::kMaxChannels;    // mono runs the stereo path (see process)
        for (auto& e : eng) e.prepare (fs, maxBlk, numCh);
        for (auto& c : con) c.prepare (fs);
        dryEng.prepare (fs, maxBlk, numCh);
        { Params dp; dp.driveDb = 0.0f; dp.character = kCharacter; dp.toneDb = 0.0f; dp.ceilingDb = 0.0f; dp.mix = 1.0f; dp.autoGain = false; dp.in = true; dryEng.setParams (dp); }
        measureCleanFir();
        for (auto& b : band) for (auto& v : b) v.assign ((size_t) maxBlk, 0.0f);
        for (auto& b : conOut) for (auto& v : b) v.assign ((size_t) maxBlk, 0.0f);
        for (auto& b : raw) for (auto& v : b) v.assign ((size_t) (hist + maxBlk + 4), 0.0f);   // +4: the padded FIR taps (zero) read up to 3 samples ahead
        for (auto& v : dryBuf) v.assign ((size_t) maxBlk, 0.0f);
        for (auto& v : monoScratch) v.assign ((size_t) maxBlk, 0.0f);
        for (int b = 0; b < kBands; ++b)
        {
            gPad[b].assign ((size_t) maxBlk, 1.0f); gAmp[b].assign ((size_t) maxBlk, 1.0f); dynDel[b].assign ((size_t) maxBlk, 1.0f);
            dDel[b].assign ((size_t) maxBlk, 1.0f);
        }
        sXoLo = tXoLo; sXoHi = tXoHi;
        designFilters();
        // The ember follows the music (2026-10-08): 15 ms attack, 250 ms release on the band power. Display only.
        glowCoef = (float) (1.0 - std::exp (-1.0 / (0.015 * fs)));
        glowRelCoef = (float) (1.0 - std::exp (-1.0 / (0.250 * fs)));
        relCoef = (float) (1.0 - std::exp (-1.0 / (0.050 * fs)));
        smoothCoef = (float) (1.0 - std::exp (-1.0 / (0.020 * fs)));
        xoCoef = 1.0 - std::exp (-1.0 / (0.030 * fs));
        rampStep = (float) (1.0 / (0.015 * fs));
        typeStep = (float) (1.0 / (0.020 * fs));
        autoCoef = 1.0 - std::exp (-1.0 / (kAutoSeconds * fs));
        vuCoef = 1.0 - std::exp (-1.0 / (0.065 * fs));          // VU: 99 % of a step in 300 ms
        drCoef = 1.0 - std::exp (-1.0 / (0.100 * fs));
        dynFa = 1.0 - std::exp (-1.0 / (0.0005 * fs)); dynFr = 1.0 - std::exp (-1.0 / (0.040 * fs));
        dynSa = 1.0 - std::exp (-1.0 / (0.040 * fs)); dynSr = 1.0 - std::exp (-1.0 / (0.250 * fs));
        designTpFir();
        reset();
    }

    void reset() noexcept
    {
        for (auto& e : eng) e.reset();
        for (auto& c : con) c.reset();
        dryEng.reset();
        for (auto& c : ch) c.clear();   // states only: the coefficients stay (designFilters)
        for (auto& b : raw) for (auto& v : b) std::fill (v.begin(), v.end(), 0.0f);
        hist_.fill ({}); histPos = 0;
        rLine.fill (1.0f); boxLine.fill (1.0f); for (auto& d : audDelay) d.fill (0.0f); audPos = 0;
        rPos = 0; boxSum = (double) kLook; hRel = 1.0f;
        for (auto& a : aLine) a.fill (0.0f);
        aPos = 0;
        glow.fill (0.0f);
        for (int b = 0; b < kBands; ++b)
        {
            gms[b] = 0.0f; ec[b] = es[b] = 0.0; vuE[b] = 0.0; drIn[b] = drOut[b] = 0.0;
            envF[b] = envS[b] = 0.0; dynLine[b].fill (1.0f); dLine[b].fill (1.0f);
            vuOut[b] = -120.0f; drOutDb[b] = 0.0f;
        }
        dynPos = 0;
        sMix = tMix; first = true;
    }

    void setParams (const MbParams& p) noexcept
    {
        const float h[kBands] = { p.low, p.mid, p.high };
        const bool autoOn = p.autoGain;
        for (int b = 0; b < kBands; ++b)
        {
            const float heat = std::clamp (h[b], 0.0f, 1.0f);
            // Taper (2026-10-08, panel v4): drive = -18 + 42 * heat^0.4 dB. The linear map left the first half of each
            // ring inaudible (change vs dry below -45 dB up to heat 0.5 on drums and a master); with the taper heat 0.1
            // is just audible, the default 0.3 is a clear warmth and the top keeps the old +24 dB.
            const float driveDb = -18.0f + 42.0f * std::pow (heat, 0.4f);
            Params ep;
            ep.driveDb = std::max (driveDb, 0.0f);
            ep.character = kCharacter; ep.toneDb = 0.0f; ep.ceilingDb = 0.0f; ep.mix = 1.0f; ep.autoGain = autoOn; ep.in = true;
            eng[b].setParams (ep);
            preTarget[b] = driveDb < 0.0f ? std::pow (10.0f, driveDb / 20.0f) : 1.0f;
            trimTarget[b] = autoOn ? std::pow (10.0f, bandTrimDb (b, heat) / 20.0f) : 1.0f;
            glowGain[b] = std::pow (10.0f, driveDb / 20.0f);
            // CLASSIC with AUTO off: small-signal unity (the engine's +drive is undone, nothing else).
            offTarget[b] = autoOn ? 1.0f : std::pow (10.0f, -std::max (driveDb, 0.0f) / 20.0f);
            clsLinGain[b] = std::pow (10.0f, (std::max (driveDb, 0.0f) + (autoOn ? autoGainDb (std::max (driveDb, 0.0f), kCharacter) : 0.0f)) / 20.0f);

            conDriveT[b] = std::pow (10.0f, consoleDriveDb (heat) / 20.0f);
            conTrimT[b] = std::pow (10.0f, consoleTrimDb (b, heat) / 20.0f);

            wConT[b] = p.type[b] == BandType::Console ? 1.0f : 0.0f;
            bmixT[b] = sane (p.bmix[b], 0.0f, 1.0f, 1.0f);
            const float l = sane (p.lvlDb[b], -12.0f, 12.0f, 0.0f);
            lvlT[b] = l == 0.0f ? 1.0f : std::pow (10.0f, l / 20.0f);
            bypT[b] = p.byp[b] ? 1.0f : 0.0f;
        }
        const bool anySolo = p.solo[0] || p.solo[1] || p.solo[2];
        for (int b = 0; b < kBands; ++b) audT[b] = (! anySolo || p.solo[b]) ? 1.0f : 0.0f;
        tAutoC = autoOn ? 1.0f : 0.0f;
        const float inDb = sane (p.inDb, -12.0f, 12.0f, 0.0f), outDb = sane (p.outDb, -12.0f, 12.0f, 0.0f);
        tIn = inDb == 0.0f ? 1.0f : std::pow (10.0f, inDb / 20.0f);
        tOut = outDb == 0.0f ? 1.0f : std::pow (10.0f, outDb / 20.0f);
        tDyn = sane (p.dyn, -1.0f, 1.0f, 0.0f);
        tXoLo = (double) sane (p.xoLowHz, 60.0f, 600.0f, 200.0f);
        tXoHi = std::max ((double) sane (p.xoHighHz, 1500.0f, 10000.0f, 3000.0f), 2.5 * tXoLo);
        tMix = std::clamp (p.mix, 0.0f, 1.0f);
        if (first)
        {
            for (int b = 0; b < kBands; ++b)
            {
                pre[b] = preTarget[b]; trim[b] = trimTarget[b];
                offG[b] = offTarget[b]; conDrive[b] = conDriveT[b]; conTrim[b] = conTrimT[b];
                wCon[b] = wConT[b]; runC[b] = wCon[b] > 0.0f; runK[b] = wCon[b] < 1.0f; preroll[b] = 0;
                bmixS[b] = bmixT[b]; lvlS[b] = lvlT[b]; bypS[b] = bypT[b]; aud[b] = audT[b];
            }
            sAutoC = tAutoC; sIn = tIn; sOut = tOut; sDyn = tDyn;
            if (sXoLo != tXoLo || sXoHi != tXoHi) { sXoLo = tXoLo; sXoHi = tXoHi; designFilters(); }
            sMix = tMix; first = false;
        }
    }

    float glowOf (int b) const noexcept { return b >= 0 && b < kBands ? glow[(size_t) b] : 0.0f; }
    /** RMS (dBFS) of band b entering its saturator (after IN and drive), VU ballistics (300 ms). Display only. */
    float vuDb (int b) const noexcept { return b >= 0 && b < kBands ? vuOut[b] : -120.0f; }
    /** How far the stage is pushed: band level in minus the linear-equivalent level out (dB, 0 = clean), 100 ms. */
    float driveReductionDb (int b) const noexcept { return b >= 0 && b < kBands ? drOutDb[b] : 0.0f; }

    void process (float* const* io, int nCh, int n) noexcept
    {
        if (io == nullptr || n <= 0) return;
        nCh = std::clamp (nCh, 1, numCh);
        int done = 0;
        while (done < n)
        {
            const int len = std::min (maxBlk, n - done);
            if (nCh == 1)
            {
                // Mono: the stereo path with both channels equal (Engine's mono path runs its half-band down-samplers
                // with a different delay, 74 instead of the reported 92 samples, measured 2026-12-05).
                std::copy (io[0] + done, io[0] + done + len, monoScratch[0].data());
                std::copy (io[0] + done, io[0] + done + len, monoScratch[1].data());
                float* tmp[2] = { monoScratch[0].data(), monoScratch[1].data() };
                processChunk (tmp, 2, 0, len);
                std::copy (tmp[0], tmp[0] + len, io[0] + done);
            }
            else processChunk (io, nCh, done, len);
            done += len;
        }
    }

private:
    static constexpr double kAutoSeconds = 0.7;            // CONSOLE programme loudness window
    static constexpr float kAutoMaxDb = 9.0f;
    static constexpr int kPreroll = 128;                    // samples a newly started band type runs before its fade
    static constexpr int kLat = kLatency;

    static inline float sane (float v, float lo, float hi, float fb) noexcept { return std::isfinite (v) ? std::clamp (v, lo, hi) : fb; }
    static inline void glide (float& s, float t, float c) noexcept
    {
        if (s == t) return;
        s += (t - s) * c;
        if (std::abs (t - s) <= 1.0e-6f * std::max (1.0f, std::abs (t))) s = t;
    }
    static inline void ramp (float& s, float t, float step) noexcept
    {
        if (s != t) s = t > s ? std::min (t, s + step) : std::max (t, s - step);
    }

    struct Biquad
    {
        double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0;
        double z1 = 0, z2 = 0;
        inline double run (double x) noexcept
        {
            const double y = b0 * x + z1;
            z1 = b1 * x - a1 * y + z2;
            z2 = b2 * x - a2 * y;
            return y;
        }
        void coefFrom (const Biquad& o) noexcept { b0 = o.b0; b1 = o.b1; b2 = o.b2; a1 = o.a1; a2 = o.a2; }
    };
    struct Lr4
    {
        Biquad a, b;
        inline double run (double x) noexcept { return b.run (a.run (x)); }
        void clear() noexcept { a.z1 = a.z2 = b.z1 = b.z2 = 0.0; }
        void set (const Biquad& c) noexcept { a.coefFrom (c); b.coefFrom (c); }
    };

    struct Chan
    {
        Lr4 lp1, hp1, lp2, hp2, apL_lp, apL_hp;           // wet crossover; AP(xhi) on the low band = LP + HP at xhi
        Lr4 dlp1, dhp1, dlp2, dhp2, dapL_lp, dapL_hp;       // dry path: the same crossover (incl. the AP), summed untouched
        void clear() noexcept
        {
            for (Lr4* f : { &lp1, &hp1, &lp2, &hp2, &apL_lp, &apL_hp, &dlp1, &dhp1, &dlp2, &dhp2, &dapL_lp, &dapL_hp }) f->clear();
        }
    };

    static Biquad butter (double fs, double f, bool high)
    {
        const double w = 2.0 * 3.14159265358979323846 * f / fs, cw = std::cos (w), sw = std::sin (w);
        const double q = 0.70710678118654752440, al = sw / (2.0 * q), a0 = 1.0 + al;
        Biquad bq;
        if (high) { bq.b0 = (1 + cw) / 2; bq.b1 = -(1 + cw); bq.b2 = (1 + cw) / 2; }
        else      { bq.b0 = (1 - cw) / 2; bq.b1 = 1 - cw;    bq.b2 = (1 - cw) / 2; }
        bq.b0 /= a0; bq.b1 /= a0; bq.b2 /= a0; bq.a1 = -2 * cw / a0; bq.a2 = (1 - al) / a0;
        return bq;
    }

    /** Coefficients for the current crossover frequencies; the filter states are kept (a moving crossover glides). */
    void designFilters() noexcept
    {
        const Biquad lL = butter (fs, sXoLo, false), hL = butter (fs, sXoLo, true);
        const Biquad lH = butter (fs, sXoHi, false), hH = butter (fs, sXoHi, true);
        for (auto& c : ch)
        {
            c.lp1.set (lL); c.hp1.set (hL); c.lp2.set (lH); c.hp2.set (hH); c.apL_lp.set (lH); c.apL_hp.set (hH);
            c.dlp1.set (lL); c.dhp1.set (hL); c.dlp2.set (lH); c.dhp2.set (hH); c.dapL_lp.set (lH); c.dapL_hp.set (hH);
        }
    }

    void glideXo() noexcept
    {
        bool moved = false;
        auto g = [this, &moved] (double& s, double t, double& sl)
        {
            if (s == t) return;
            if (sl == 0.0) sl = std::log (s);
            const double lt = std::log (t);
            sl += (lt - sl) * xoCoef;
            if (std::abs (lt - sl) < 1.0e-5) { s = t; sl = 0.0; } else s = std::exp (sl);
            moved = true;
        };
        g (sXoLo, tXoLo, lXoLo); g (sXoHi, tXoHi, lXoHi);
        if (moved) designFilters();
    }

    /** The clean band FIR: an Engine at -60 dB (linear to < -120 dB) answers an impulse; taps above 1e-7 of the peak. */
    void measureCleanFir()
    {
        Engine& e = firEng;
        e.prepare (fs, 1, 2);
        Params dp; dp.driveDb = 0.0f; dp.character = kCharacter; dp.toneDb = 0.0f; dp.ceilingDb = 0.0f; dp.mix = 1.0f; dp.autoGain = false; dp.in = true;
        e.setParams (dp); e.reset();
        constexpr int N = 256;
        double hres[N]; double peak = 0.0;
        for (int i = 0; i < N; ++i)
        {
            float a = i == 0 ? 1.0e-3f : 0.0f, b = a;
            float* p[2] = { &a, &b };
            e.process (p, 2, 1);
            hres[i] = (double) a * 1.0e3; peak = std::max (peak, std::abs (hres[i]));
        }
        int k0 = 0, k1 = N - 1;
        while (k0 < N && std::abs (hres[k0]) < 1.0e-7 * peak) ++k0;
        while (k1 > k0 && std::abs (hres[k1]) < 1.0e-7 * peak) --k1;
        firK0 = k0; firLen = k1 - k0 + 1;
        hist = std::max (k1, kLat);
        firLenPad = (firLen + 3) & ~3;
        firRev.assign ((size_t) firLenPad, 0.0f);
        for (int j = 0; j < firLen; ++j) firRev[(size_t) j] = (float) hres[k1 - j];   // reversed: dot with x[i - k1 .. i - k0]
    }
    /** clean band at chunk sample i (raw buffer holds hist samples of history before index hist). */
    inline float cleanAt (const float* r, int i) const noexcept
    {
        const float* x = r + hist + i - (firK0 + firLen - 1);
        const float* h = firRev.data();
        float a0 = 0.0f, a1 = 0.0f, a2 = 0.0f, a3 = 0.0f;   // four partial sums: vectorises (taps padded to 4 with zeros)
        for (int j = 0; j < firLenPad; j += 4)
        {
            a0 += h[j] * x[j]; a1 += h[j + 1] * x[j + 1]; a2 += h[j + 2] * x[j + 2]; a3 += h[j + 3] * x[j + 3];
        }
        return (a0 + a1) + (a2 + a3);
    }

    void designTpFir()
    {
        // 4x interpolation for peak detection only: windowed sinc, 8 taps per phase (phase 0 = the sample itself).
        for (int p = 0; p < kTpPhases; ++p)
        {
            double sum = 0;
            for (int k = 0; k < kTpTaps; ++k)
            {
                const double t = (double) (k - kTpTaps / 2 + 1) - (double) p / kTpPhases;   // taps around the point
                const double s = std::abs (t) < 1e-12 ? 1.0 : std::sin (3.14159265358979323846 * t) / (3.14159265358979323846 * t);
                const double wn = 0.5 + 0.5 * std::cos (3.14159265358979323846 * t / (kTpTaps / 2 + 0.5));
                tpFir[(size_t) p][(size_t) k] = (float) (s * wn); sum += s * wn;
            }
            for (int k = 0; k < kTpTaps; ++k) tpFir[(size_t) p][(size_t) k] = (float) (tpFir[(size_t) p][(size_t) k] / sum);
        }
    }

    void startTypes() noexcept
    {
        for (int b = 0; b < kBands; ++b)
        {
            if (wConT[b] > 0.0f && ! runC[b]) { con[b].reset(); ec[b] = es[b] = 0.0; runC[b] = true; preroll[b] = kPreroll; }
            if (wConT[b] < 1.0f && ! runK[b]) { eng[b].reset(); runK[b] = true; preroll[b] = kPreroll; }
        }
    }
    void stopTypes() noexcept
    {
        for (int b = 0; b < kBands; ++b)
        {
            if (wCon[b] == 0.0f && wConT[b] == 0.0f) runC[b] = false;
            if (wCon[b] == 1.0f && wConT[b] == 1.0f) runK[b] = false;
        }
    }

    void processChunk (float* const* io, int nCh, int off, int len) noexcept
    {
        for (int b = 0; b < kBands; ++b) trim[b] += (trimTarget[b] - trim[b]) * std::min (1.0f, smoothCoef * (float) len);
        startTypes();
        const bool dynOn = sDyn != 0.0f || tDyn != 0.0f;

        // 1. Per sample: IN, crossover glide, split into bands (CLASSIC: with the heat pre-gain), the dry path, drives.
        float p0 = pre[0], p1 = pre[1], p2 = pre[2];
        for (int i = 0; i < len; ++i)
        {
            glide (sIn, tIn, smoothCoef);
            if (sXoLo != tXoLo || sXoHi != tXoHi) glideXo();
            p0 += (preTarget[0] - p0) * smoothCoef; p1 += (preTarget[1] - p1) * smoothCoef; p2 += (preTarget[2] - p2) * smoothCoef;
            if (dynOn) glide (sDyn, tDyn, smoothCoef);
            for (int c = 0; c < nCh; ++c)
            {
                Chan& s = ch[(size_t) c];
                const float xin = io[c][off + i];
                const double v = (double) (sIn == 1.0f ? xin : xin * sIn);
                const double lo = s.lp1.run (v), rest = s.hp1.run (v);
                const double mi = s.lp2.run (rest), hi = s.hp2.run (rest);
                const double loA = s.apL_lp.run (lo) + s.apL_hp.run (lo);
                raw[0][(size_t) c][(size_t) (hist + i)] = (float) loA;
                raw[1][(size_t) c][(size_t) (hist + i)] = (float) mi;
                raw[2][(size_t) c][(size_t) (hist + i)] = (float) hi;
                band[0][(size_t) c][(size_t) i] = (float) loA * p0; band[1][(size_t) c][(size_t) i] = (float) mi * p1; band[2][(size_t) c][(size_t) i] = (float) hi * p2;
                const double dlo = s.dlp1.run (v), drest = s.dhp1.run (v);
                dryBuf[(size_t) c][(size_t) i] = (float) ((s.dapL_lp.run (dlo) + s.dapL_hp.run (dlo) + s.dlp2.run (drest) + s.dhp2.run (drest)) * kDryScale);
                // glow: band level after the heat drive (dBFS of the drive-scaled band)
                if (c == 0)
                {
                    const float g0 = (float) loA * glowGain[0], g1 = (float) mi * glowGain[1], g2 = (float) hi * glowGain[2];
                    const float q[3] = { g0 * g0, g1 * g1, g2 * g2 };
                    for (int k = 0; k < 3; ++k) gms[k] += (q[k] - gms[k]) * (q[k] > gms[k] ? glowCoef : glowRelCoef);
                }
            }
            for (int b = 0; b < kBands; ++b)
            {
                const float rl = raw[b][0][(size_t) (hist + i)], rr = nCh > 1 ? raw[b][1][(size_t) (hist + i)] : rl;
                // DYN: transient = fast envelope over slow envelope (stereo-linked, 0 .. 12 dB); drive x ratio^dyn.
                float dg = 1.0f;
                {
                    const double lev = std::max (std::abs (rl), std::abs (rr));
                    envF[b] += (lev - envF[b]) * (lev > envF[b] ? dynFa : dynFr);
                    envS[b] += (lev - envS[b]) * (lev > envS[b] ? dynSa : dynSr);
                    if (sDyn != 0.0f)
                    {
                        const double r = std::clamp ((envF[b] + 1.0e-9) / (envS[b] + 1.0e-9), 1.0, 4.0);
                        dg = (float) std::exp ((double) sDyn * std::log (r));
                    }
                }
                if (dg != 1.0f) for (int c = 0; c < nCh; ++c) band[(size_t) b][(size_t) c][(size_t) i] *= dg;
                dynDel[b][(size_t) i] = dynLine[b][(size_t) dynPos];      // the gain that went in kLat samples ago
                dynLine[b][(size_t) dynPos] = dg;
                glide (conDrive[b], conDriveT[b], smoothCoef);
                const float d = conDrive[b] * dg;
                gPad[b][(size_t) i] = std::min (d, 1.0f); gAmp[b][(size_t) i] = std::max (d, 1.0f);
                dDel[b][(size_t) i] = dLine[b][(size_t) dynPos];          // CONSOLE T2: the drive this output went in with
                dLine[b][(size_t) dynPos] = d;
                // VU: the band as it enters its stage (after IN and drive)
                const float dv = (wConT[b] > 0.5f ? d : glowGain[b] * dg);
                vuE[b] += (0.5 * ((double) rl * rl + (double) rr * rr) * (double) dv * dv - vuE[b]) * vuCoef;
            }
            if (++dynPos == kLat) dynPos = 0;
        }
        pre[0] = p0; pre[1] = p1; pre[2] = p2;
        for (int b = 0; b < kBands; ++b)
        {
            const float rmsDb = 10.0f * std::log10 (gms[b] + 1e-20f);
            glow[(size_t) b] = std::clamp ((rmsDb + 40.0f) / 34.0f, 0.0f, 1.0f);   // -40 dB = dark, -6 dB = white hot (was -18/18: a drum loop at the default heat stayed dark)
            vuOut[b] = (float) (10.0 * std::log10 (vuE[b] + 1.0e-12));
        }

        // 2. Each band through its type (both while a TYPE change fades); the dry path through its -60 dB engine.
        for (int b = 0; b < kBands; ++b)
        {
            if (runK[b])
            {
                float* ptrs[Engine::kMaxChannels] = { band[(size_t) b][0].data(), band[(size_t) b][1].data() };
                eng[(size_t) b].process (ptrs, nCh, len);
            }
            if (runC[b])
            {
                const float* in[2] = { raw[(size_t) b][0].data() + hist, raw[(size_t) b][1].data() + hist };
                float* out[2] = { conOut[(size_t) b][0].data(), conOut[(size_t) b][1].data() };
                con[(size_t) b].process (in, out, nCh, len, gPad[b].data(), gAmp[b].data());
            }
        }
        // The dry path goes through an engine of its own at -60 dB, where the shaper is linear (THD < -120 dB):
        // the same ADAA filtering and fractional delay as the wet bands (3/16 sample, -0.12 dB at 20 kHz), so
        // dry/wet mixes without comb filtering (N2).
        {
            float* ptrs[Engine::kMaxChannels] = { dryBuf[0].data(), dryBuf[1].data() };
            dryEng.process (ptrs, nCh, len);
        }

        // 3. Per band: type output, auto, BMIX, LVL, BYP; sum, mix with the delayed dry (or SOLO), OUT, limit.
        const float maxG = std::pow (10.0f, kAutoMaxDb / 20.0f);
        for (int i = 0; i < len; ++i)
        {
            sMix += (tMix - sMix) * smoothCoef;
            glide (sOut, tOut, smoothCoef);
            glide (sAutoC, tAutoC, smoothCoef);
            bool anyMute = false;
            float wb[kBands][Engine::kMaxChannels], cl[kBands][Engine::kMaxChannels];
            for (int b = 0; b < kBands; ++b)
            {
                ramp (aud[b], audT[b], rampStep); ramp (bypS[b], bypT[b], rampStep);
                glide (bmixS[b], bmixT[b], smoothCoef); glide (lvlS[b], lvlT[b], smoothCoef);
                glide (offG[b], offTarget[b], smoothCoef); glide (conTrim[b], conTrimT[b], smoothCoef);
                if (preroll[b] > 0) --preroll[b]; else ramp (wCon[b], wConT[b], typeStep);
                anyMute |= aud[b] != 1.0f;
            }
            for (int b = 0; b < kBands; ++b)
            {
                const float* r0 = raw[b][0].data(); const float* r1 = raw[b][nCh > 1 ? 1 : 0].data();
                const int di = hist + i - kLat;            // the band as it entered, lined up (integer) with the stage output
                const double cin = 0.5 * ((double) r0[di] * r0[di] + (double) r1[di] * r1[di]);
                // The clean band (FIR = the stage's linear response): for BMIX / BYP / SOLO, and for CONSOLE loudness,
                // where it must line up with the stage output to the sample fraction (an integer delay made the
                // programme gain move on an impulse: N1 -0.37 .. +0.35 dB, 2026-12-05).
                const bool needClean = bmixS[b] != 1.0f || bypS[b] != 0.0f || anyMute || runC[b];
                if (needClean) for (int c = 0; c < nCh; ++c) cl[b][c] = cleanAt (raw[(size_t) b][(size_t) c].data(), i);
                else for (int c = 0; c < nCh; ++c) cl[b][c] = 0.0f;
                // CONSOLE loudness: static trim x programme correction sqrt (E clean / E processed), stereo-linked.
                float gC = 1.0f;
                if (runC[b])
                {
                    for (int c = 0; c < nCh; ++c)
                        conOut[b][(size_t) c][(size_t) i] = con[b].post (c, conOut[b][(size_t) c][(size_t) i], cl[b][c], (double) dDel[b][(size_t) i]);
                    const double ccl = 0.5 * ((double) cl[b][0] * cl[b][0] + (double) cl[b][nCh - 1] * cl[b][nCh - 1]);
                    const float o0 = conOut[b][0][(size_t) i], o1 = conOut[b][nCh > 1 ? 1 : 0][(size_t) i];
                    const double sp = 0.5 * ((double) o0 * o0 + (double) o1 * o1);
                    const double gs = conTrim[b];
                    ec[b] += (ccl - ec[b]) * autoCoef;
                    es[b] += (sp * gs * gs - es[b]) * autoCoef;
                    float gp = 1.0f;
                    if (progAuto) gp = std::clamp ((float) std::sqrt ((ec[b] + 1.0e-12) / (es[b] + 1.0e-12)), 1.0f / maxG, maxG);
                    gC = 1.0f + sAutoC * ((float) gs * gp - 1.0f);
                    if (wConT[b] > 0.5f) { drIn[b] += (ccl - drIn[b]) * drCoef; drOut[b] += (sp - drOut[b]) * drCoef; }
                }
                for (int c = 0; c < nCh; ++c)
                {
                    float wK = 0.0f, wC = 0.0f;
                    if (runK[b])
                    {
                        wK = band[(size_t) b][(size_t) c][(size_t) i] / postGain (b);
                        if (dynOn) wK /= dynDel[b][(size_t) i];
                        if (offG[b] != 1.0f) wK *= offG[b];
                    }
                    if (runC[b]) wC = conOut[(size_t) b][(size_t) c][(size_t) i] * gC;
                    float w = ! runC[b] ? wK : (! runK[b] ? wC : wK + wCon[b] * (wC - wK));
                    const float cv = cl[b][c];
                    if (bmixS[b] != 1.0f) w = cv + bmixS[b] * (w - cv);
                    if (lvlS[b] != 1.0f) w *= lvlS[b];
                    if (bypS[b] != 0.0f) w += bypS[b] * (cv - w);
                    wb[b][c] = w;
                }
                if (runK[b] && wConT[b] < 0.5f)
                {
                    const float o0 = band[b][0][(size_t) i], o1 = band[b][nCh > 1 ? 1 : 0][(size_t) i];
                    const double gl = (double) pre[b] * clsLinGain[b] * (dynOn ? dynDel[b][(size_t) i] : 1.0f);
                    drIn[b] += (cin - drIn[b]) * drCoef;
                    drOut[b] += (0.5 * ((double) o0 * o0 + (double) o1 * o1) / (gl * gl) - drOut[b]) * drCoef;
                }
            }
            float out[Engine::kMaxChannels] = { 0, 0 };
            for (int c = 0; c < nCh; ++c)
            {
                if (! anyMute)
                {
                    const float wet = wb[0][c] + wb[1][c] + wb[2][c];
                    const float dry = dryBuf[(size_t) c][(size_t) i] * (1.0f / kDryScale);
                    out[c] = dry + sMix * (wet - dry);
                }
                else
                {
                    float acc = 0.0f;
                    for (int b = 0; b < kBands; ++b) acc += aud[b] * (cl[b][c] + sMix * (wb[b][c] - cl[b][c]));
                    out[c] = acc;
                }
                if (sOut != 1.0f) out[c] *= sOut;
            }
            limit (out, nCh);
            for (int c = 0; c < nCh; ++c) io[c][off + i] = out[c];
        }
        for (int b = 0; b < kBands; ++b)
        {
            drOutDb[b] = (float) std::max (0.0, 10.0 * std::log10 ((drIn[b] + 1.0e-12) / (drOut[b] + 1.0e-12)));
            for (auto& v : raw[b]) std::copy (v.begin() + len, v.begin() + len + hist, v.begin());   // keep the history
        }
        stopTypes();
    }

    // The pre-gain of a band, as it was when the sample now leaving its engine went in. The pre-gain is smoothed
    // over 20 ms and the engine latency is ~1 ms, so the current value is used; the error is bounded by one
    // latency's worth of smoothing and is zero once a heat move has settled.
    inline float postGain (int b) const noexcept { return pre[b] / trim[b]; }

    void limit (float* s, int nCh) noexcept
    {
        // Detection: 4x interpolated peak of the sample kTpDelay back (its neighbours are in hist_).
        hist_[(size_t) histPos] = { s[0], nCh > 1 ? s[1] : s[0] };
        const int newest = histPos;
        if (++histPos == kTpTaps) histPos = 0;
        float peak = 0.0f;
        for (int c = 0; c < nCh; ++c)
            for (int p = 0; p < kTpPhases; ++p)
            {
                float acc = 0.0f;
                for (int k = 0; k < kTpTaps; ++k)
                {
                    const int idx = (newest - k + kTpTaps) % kTpTaps;      // hist_[newest - k] = x[n - k]
                    acc += tpFir[(size_t) p][(size_t) (kTpTaps - 1 - k)] * hist_[(size_t) idx][(size_t) c];
                }
                peak = std::max (peak, std::abs (acc));
            }
        const float ceil = kCeilLin;
        const float r = peak > ceil ? ceil / peak : 1.0f;

        // The audio sample that peak belongs to: x[n - kTpDelay + 1] .. use a delay line of kTpDelay for the audio.
        float a[Engine::kMaxChannels];
        for (int c = 0; c < nCh; ++c) { a[c] = aLine[(size_t) c][(size_t) aPos]; aLine[(size_t) c][(size_t) aPos] = s[c]; }
        if (++aPos == kTpDelay) aPos = 0;

        // Sliding minimum over kLook, release, boxcar over kLook; the audio is delayed by kLook - 1.
        rLine[(size_t) rPos] = r;
        float h = 1.0f;
        for (int k = 0; k < kLook; ++k) h = std::min (h, rLine[(size_t) k]);
        hRel = h < hRel ? h : hRel + (h - hRel) * relCoef;
        boxSum += (double) hRel - (double) boxLine[(size_t) rPos];
        boxLine[(size_t) rPos] = hRel;
        const float g = (float) (boxSum / (double) kLook);
        // Audio delayed by kLook - 1: the sample whose peak entered rLine kLook - 1 samples ago leaves now,
        // when the boxcar window covers exactly the kLook held-minimum values that start at it.
        for (int c = 0; c < nCh; ++c)
        {
            const float delayed = audDelay[(size_t) c][(size_t) audPos];
            audDelay[(size_t) c][(size_t) audPos] = a[c];
            s[c] = std::clamp (delayed * std::min (g, 1.0f), -ceil, ceil);
        }
        if (++audPos == kLook - 1) audPos = 0;
        if (++rPos == kLook) rPos = 0;
    }

    static constexpr float kDryScale = 0.001f;
    static constexpr float kCeilLin = 0.89125093813f * 0.994f;   // -1 dBTP minus 0.05 dB margin

    double fs = 48000.0;
    int maxBlk = 512, numCh = 2;
    std::array<Engine, kBands> eng;
    std::array<Console, kBands> con;
    std::array<std::array<std::vector<float>, Engine::kMaxChannels>, kBands> band, conOut, raw;
    std::array<std::vector<float>, Engine::kMaxChannels> dryBuf, monoScratch;
    std::vector<float> gPad[kBands], gAmp[kBands], dynDel[kBands], dDel[kBands];
    Engine dryEng, firEng;
    std::array<Chan, Engine::kMaxChannels> ch {};
    float preTarget[kBands] { 1, 1, 1 }, pre[kBands] { 1, 1, 1 }, trimTarget[kBands] { 1, 1, 1 }, trim[kBands] { 1, 1, 1 }, glowGain[kBands] { 1, 1, 1 };
    float offTarget[kBands] { 1, 1, 1 }, offG[kBands] { 1, 1, 1 }, clsLinGain[kBands] { 1, 1, 1 };
    float conDriveT[kBands] { 1, 1, 1 }, conDrive[kBands] { 1, 1, 1 }, conTrimT[kBands] { 1, 1, 1 }, conTrim[kBands] { 1, 1, 1 };
    float wConT[kBands] { 1, 1, 1 }, wCon[kBands] { 1, 1, 1 };
    bool runC[kBands] { true, true, true }, runK[kBands] { false, false, false };
    int preroll[kBands] { 0, 0, 0 };
    float bmixT[kBands] { 1, 1, 1 }, bmixS[kBands] { 1, 1, 1 }, lvlT[kBands] { 1, 1, 1 }, lvlS[kBands] { 1, 1, 1 };
    float bypT[kBands] {}, bypS[kBands] {}, audT[kBands] { 1, 1, 1 }, aud[kBands] { 1, 1, 1 };
    float tAutoC = 1.0f, sAutoC = 1.0f, tIn = 1.0f, sIn = 1.0f, tOut = 1.0f, sOut = 1.0f, tDyn = 0.0f, sDyn = 0.0f;
    double tXoLo = kXoLow, tXoHi = kXoHigh, sXoLo = kXoLow, sXoHi = kXoHigh, lXoLo = 0.0, lXoHi = 0.0;
    double ec[kBands] {}, es[kBands] {}, vuE[kBands] {}, drIn[kBands] {}, drOut[kBands] {};
    double envF[kBands] {}, envS[kBands] {};
    std::array<float, kLatency> dynLine[kBands], dLine[kBands];
    int dynPos = 0;
    float vuOut[kBands] { -120, -120, -120 }, drOutDb[kBands] {};
    std::vector<float> firRev;
    int firK0 = 0, firLen = 1, firLenPad = 4, hist = kLat;
    float gms[kBands] { 0, 0, 0 };
    std::array<float, kBands> glow {};
    float glowCoef = 0.0f, glowRelCoef = 0.0f, relCoef = 0.0f, smoothCoef = 0.0f, rampStep = 0.0f, typeStep = 0.0f;
    double xoCoef = 0.0, autoCoef = 0.0, vuCoef = 0.0, drCoef = 0.0, dynFa = 0, dynFr = 0, dynSa = 0, dynSr = 0;
    float tMix = 1.0f, sMix = 1.0f;
    bool first = true;
    std::array<std::array<float, kTpTaps>, kTpPhases> tpFir {};
    std::array<std::array<float, Engine::kMaxChannels>, kTpTaps> hist_ {};
    int histPos = 0;
    std::array<std::array<float, kTpDelay>, Engine::kMaxChannels> aLine {};
    int aPos = 0;
    std::array<float, kLook> rLine {}, boxLine {};
    std::array<std::array<float, kLook - 1>, Engine::kMaxChannels> audDelay {};
    int rPos = 0, audPos = 0;
    double boxSum = kLook;
    float hRel = 1.0f;
};
} // namespace kor
