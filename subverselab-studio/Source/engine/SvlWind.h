// FARABI wind and bowed voices (one model, two profile tables): a band-limited harmonic oscillator whose spectrum is a measured instrument profile
// (SvlWindProfiles.h, generated from the FARABI measurements), plus breath noise (high-passed at the fundamental, low-passed
// at the profile's measured cutoff, 2-pole Butterworth; level fitted to the recordings' noise between the harmonics),
// an onset "chiff" (breath burst that decays over the measured attack time) and a small random pitch flutter.
// Pitch is exact by construction (flutter 0 = the note's pitch to the cent), so any 53-step or Lab tuning plays exactly.
// No allocation; everything is set in start() / setProfile() and runs per sample in next().
#pragma once
#include "SvlDsp.h"
#include "SvlWindProfiles.h"
#include "SvlBowProfiles.h"
#include <memory>
#include <mutex>
#include <utility>

namespace svl {

// Breath / bow noise tables: per profile a 2^17-sample loop (about 3 s) whose spectrum follows the profile's measured
// band levels, interpolated on log frequency between band centres (random phase). Built once per sample rate in prepare()
// (allocates; never on the audio thread). Unit band gain = the power white uniform noise would have in that band.
struct NoiseBank
{
    static constexpr int kLen = 1 << 17;
    std::vector<float> wind[kNumWindProfiles], bow[kNumBowProfiles];

    static const NoiseBank& get (float sr)
    {
        static std::mutex m;
        static std::vector<std::pair<int, std::unique_ptr<NoiseBank>>> cache;
        std::lock_guard<std::mutex> lock (m);
        const int key = (int) std::lround (sr);
        for (auto& c : cache) if (c.first == key) return *c.second;
        auto b = std::make_unique<NoiseBank>();
        for (int p = 0; p < kNumWindProfiles; ++p) build (b->wind[p], kWindProfiles[p], sr, 0x5EED0000ull + (uint64_t) p);
        for (int p = 0; p < kNumBowProfiles; ++p) build (b->bow[p], kBowProfiles[p], sr, 0xB0D00000ull + (uint64_t) p);
        cache.emplace_back (key, std::move (b));
        return *cache.back().second;
    }

    static void fft (std::vector<double>& re, std::vector<double>& im, bool inverse)
    {
        const size_t n = re.size();
        for (size_t i = 1, j = 0; i < n; ++i)
        {
            size_t bit = n >> 1;
            for (; j & bit; bit >>= 1) j ^= bit;
            j ^= bit;
            if (i < j) { std::swap (re[i], re[j]); std::swap (im[i], im[j]); }
        }
        for (size_t len = 2; len <= n; len <<= 1)
        {
            const double ang = 2 * kPi / (double) len * (inverse ? 1 : -1);
            const double wr = std::cos (ang), wi = std::sin (ang);
            for (size_t i = 0; i < n; i += len)
            {
                double cr = 1, ci = 0;
                for (size_t k = 0; k < len / 2; ++k)
                {
                    const size_t a = i + k, b = a + len / 2;
                    const double tr = re[b] * cr - im[b] * ci, ti = re[b] * ci + im[b] * cr;
                    re[b] = re[a] - tr; im[b] = im[a] - ti; re[a] += tr; im[a] += ti;
                    const double nr = cr * wr - ci * wi; ci = cr * wi + ci * wr; cr = nr;
                }
            }
        }
    }

