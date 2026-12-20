// ALEV 2.0 CONSOLE stage: one band of a 1970s British class-A console channel (1073-type module), modelled from its
// published behaviour, not from a schematic. Plain C++17, no JUCE. Used by KorMultiband.h; see SPEC_V2.md section 6.
//
// Calibration: 1.0 (0 dBFS) = +22 dBu, so -18 dBFS = +4 dBu (operating level) and +4 dBFS = +26 dBu.
//
// Per channel (the same three half-band stages, pad and ADAA half-sample as kor::Engine, so the linear response and
// the latency (57 samples + the same fraction) are those of a CLASSIC band and of the dry path):
//
//   base rate: x * pad -> T1 input transformer -> / pad            (process)
//   8x:        * drive -> class-A line amp (ADAA-1) -> / drive      (process)
//   base rate: amp output minus its 3 Hz low-pass -> * drive' -> T2 -> / drive', + the clean band's 3 Hz low-pass   (post)
//   drive' = the drive as it was when the sample entered (latency-delayed by the caller), so T2 sees the amp level.
//
// The transformers run at the base rate (2026-12-05, speed): their gain 1 / (1 + m^2) follows the low-frequency flux
// only, so the product spreads a component by a few hundred Hz at most; at 8x they cost 1.8x a CLASSIC band.
//
//   pad = min (drive, 1), gain = max (drive, 1): below 0 dB the drive is a pad in front of the whole module (heat 0 is
//   clean); above 0 dB it is the amp's gain, after T1, as in the original (the gain switch sits after the input
//   transformer). T2 sees the amp output, which the amp's rails bound.
//
// Transformer: core flux phi = 2 pi * integral of v (leaky, 3 Hz), so |phi| = |v| / f: flux rises as frequency falls.
// The core takes a rate-independent backlash (play operator, width kHystW) for memory: m = (p + kHystK (phi - p)) / phiSat.
// Output v / (1 + m^2): a small m gives -v m^2, i.e. H3 ~ (V / f)^2 / 4; a large m collapses the coupling (core in
// saturation). Linear part = identity (no frequency-response change at any level where m is small).
//
// Class-A amp: k(s) = asymmetric clip with a quadratic knee (rails +kRailP / -kRailN, knee half-width kKneeW x rail),
// a(s) = k(s) + kAlpha k(s)^2 (the single-ended stage's H2 at low level). ADAA-1 with closed-form antiderivatives.
// The nonlinear residual a - linear is DC-blocked (5 Hz) before T2: coupling capacitor.
//
// Gates (tools/measure_v2.py C1..C4), calibration above: THD 1 kHz / 100 Hz at -18 dBFS <= 0.025 % / 0.05 %;
// at -2 dBFS THD(30) > THD(100) > THD(1k); 1 % THD at 1 kHz near +4 dBFS; H2 within 12 dB of H3 there.
#pragma once

#include "KorEngine.h"
#include <algorithm>
#include <cmath>

namespace kor
{
namespace console
{
static constexpr double kRailP = 1.90, kRailN = 2.30;   // FS units (+5.6 / +7.2 dBFS = +27.6 / +29.2 dBu)
static constexpr double kKneeW = 0.35;                   // knee half-width, fraction of the rail
static constexpr double kAlpha = 0.002;                  // H2 of the class-A stage at low level
static constexpr double kPhiSat = 0.19;                  // flux (V/Hz units) where the core's coupling halves
static constexpr double kHystW = 0.02 * kPhiSat;         // backlash width of the core
static constexpr double kHystK = 0.80;                   // reversible fraction of the flux
static constexpr double kLeakHz = 3.0, kDcHz = 3.0;   // DC estimate: 2nd-order low-pass, 3 Hz (was a 1st-order 5 Hz high-pass, see post())

struct Side
{
    double R, W, lo, hi, q, Khi, Ghi;
    constexpr Side (double rail) : R (rail), W (kKneeW * rail), lo (rail - kKneeW * rail), hi (rail + kKneeW * rail),
        q (1.0 / (4.0 * kKneeW * rail)), Khi (0), Ghi (0) {}
};

struct Curve
{
    Side p { kRailP }, n { kRailN };
    Curve() noexcept { fin (p); fin (n); }

    static void fin (Side& s) noexcept { s.Khi = Kpos (s, s.hi, false); s.Ghi = Gpos (s, s.hi, false); }

