#pragma once
// HAVA engine 2 (1.1.0). The 1.0.x engine (YayEngine.h) stays as it is: a project saved by 1.0.x carries no
// "engine" number and keeps that sound; a new instance runs this one.
//
// What changed, measured with ~/SubverseLab/HAVA_yeni_arayuz/olcum (1.0.1 in brackets):
//   1. AIR wash without the comb. 1.0.x meant its tiny spring under the shelf to be bright (3 kHz high-pass,
//      13 kHz low-pass in the loop), but AirWash::reset() runs after setup() and wipes both filters, so it rings
//      full-band: a 0.15 s micro-room, coherent with the dry, that combs the AIR curve (5.0 dB peak to peak from
//      3 to 14 kHz, +0.7 dB at 1 kHz). Here the filters hold (4th-order high-pass at 3.5 kHz), the lanes are
//      11.3 / 13.7 ms with more diffusion, and the level is 0.5 instead of 1.5: 1.2 dB peak to peak.
//   2. Brightness without hardness. While a sung "s" stands out, the lift moves from the 9 kHz shelf to a shelf
//      of the same height from 15 kHz: its 5-10 kHz part goes, the air above stays, and the dry is never touched
//      (both are boosting shelves, so the blend is never below the dry). The detector hears the 6.5-11 kHz band
//      against the 1.5-5 kHz body (vowels, a snare's crack) and against its own last 0.4 s, so the "s" of a
//      voice moves it and a snare, hats or a steady bright mix do not. [1.0.1 lifted an "s" as much as the rest:
//      +1.9 dB on the loudest 2 % of sibilance; now +0.8 dB, with the air between them as before.]
//   3. Less aliasing from the safety guard. The output guard (soft above +3.5 dBFS, 1.98 ceiling, as 1.0.x) computes
//      its nonlinear part 2x oversampled (yay::Os2), so the knee's products mostly do not fold back; a last bound
//      holds the same ceiling. Below the knee nothing changes, sample for sample, with no latency.
//      [1.0.1 folds them straight back: tests/engine2_check guard_aliasing_13k.]
// Unchanged on purpose: the AIR shelf curve (9 kHz corner, AIR 10 = +6 dB at 11 kHz), the SHEEN spring tank
// (the owner's "glue, not a room" tail), MASTER SAFE (MID only, K-weighted auto-gain, -0.3 dBTP ceiling,
// latency 1.5 ms + 8), the meters and every control. The legacy KICK preamp of the AMFI rounds, never on the
// panel, is not in this engine.
#if defined (__clang__)
 #pragma clang diagnostic push
 #pragma clang diagnostic ignored "-Weverything"
#elif defined (__GNUC__)
 #pragma GCC diagnostic push
 #pragma GCC diagnostic ignored "-Wconversion"
 #pragma GCC diagnostic ignored "-Wsign-conversion"
 #pragma GCC diagnostic ignored "-Wfloat-equal"
 #pragma GCC diagnostic ignored "-Wshadow"
#endif
#include "YayEngine.h"   // the 1.0.x engine's parts (SpringTank, Os2, TpLimiter, KWeight, Biquad), verbatim
#if defined (__clang__)
 #pragma clang diagnostic pop
#elif defined (__GNUC__)
 #pragma GCC diagnostic pop
#endif