    static void build (std::vector<float>& out, const WindProfile& w, float sr, uint64_t seed)
    {
        const int N = kLen;
        std::vector<double> re ((size_t) N, 0.0), im ((size_t) N, 0.0);
        float cLog[kWindBands];
        for (int b = 0; b < kWindBands; ++b)
            cLog[b] = std::log2 (b == 0 ? 0.5f * kWindBandEdges[1] : std::sqrt (kWindBandEdges[b] * kWindBandEdges[b + 1]));
        Rng rng; rng.seed (seed);
        const double C = std::sqrt ((double) N / 3.0);
        for (int k = 1; k < N / 2; ++k)
        {
            const double f = (double) k * sr / N;
            const float l = (float) std::log2 (f);
            float db;
            if (l <= cLog[0]) db = w.noiseBandDb[0];
            else if (l >= cLog[kWindBands - 1]) db = w.noiseBandDb[kWindBands - 1];
            else { int b = 0; while (l > cLog[b + 1]) ++b; db = w.noiseBandDb[b] + (l - cLog[b]) / (cLog[b + 1] - cLog[b]) * (w.noiseBandDb[b + 1] - w.noiseBandDb[b]); }
            double a = std::pow (10.0, db / 20.0) * C;
            if (f < 20) a = 0;
            if (f > kWindBandEdges[kWindBands]) a *= std::pow (kWindBandEdges[kWindBands] / f, 4.0);   // above the top band: -24 dB/oct
            const double ph = kPi * (double) rng.uni();
            re[(size_t) k] = a * std::cos (ph); im[(size_t) k] = a * std::sin (ph);
            re[(size_t) (N - k)] = re[(size_t) k]; im[(size_t) (N - k)] = -im[(size_t) k];
        }
        fft (re, im, true);
        out.resize ((size_t) N);
        for (int i = 0; i < N; ++i) out[(size_t) i] = (float) (re[(size_t) i] / N);
    }
};

struct WindOsc
{
    float regAmp[kWindReg][kWindHarm] {};   // linear, each register normalised to the same RMS
    float regLog[kWindReg] {};             // log2 of each register's centre frequency
    float amp[kWindHarm] {};               // the mix for the current pitch
    float ampHz = -1;                      // pitch the mix was made for
    int profile = -1;
    const WindProfile* table = kWindProfiles; int tableN = kNumWindProfiles;   // wind or bowed profiles (same model)
    float breathRef = 0.03f, attackMs = 60, rate = 0, outNorm = 1;
    // breath / bow noise: read from the profile's NoiseBank table (set by the engine at prepare), from a random start
    const NoiseBank* bank = nullptr; const float* ntab = nullptr; int ni = 0;
    float eqLog[kWindBands] {}, eqDb[kWindBands] {};   // harmonic EQ: band centres (log2 Hz) and gains (dB)
    double phase = 0;                     // radians, 0 .. 2 pi
    float chiffEnv = 0, chiffMul = 0;
    float flut = 0, flutT = 0; int flutCount = 0;
    float lp = 0;
    Rng rng;

    void setTable (const WindProfile* t, int n) { if (t != table) { table = t; tableN = n; profile = -1; } }

    void setProfile (int p, float sr)
    {
        p = std::max (0, std::min (tableN - 1, p));
        if (p == profile && sr == rate) return;
        profile = p; rate = sr;
        const WindProfile& w = table[p];
        if (bank) { const int idx = p; ntab = (table == kBowProfiles ? bank->bow[idx] : bank->wind[idx]).data(); }
        for (int r = 0; r < kWindReg; ++r)
        {
            float e = 0;
            for (int k = 0; k < kWindHarm; ++k) { regAmp[r][k] = dbToGain (w.harmDb[r][k]); e += regAmp[r][k] * regAmp[r][k]; }
            const float norm = 0.5f / std::sqrt (std::fmax (1e-9f, e));   // harmonic part RMS = 0.5 / sqrt 2 in every register
            for (auto& a : regAmp[r]) a *= norm;
            regLog[r] = std::log2 (w.regHz[r]);
        }
        ampHz = -1;
        breathRef = 1.0f;
        attackMs = w.attackMs;
        for (int b = 0; b < kWindBands; ++b)
        {
            const double lo = kWindBandEdges[b], hi = kWindBandEdges[b + 1];
            const double c = b == 0 ? hi : std::sqrt (lo * hi);
            (void) lo;
            eqLog[b] = (float) std::log2 (b == 0 ? 0.5 * hi : c); eqDb[b] = w.harmEqDb[b];
        }
        // output level: the harmonic EQ may raise or lower the whole profile; scale harmonics and breath together (so their
        // calibrated balance holds) to harmonic RMS 0.5 / sqrt 2 at the middle register
        mixFor (w.regHz[kWindReg / 2]);
        float e = 0; for (float a : amp) e += a * a;
        outNorm = 0.5f / std::sqrt (std::fmax (1e-12f, e));
        ampHz = -1;
    }