    // a >= 0
    static inline double kpos (const Side& s, double a) noexcept
    {
        if (a <= s.lo) return a;
        if (a >= s.hi) return s.R;
        const double t = a - s.lo;
        return a - t * t * s.q;
    }
    static inline double Kpos (const Side& s, double a, bool useHi = true) noexcept
    {
        if (a <= s.lo) return 0.5 * a * a;
        if (useHi && a >= s.hi) return s.Khi + s.R * (a - s.hi);
        const double t = a - s.lo;
        return 0.5 * a * a - s.q * t * t * t / 3.0;
    }
    static inline double Gpos (const Side& s, double a, bool useHi = true) noexcept
    {
        if (a <= s.lo) return a * a * a / 3.0;
        if (useHi && a >= s.hi) return s.Ghi + s.R * s.R * (a - s.hi);
        const double t = a - s.lo, A = s.lo, q = s.q, t2 = t * t, t3 = t2 * t;
        return A * A * A / 3.0 + A * A * t + t3 / 3.0 + q * q * t3 * t2 / 5.0 + A * t2 - (2.0 * A * q / 3.0) * t3 - 0.5 * q * t2 * t2;
    }
    inline double k (double s) const noexcept { return s >= 0.0 ? kpos (p, s) : -kpos (n, -s); }
    inline double f (double s) const noexcept { const double kk = k (s); return kk + kAlpha * kk * kk; }
    inline double F (double s) const noexcept   // antiderivative of f, F(0) = 0
    {
        return s >= 0.0 ? Kpos (p, s) + kAlpha * Gpos (p, s) : Kpos (n, -s) - kAlpha * Gpos (n, -s);
    }
};
} // namespace console

class Console
{
public:
    static constexpr int kMaxCh = Engine::kMaxChannels;
    static constexpr int latencySamples() noexcept { return Engine::latencySamples(); }

    void prepare (double sampleRate) noexcept
    {
        const double fsB = sampleRate > 0.0 ? sampleRate : 48000.0;   // transformers and DC blocker: base rate
        leak = std::exp (-2.0 * M_PI * console::kLeakHz / fsB);
        integ = 2.0 * M_PI / fsB;
        {   // 2nd-order Butterworth low-pass (RBJ) at kDcHz: the DC estimate (see post())
            const double w = 2.0 * M_PI * console::kDcHz / fsB, cw = std::cos (w), al = std::sin (w) / (2.0 * 0.70710678118654752440), a0 = 1.0 + al;
            hb0 = (1.0 - cw) / 2.0 / a0; hb1 = (1.0 - cw) / a0; hb2 = hb0; ha1 = -2.0 * cw / a0; ha2 = (1.0 - al) / a0;
        }
        reset();
    }

    void reset() noexcept
    {
        up1.reset(); up2.reset(); up3.reset(); down3.reset(); down2.reset(); down1.reset();
        for (int k = 0; k < kMaxCh; ++k) { pad[k] = 0.0f; st[k] = {}; }
    }

    /** in -> out (may alias), nCh 1 or 2 (mono runs the stereo path with a silent second channel): T1 and the amp.
        gPad[i], gAmp[i]: per base-rate sample, pad = min (drive, 1), amp gain = max (drive, 1). Then call post(). */
    void process (const float* const* in, float* const* out, int nCh, int n, const float* gPad, const float* gAmp) noexcept
    {
        const Engine::FlushDenormals ftz;
        for (int i = 0; i < n; ++i)
        {
            float v0 = in[0][i], v1 = nCh > 1 ? in[1][i] : 0.0f;
            v0 = std::isfinite (v0) ? std::clamp (v0, -100.0f, 100.0f) : 0.0f;
            v1 = std::isfinite (v1) ? std::clamp (v1, -100.0f, 100.0f) : 0.0f;
            const double gp = gPad[i], d = gp * (double) gAmp[i], inv = 1.0 / d;
            const float u0 = (float) (xformer (st[0].phi1, st[0].p1, (double) v0 * gp) / gp);
            const float u1 = (float) (xformer (st[1].phi1, st[1].p1, (double) v1 * gp) / gp);

            float a0_0, a1_0, a0_1, a1_1;
            up1.push2 (u0, u1, a0_0, a1_0, a0_1, a1_1);
            float w0[2], w1[2];
            for (int h = 0; h < 2; ++h)
            {
                float b0_0, b1_0, b0_1, b1_1;
                up2.push2 (h == 0 ? a0_0 : a1_0, h == 0 ? a0_1 : a1_1, b0_0, b1_0, b0_1, b1_1);
                float d0_0, d1_0, d0_1, d1_1, e0_0, e1_0, e0_1, e1_1;
                up3.push2 (b0_0, b0_1, d0_0, d1_0, d0_1, d1_1);
                up3.push2 (b1_0, b1_1, e0_0, e1_0, e0_1, e1_1);
                const float t0_0 = amp (st[0], d0_0, d, inv), t1_0 = amp (st[0], d1_0, d, inv);
                const float t0_1 = amp (st[1], d0_1, d, inv), t1_1 = amp (st[1], d1_1, d, inv);
                const float t2_0 = amp (st[0], e0_0, d, inv), t3_0 = amp (st[0], e1_0, d, inv);
                const float t2_1 = amp (st[1], e0_1, d, inv), t3_1 = amp (st[1], e1_1, d, inv);
                float q0_0, q0_1, q1_0, q1_1;
                down3.push2 (t0_0, t1_0, t0_1, t1_1, q0_0, q0_1);
                down3.push2 (t2_0, t3_0, t2_1, t3_1, q1_0, q1_1);
                down2.push2 (q0_0, q1_0, q0_1, q1_1, w0[h], w1[h]);
            }
            float z0, z1;
            down1.push2 (pad[0], w0[0], pad[1], w1[0], z0, z1);
            pad[0] = w0[1]; pad[1] = w1[1];
            out[0][i] = z0;
            if (nCh > 1) out[1][i] = z1;
        }
    }