namespace hava2 {

using yay::Controls;
namespace d = yay::detail;

// AIR wash, second version: bright, short, diffuse; no comb on the dry.
class Wash {
public:
    static constexpr int kL = 2, kS = 32;
    void reset() {
        std::memset(buf_, 0, sizeof(buf_));
        std::memset(ap_, 0, sizeof(ap_));
        std::memset(fb_, 0, sizeof(fb_));
        // States only: the coefficients stay. (1.0.x's AirWash::reset() assigned fresh Biquads after setup(), which
        // wiped its 3 kHz high-pass and 13 kHz loop low-pass, so that wash rang full-band; that engine keeps it.)
        for (auto* b : {&hp_[0], &hp_[1], &lp_}) b->s1[0] = b->s1[1] = b->s2[0] = b->s2[1] = 0.0f;
        pos_ = 0;
    }
    void setup(double sr) {
        const float fs = float(sr);
        hp_[0].setHP(std::min(3500.0, 0.45 * sr), sr, 0.5411961001461970);   // 4th-order Butterworth
        hp_[1].setHP(std::min(3500.0, 0.45 * sr), sr, 1.3065629648763766);
        lp_.setLP(std::min(13000.0, 0.45 * sr), sr);
        for (int s = 0; s < kL; ++s) {
            const float mag = 1.0f - (1.0f - kA[s]) * (44100.0f / fs);
            a_[s] = -d::clampf(mag, 0.0f, 0.995f);
            D_[s] = std::max(4, int(std::lround(kMs[s] * 0.001f * fs)));
            g_[s] = std::pow(10.0f, -3.0f * float(D_[s]) / (kT60 * fs));
        }
        norm_ = std::sqrt(std::max(1e-6f, 1.0f - g_[0] * g_[0]));
    }
    void tick(float x, float& o0, float& o1) {
        const float h = hp_[1].run(hp_[0].run(x)) + 1e-20f;
        float v[kL] = {h, -h};
        for (int k = 0; k < kS; ++k)
            for (int s = 0; s < kL; ++s) {
                const float yy = a_[s] * v[s] + ap_[k][s];
                ap_[k][s] = v[s] - a_[s] * yy;
                v[s] = yy;
            }
        float t[kL];
        for (int s = 0; s < kL; ++s) {
            buf_[s][pos_] = v[s] + fb_[s];
            const float rd = buf_[s][(pos_ - D_[s]) & kMask];
            t[s] = lp_.run(rd, s);
            fb_[s] = g_[s] * t[s];
        }
        pos_ = (pos_ + 1) & kMask;
        o0 = norm_ * t[0];
        o1 = norm_ * t[1];
    }

private:
    static constexpr int kSize = 4096, kMask = kSize - 1;  // 21 ms at 192 kHz
    static constexpr float kMs[kL] = {11.3f, 13.7f};
    static constexpr float kA[kL] = {0.56f, 0.52f};
    static constexpr float kT60 = 0.15f;
    float buf_[kL][kSize]{};
    float ap_[kS][kL]{};
    float fb_[kL]{};
    float a_[kL]{}, g_[kL]{}, norm_ = 1.0f;
    int D_[kL]{4, 4};
    d::Biquad hp_[2], lp_;
    int pos_ = 0;
};

// The hardness detector: how far the 5-10 kHz band jumps out, above the whole signal and above its own recent level.
// Returns the gain for the LIFT (1 = full lift, down to 1 - kDepth on a hard "s").
class Harsh {
public:
    void setup(double sr) {
        fs_ = float(sr);
        bp_[0].setHP(std::min(kBandLoHz, 0.40 * sr), sr);
        bp_[1].setLP(std::min(kBandHiHz, 0.45 * sr), sr);
        ref_[0].setHP(1500.0, sr);
        ref_[1].setLP(std::min(5000.0, 0.45 * sr), sr);
        cA_ = coef(kFastAttackMs); cR_ = coef(40.0f); cGa_ = coef(0.6f); cGr_ = coef(60.0f);
        cSa_ = coef(kSlowAttackMs); cSr_ = coef(kSlowReleaseMs);
    }
    void reset() {
        for (auto* b : {&bp_[0], &bp_[1], &ref_[0], &ref_[1]}) b->s1[0] = b->s1[1] = b->s2[0] = b->s2[1] = 0.0f;
        eH_ = eA_ = eS_ = kFloor; g_ = 1.0f;
    }
    float tick(float x) {
        const float h = bp_[1].run(bp_[0].run(x)), a = ref_[1].run(ref_[0].run(x));
        const float h2 = h * h, a2 = a * a;
        eH_ += (h2 > eH_ ? cA_ : cR_) * (h2 - eH_);
        eA_ += (a2 > eA_ ? cA_ : cR_) * (a2 - eA_);
        eS_ += (eH_ > eS_ ? cSa_ : cSr_) * (eH_ - eS_);   // the band's usual level over the last 0.4 s
        float target = 1.0f;
        if (eH_ > kGate) {
            const float ratioDb = 10.0f * std::log10((eH_ + kFloor) / (eA_ + kFloor));   // "s" band re the 1.5-5 kHz body (vowels, snare crack)
            const float jumpDb = 10.0f * std::log10((eH_ + kFloor) / (eS_ + kFloor));    // band re its usual level
            lastRatioDb = ratioDb; lastJumpDb = jumpDb;
            const float excess = std::min(ratioDb - kRatioThrDb, jumpDb - kJumpThrDb);
            target = 1.0f - kDepth * d::clampf(excess / kRangeDb, 0.0f, 1.0f);
        }
        g_ += (target < g_ ? cGa_ : cGr_) * (target - g_);
        return g_;
    }
    float gain() const { return g_; }
    float lastRatioDb = -100.0f, lastJumpDb = -100.0f;   // the detector's last reading (tests)

private:
    static constexpr float kFloor = 1e-12f, kGate = 1e-8f;   // -80 dBFS: below it nothing is hard
    // The "s" band. A sung "s" is flat from 5 to 12 kHz; a snare's crack sits at 2-8 kHz and falls 10 dB by 9 kHz
    // (measured on the owner's Diplomat mix), so a band from 6.5 kHz hears the "s" and lets the snare through.
    static constexpr double kBandLoHz = 6500.0, kBandHiHz = 11000.0;
#ifndef HAVA2_TUNE
    static constexpr float kRatioThrDb = 1.0f, kJumpThrDb = 3.0f, kRangeDb = 3.0f, kDepth = 1.0f;
    static constexpr float kSlowAttackMs = 400.0f, kSlowReleaseMs = 400.0f, kFastAttackMs = 5.0f;
#else
    float kRatioThrDb = 1.0f, kJumpThrDb = 3.0f, kRangeDb = 3.0f, kDepth = 1.0f;
    float kSlowAttackMs = 400.0f, kSlowReleaseMs = 400.0f, kFastAttackMs = 5.0f;
public:
    void tune(float r, float j, float rg, float dp, float sa, float sr, float fa) { kRatioThrDb = r; kJumpThrDb = j; kRangeDb = rg; kDepth = dp; kSlowAttackMs = sa; kSlowReleaseMs = sr; cSa_ = coef(sa); cSr_ = coef(sr); cA_ = coef(fa); }
private:
#endif
    float coef(float ms) const { return 1.0f - std::exp(-1.0f / (0.001f * ms * fs_)); }
    d::Biquad bp_[2], ref_[2];
    float fs_ = 48000.0f;
    float cA_ = 0, cR_ = 0, cSa_ = 0, cSr_ = 0, cGa_ = 0, cGr_ = 0;
    float eH_ = kFloor, eA_ = kFloor, eS_ = kFloor, g_ = 1.0f;
};

class Engine {
public:
    void prepare(double sr) {
        sr_ = sr;
        kwIn_.setup(sr);
        kwOut_.setup(sr);
        wash_.setup(sr);
        harsh_.setup(sr);
        osGuard_.setup(sr);
        lim_.setup(sr, kCeilDb);
        airCalAir_ = -1.0f;
        reset();
    }
    void reset() {
        tank_.reset();
        wash_.reset();
        harsh_.reset();
        osGuard_.reset();
        lim_.reset();
        airLiftDb_ = 0.0f; sheenDb_[0] = sheenDb_[1] = -120.0f;
        for (auto* b : {&airShelf_, &airShelfHi_, &tankHp_, &mtrPre_, &mtrPost_}) { b->s1[0] = b->s1[1] = b->s2[0] = b->s2[1] = 0.0f; }
        kwIn_.reset();
        kwOut_.reset();
        pIn_ = pOut_ = kAgPrior;
        agG_ = 1.0f;
        harshMin_ = 1.0f;
    }