    // harmonic levels for a pitch: linear mix of the two nearest registers on a log-frequency axis (clamped at the ends)
    void mixFor (double hz)
    {
        const float l = (float) std::log2 (std::fmax (1.0, hz));
        int r = 0; float t = 0;
        if (l <= regLog[0]) { r = 0; t = 0; }
        else if (l >= regLog[kWindReg - 1]) { r = kWindReg - 2; t = 1; }
        else { while (r < kWindReg - 2 && l > regLog[r + 1]) ++r; const float span = regLog[r + 1] - regLog[r]; t = span > 1e-6f ? (l - regLog[r]) / span : 0.0f; }
        for (int k = 0; k < kWindHarm; ++k)
        {
            // harmonic EQ (measured correction per band), interpolated on log frequency between band centres
            const float lk = l + std::log2 ((float) (k + 1));
            float eq;
            if (lk <= eqLog[0]) eq = eqDb[0];
            else if (lk >= eqLog[kWindBands - 1]) eq = eqDb[kWindBands - 1];
            else { int b = 0; while (lk > eqLog[b + 1]) ++b; eq = eqDb[b] + (lk - eqLog[b]) / (eqLog[b + 1] - eqLog[b]) * (eqDb[b + 1] - eqDb[b]); }
            amp[k] = (regAmp[r][k] + t * (regAmp[r + 1][k] - regAmp[r][k])) * dbToGain (eq);
        }
        ampHz = (float) hz;
    }

    void reset() { phase = 0; chiffEnv = 0; flut = flutT = 0; flutCount = 0; lp = 0; }

    // a new (non-legato) note: the breath burst starts, the phase starts at 0
    void start (uint64_t seed, float sr, float chiff)
    {
        rng.seed (seed);
        phase = 0; lp = 0; ni = (int) ((rng.uni() * 0.5f + 0.5f) * (float) (NoiseBank::kLen - 1)); flut = 0; flutT = 0; flutCount = 0;
        chiffEnv = 3.0f * chiff;
        chiffMul = (float) std::exp (-1.0 / (std::fmax (5.0f, attackMs) * 0.001 * sr));
    }

    // breath: 1 = the measured noise level of the profile; flutterCt: random pitch wander, +- cents
    float next (float hz, float sr, float breath, float flutterCt)
    {
        if (flutterCt > 0)
        {
            if (--flutCount <= 0) { flutT = rng.uni() * flutterCt; flutCount = (int) (0.025f * sr); }
            flut += (float) (1.0 - std::exp (-2.0 * kPi * 8.0 / sr)) * (flutT - flut);
        }
        else flut = 0;
        const double f = flut != 0 ? hz * std::exp2 (flut / 1200.0) : hz;
        phase += 2.0 * kPi * f / sr;
        if (phase >= 2.0 * kPi) phase -= 2.0 * kPi;
        if (std::fabs (f - ampHz) > 0.01 * f) mixFor (f);   // re-mixed when the pitch moves by more than 1 %
        // harmonics by the Chebyshev recurrence sin((k+1)x) = 2 cos x sin(kx) - sin((k-1)x); only those below 0.45 sr
        const double c2 = 2.0 * std::cos (phase);
        double s0 = 0, s1 = std::sin (phase);
        const int kMax = std::min (kWindHarm, (int) (std::min (0.45 * sr, 16000.0) / std::fmax (1.0, f)));
        float sum = 0;
        for (int k = 0; k < kMax; ++k)
        {
            sum += amp[k] * (float) s1;
            const double s2 = c2 * s1 - s0; s0 = s1; s1 = s2;
        }
        // breath noise: measured level per band
        const float y = ntab ? ntab[ni] : 0.0f;
        ni = (ni + 1) & (NoiseBank::kLen - 1);
        // pitch-synchronous: the breath swells once per period (as a jet does), so the ear hears it inside the tone, not as a
        // separate hiss. Only the fundamental shapes it (1 + 0.9 cos), so each band's noise moves by +-f0 at most and the
        // calibrated band levels hold; / sqrt (1 + 0.9^2 / 2) keeps its RMS
        const float hpN = y * (1.0f + 0.9f * (float) (0.5 * c2)) * 0.8437f;
        const float g = breath * breathRef * (1.0f + chiffEnv);
        chiffEnv *= chiffMul;
        return (sum + g * hpN) * outNorm;
    }
};

} // namespace svl