    /** Base rate, per channel k, after process(): z = its output, clean = the band through the stage's linear response
        (the same FIR as the clean band), dDel = the drive (pad x gain) that z went in with. DC-blocks the amp's residual,
        then T2 at the amp's level. */
    inline float post (int k, float z, float clean, double dDel) noexcept
    {
        State& s = st[k];
        // The amp's DC (its asymmetry) is blocked; the clean band's own sub-3 Hz part is passed around the stage.
        //   LP = 2nd-order low-pass at kDcHz.  T2 gets (z - LP(z)) at the amp's level; LP(clean) is added after T2.
        // Linear: z = clean, so the output is clean - LP(clean) + LP(clean) = clean (T2 is identity at small flux).
        // 2026-12-20: before, the output was clean + HP1(z - clean) (1st order, 5 Hz), i.e. HP1(z) + (1 - HP1)(clean):
        // (1 - HP1) falls at only 6 dB/oct (-20 dB at 50 Hz), so at heavy drive, where z is small, that much of the
        // clean kick came through (x drive into T2 as well): the kick's dynamics returned past +31 dB (LOW-passed
        // drums crest 5.2 dB at +31 dB, 10.6 at +50; a 50 Hz sine at +50 dB came out 4x above the rails).
        // Now the leak is LP(clean): 12 dB/oct, -49 dB at 50 Hz.
        // 2026-12-20 (later): LP(clean) does not shrink with the drive, the stage output does (rail / drive): past ~+40 dB
        // the leak was again a large part of the output (drums crest 6.05 dB at +40, back up to 6.93 at +50). Above
        // kLeakKneeDb the leak is scaled by kneeLin / drive, so it stays the same fraction of the clipped output.
        // At or below kLeakKneeDb nothing changes (bit-identical); above it only the sub-3 Hz part of the clean band moves.
        const double lz = lpRun (s.hz, (double) z), lc = lpRun (s.hc, (double) clean);
        const double w = dDel > kLeakKneeLin ? kLeakKneeLin / dDel : 1.0;
        return (float) (xformer (s.phi2, s.p2, ((double) z - lz) * dDel) / dDel + lc * w);
    }

    struct State
    {
        double phi1 = 0, p1 = 0, phi2 = 0, p2 = 0;   // T1 / T2 flux and backlash
        double s1 = 0, F1 = 0;                       // ADAA memory
        double hz[2] {}, hc[2] {};                   // DC low-passes of the amp output and of the clean band (TDF-II)
    };

private:
    inline double lpRun (double (&zs)[2], double x) const noexcept
    {
        double y = hb0 * x + zs[0];
        zs[0] = hb1 * x - ha1 * y + zs[1];
        zs[1] = hb2 * x - ha2 * y;
        if (std::abs (zs[0]) < 1.0e-30) zs[0] = 0.0;
        if (std::abs (zs[1]) < 1.0e-30) zs[1] = 0.0;
        return y;
    }

    inline double xformer (double& phi, double& p, double v) const noexcept
    {
        phi = leak * phi + integ * v;
        p = std::clamp (p, phi - console::kHystW, phi + console::kHystW);
        const double m = (p + console::kHystK * (phi - p)) * (1.0 / console::kPhiSat);
        return v / (1.0 + m * m);
    }

    inline float amp (State& s, float in, double d, double inv) const noexcept
    {
        const double x = (double) in * d;
        const double dx = x - s.s1;
        const double Fx = curve.F (x);
        const double y = std::abs (dx) < 1.0e-6 ? curve.f (0.5 * (x + s.s1)) : (Fx - s.F1) / dx;
        s.s1 = x; s.F1 = Fx;
        return (float) (y * inv);
    }

    using Up1 = Engine::HbUp<kHbSide, kHbSide / 2, kHbCoef>;
    using Up2 = Engine::HbUp<kHb2Side, kHb2Side / 2, kHb2Coef>;
    using Up3 = Engine::HbUp<kHb3Side, kHb3Side / 2, kHb3Coef>;
    using Down1 = Engine::HbDown<kHbSide, kHbSide / 2, kHbCoef>;
    using Down2 = Engine::HbDown<kHb2Side, kHb2Side / 2, kHb2Coef>;
    using Down3 = Engine::HbDown<kHb3Side, kHb3Side / 2, kHb3Coef>;
    Up1 up1; Up2 up2; Up3 up3;
    Down3 down3; Down2 down2; Down1 down1;
    float pad[kMaxCh] {};
    State st[kMaxCh] {};
    console::Curve curve;
    static constexpr double kLeakKneeLin = 15.848931924611135;   // +24 dB, see post()
    double leak = 1.0, integ = 0.0, hb0 = 1.0, hb1 = 0.0, hb2 = 0.0, ha1 = 0.0, ha2 = 0.0;
};
} // namespace kor