    int latency(bool masterSafe) const { return masterSafe ? lim_.latency() : 0; }
    int latency() const { return latency(lastSafe_); }
    float autoGainDb() const { return 20.0f * std::log10(std::max(1e-9f, agG_)); }
    float airLiftDb() const { return airLiftDb_; }
    float sheenLevelDb(int ch) const { return sheenDb_[ch & 1]; }
    /** How far the lift was pulled back in the last block, dB (0 = full lift). For the panel and the tests. */
#ifdef HAVA2_TUNE
    void tuneHarsh(float r, float j, float rg, float dp, float sa, float sr, float fa) { harsh_.tune(r, j, rg, dp, sa, sr, fa); }
#endif
    float liftDuckDb() const { return 20.0f * std::log10(std::max(1e-3f, harshMin_)); }

    void process(float* l, float* r, int n, const Controls& c) {
        using d::clampf;
        const bool safe = c.masterSafe;
        lastSafe_ = safe;
        const float tankAmt = kSheenToTank * clampf(c.sheen, 0.0f, 1.0f);
        const float air = clampf(c.air, 0.0f, 1.0f);
        const float outDb = clampf(c.output, -12.0f, 12.0f);
        const bool colour = !c.bypass && (tankAmt > 0.0f || air > 0.0f);
        harshMin_ = 1.0f;
        if (!colour) { airLiftDb_ = 0.0f; sheenDb_[0] = sheenDb_[1] = -120.0f; }
        if (!colour && (c.bypass || outDb == 0.0f)) {
            if (!safe) return;  // bit-exact dry, zero latency
            for (int i = 0; i < n; ++i) { const float L = l[i], R = r[i]; lim_.tick(L, R, 0.5f * (L + R), 0.5f * (L - R), false, l[i], r[i]); }
            return;
        }
        const float og = std::pow(10.0f, outDb / 20.0f);
        if (!colour) {  // OUTPUT only
            for (int i = 0; i < n; ++i) {
                if (!safe) { l[i] *= og; r[i] *= og; continue; }
                const float L = og * l[i], R = og * r[i];
                lim_.tick(L, R, 0.5f * (L + R), 0.5f * (L - R), true, l[i], r[i]);
            }
            return;
        }
        const float colG = tankAmt >= 0.5f ? 1.0f : 2.0f * tankAmt;
        const bool tankOn = tankAmt > 0.0f;
        if (tankOn) { tank_.setup(c, sr_, colG); tankHp_.setHP(clampf(c.lowcut, 20.0f, 300.0f), sr_); }
        const bool airOn = air > 0.0f;
        if (airOn) calibrateAir(air);
        const float washG = kWashMax * air * kWashGain;
        meterBegin(airOn);

        if (!safe) {
            for (int i = 0; i < n; ++i) {
                float o0 = l[i], o1 = r[i];
                if (tankOn) {
                    float wl, wr;
                    tank_.tick(tankHp_.run(0.5f * (o0 + o1)), wl, wr);
                    o0 += wl;
                    o1 += wr;
                    mES_[0] += double(wl) * wl; mES_[1] += double(wr) * wr;
                }
                if (airOn) {
                    const float mid = 0.5f * (o0 + o1);
                    const float pm = mtrPre_.run(mid);
                    const float g = harsh_.tick(mid);
                    harshMin_ = std::min(harshMin_, g);
                    float w0, w1;
                    wash_.tick(mid, w0, w1);
                    o0 += lift(o0, g, 0) + g * washG * w0;
                    o1 += lift(o1, g, 1) + g * washG * w1;
                    const float qm = mtrPost_.run(0.5f * (o0 + o1));
                    mEPre_ += double(pm) * pm; mEPost_ += double(qm) * qm;
                }
                l[i] = og * guard(o0, 0);
                r[i] = og * guard(o1, 1);
            }
            meterEnd(n, airOn, tankOn);
            return;
        }

        // MASTER SAFE: mid/side, processing on MID only, auto-gain, -0.3 dBTP ceiling (as 1.0.x)
        const float fs = float(sr_);
        const float cAg = 1.0f - std::exp(-1.0f / (kAgSeconds * fs));
        const float cG = 1.0f - std::exp(-1.0f / (0.020f * fs));
        for (int i = 0; i < n; ++i) {
            const float L = l[i], R = r[i];
            const float M = 0.5f * (L + R), S = 0.5f * (L - R);
            float m = M;
            if (tankOn) {
                float wl, wr;
                tank_.tick(tankHp_.run(m), wl, wr);
                m += 0.5f * (wl + wr);
                mES_[0] += double(wl) * wl; mES_[1] += double(wr) * wr;
            }
            if (airOn) {
                const float pm = mtrPre_.run(m);
                const float g = harsh_.tick(m);
                harshMin_ = std::min(harshMin_, g);
                float w0, w1;
                wash_.tick(m, w0, w1);
                m += lift(m, g, 0) + g * washG * 0.5f * (w0 + w1);
                const float qm = mtrPost_.run(m);
                mEPre_ += double(pm) * pm; mEPost_ += double(qm) * qm;
            }
            const float ki = kwIn_.run(M), ko = kwOut_.run(m);
            pIn_ += cAg * (ki * ki - pIn_);
            pOut_ += cAg * (ko * ko - pOut_);
            const float gt = clampf(std::sqrt((pIn_ + 1e-12f) / (pOut_ + 1e-12f)), 0.25f, 4.0f);
            agG_ += cG * (gt - agG_);
            m *= agG_;
            const float mo = og * m, so = og * S;
            lim_.tick(mo + so, mo - so, mo, so, true, l[i], r[i]);
        }
        meterEnd(n, airOn, tankOn);
    }

private:
    static constexpr float kSheenToTank = 0.30f;
    static constexpr float kWashMax = 0.15f;
    static constexpr float kWashGain = 0.5f;          // 1.0.x: 1.5 (and unfiltered); 0.5 keeps the comb under 1.3 dB p-p
    static constexpr float kAirDbAt11k = 6.0f;
    static constexpr double kAirCornerHz = 9000.0;
    static constexpr float kAgSeconds = 1.5f;
    static constexpr float kAgPrior = 1e-5f;
    static constexpr float kCeilDb = -0.4f;
    static constexpr float kGuardKnee = 1.5f, kGuardRoom = 0.48f, kBoundKnee = 1.85f, kBoundRoom = 0.13f;
    static constexpr double kHiCornerHz = 15000.0;   // the shelf a hard "s" moves to: the same plateau, from higher up

    // The AIR lift at duck gain g: g = 1 is the 1.0.x shelf (corner 9 kHz), g -> 0 the same plateau from 15 kHz,
    // so the 5-10 kHz part of the lift goes and the air above stays. Both are boosting shelves of the same
    // family, so the blend never drops below the dry at any frequency.
    float lift(float x, float g, int ch) {
        const float a = airShelf_.run(x, ch) - x, b = airShelfHi_.run(x, ch) - x;
        return b + g * (a - b);
    }

    yay::SpringTank tank_;
    Wash wash_;
    Harsh harsh_;
    yay::KWeight kwIn_, kwOut_;
    yay::Os2 osGuard_;
    yay::TpLimiter lim_;
    d::Biquad airShelf_, airShelfHi_, tankHp_, mtrPre_, mtrPost_;
    float airLiftDb_ = 0.0f, sheenDb_[2] = {-120.0f, -120.0f};
    double mEPre_ = 0, mEPost_ = 0, mES_[2] = {0, 0};
    bool lastSafe_ = false;
    float pIn_ = kAgPrior, pOut_ = kAgPrior, agG_ = 1.0f;
    float airCalAir_ = -1.0f, harshMin_ = 1.0f;
    double sr_ = 48000.0;

    void meterBegin(bool airOn) {
        mEPre_ = mEPost_ = 0; mES_[0] = mES_[1] = 0;
        if (airOn) { mtrPre_.setHP(std::min(8000.0, 0.45 * sr_), sr_); mtrPost_.setHP(std::min(8000.0, 0.45 * sr_), sr_); }
    }
    void meterEnd(int n, bool airOn, bool sheenOn) {
        airLiftDb_ = (airOn && mEPre_ > 1e-12) ? float(10.0 * std::log10(std::max(1e-30, mEPost_) / mEPre_)) : 0.0f;
        for (int ch = 0; ch < 2; ++ch)
            sheenDb_[ch] = (sheenOn && n > 0) ? float(std::max(-120.0, 10.0 * std::log10(std::max(1e-30, mES_[ch] / n)))) : -120.0f;
    }
    void calibrateAir(float air) {  // as 1.0.x: the shelf plateau that gives kAirDbAt11k * AIR at 11 kHz
        if (std::abs(air - airCalAir_) < 1e-7f) return;
        airCalAir_ = air;
        const double target = kAirDbAt11k * air;
        const double f0 = std::min(kAirCornerHz, 0.4 * sr_), fm = std::min(11000.0, 0.45 * sr_);
        double G = target;
        d::Biquad t;
        for (int it = 0; it < 4; ++it) {
            t.setHighShelf(f0, G, sr_);
            const double m = t.magDb(fm, sr_);
            if (m > 1e-9) G *= target / m;
        }
        airShelf_.setHighShelf(f0, G, sr_);
        airShelfHi_.setHighShelf(std::min(kHiCornerHz, 0.42 * sr_), G, sr_);
    }
    static float shape(float x) {  // the guard's curve: linear to 1.5, soft to a 1.98 ceiling (< +6 dBFS)
        const float ax = std::fabs(x);
        if (ax <= kGuardKnee) return x;
        const float y = kGuardKnee + kGuardRoom * std::tanh((ax - kGuardKnee) / kGuardRoom);
        return x < 0.0f ? -y : y;
    }
    // The guard, anti-aliased without latency: the nonlinear part of its curve, r(v) = shape(v) - v (exactly 0 below
    // the knee), is computed 2x oversampled and band-limited (yay::Os2), so most of what the knee adds does not fold
    // back. That correction lands a few samples late, so a last bound above it (knee 1.85, ceiling 1.98, the old
    // ceiling) holds the peak; it touches only what the late correction misses. Below the knee nothing changes,
    // sample for sample: no filter on the linear path, no latency.
    static float bound(float v) {
        const float a = std::fabs(v);
        if (a <= kBoundKnee) return v;
        const float y = kBoundKnee + kBoundRoom * std::tanh((a - kBoundKnee) / kBoundRoom);
        return v < 0.0f ? -y : y;
    }
    float guard(float x, int ch) {
        return bound(x + osGuard_.residual(x, ch, [](float v) { return shape(v) - v; }));
    }
};

}  // namespace hava2
