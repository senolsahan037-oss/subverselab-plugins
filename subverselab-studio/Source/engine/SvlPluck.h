// FARABI plucked voice (bağlama, ud): a modal string. Each partial k of the note is a decaying complex rotator at
// f_k = k f0 sqrt ((1 + B k^2) / (1 + B)) (measured inharmonicity B; partial 1 sits exactly on f0), with its own measured
// initial level and T60 (SvlPluckProfiles.h, generated from our own recordings). A course is 2 or 3 strings: every partial is
// played by each string, detuned symmetrically around the pitch by the measured course detune (beating), all plucked
// together. A pick burst (noise shaped to the measured pick spectrum, decaying at the measured rate) starts each note, and
// a body curve (third-octave levels over absolute frequency) can be scaled from 0 (no body colour) to 2.
// Pitch: course 0 = every partial 1 exactly on the note's pitch; with courses the strings sit symmetric around it.
// No allocation outside prepare (the pick tables are built once per sample rate, like the wind noise).
#pragma once
#include "SvlDsp.h"
#include "SvlWind.h"
#include "SvlPluckProfiles.h"
#include <memory>
#include <mutex>
#include <vector>

namespace svl {

// pick noise tables: per profile a 2^15-sample loop whose spectrum follows the profile's pick band levels
struct PluckBank
{
    static constexpr int kLen = 1 << 15;
    std::vector<float> pick[kNumPluckProfiles];

    static const PluckBank& get (float sr)
    {
        static std::mutex m;
        static std::vector<std::pair<int, std::unique_ptr<PluckBank>>> cache;
        std::lock_guard<std::mutex> lock (m);
        const int key = (int) std::lround (sr);
        for (auto& c : cache) if (c.first == key) return *c.second;
        auto b = std::make_unique<PluckBank>();
        for (int p = 0; p < kNumPluckProfiles; ++p) build (b->pick[p], kPluckProfiles[p], sr, 0x9C1C0000ull + (uint64_t) p);
        cache.emplace_back (key, std::move (b));
        return *cache.back().second;
    }

    static void build (std::vector<float>& out, const PluckProfile& w, float sr, uint64_t seed)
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
            if (l <= cLog[0]) db = w.pickBandDb[0];
            else if (l >= cLog[kWindBands - 1]) db = w.pickBandDb[kWindBands - 1];
            else { int b = 0; while (l > cLog[b + 1]) ++b; db = w.pickBandDb[b] + (l - cLog[b]) / (cLog[b + 1] - cLog[b]) * (w.pickBandDb[b + 1] - w.pickBandDb[b]); }
            double a = std::pow (10.0, db / 20.0) * C;
            if (f < 40) a = 0;
            if (f > kWindBandEdges[kWindBands]) a *= std::pow (kWindBandEdges[kWindBands] / f, 4.0);
            const double ph = kPi * (double) rng.uni();
            re[(size_t) k] = a * std::cos (ph); im[(size_t) k] = a * std::sin (ph);
            re[(size_t) (N - k)] = re[(size_t) k]; im[(size_t) (N - k)] = -im[(size_t) k];
        }
        NoiseBank::fft (re, im, true);
        out.resize ((size_t) N);
        for (int i = 0; i < N; ++i) out[(size_t) i] = (float) (re[(size_t) i] / N);
    }
};

struct PluckOsc
{
    static constexpr int kMaxCourse = 3, kMaxModes = kPluckHarm * kMaxCourse;
    // modes (slot k * kMaxCourse + c = partial k + 1 on string c of the course): rotator state z (amplitude included),
    // per-sample rotation w (decay included). Allocated in prepare(), so the voice itself stays small
    std::vector<double> memD; std::vector<float> memF; std::vector<int> memI;   // the storage; the pointers below index into it
    double *zr = nullptr, *zi = nullptr, *wr = nullptr, *wi = nullptr;
    float* ratio = nullptr;         // f_mode / f0 (inharmonicity and course detune)
    float* rmag = nullptr;          // per-sample decay factor
    int* life = nullptr;            // samples until the mode is 100 dB under its start: then it is skipped
    int nModes = 0;
    PluckOsc() = default;
    PluckOsc (const PluckOsc&) = delete;
    PluckOsc& operator= (const PluckOsc&) = delete;

    void prepare (const PluckBank* b)
    {
        bank = b; profile = -1;
        memD.assign ((size_t) (4 * kMaxModes), 0.0); memF.assign ((size_t) (2 * kMaxModes), 0.0f); memI.assign ((size_t) kMaxModes, 0);
        zr = memD.data(); zi = zr + kMaxModes; wr = zi + kMaxModes; wi = wr + kMaxModes;
        ratio = memF.data(); rmag = ratio + kMaxModes; life = memI.data();
        reset();
    }
    int profile = -1; float rate = 0;
    const PluckBank* bank = nullptr; const float* ptab = nullptr; int pi = 0;
    float pickEnv = 0, pickMul = 0;
    double curHz = -1; int retuneWait = 0;

    void setProfile (int p, float sr)
    {
        p = std::max (0, std::min (kNumPluckProfiles - 1, p));
        if (p == profile && sr == rate) return;
        profile = p; rate = sr;
        if (bank) ptab = bank->pick[p].data();
    }

    void reset() { nModes = 0; pickEnv = 0; curHz = -1; retuneWait = 0; if (life) for (int m = 0; m < kMaxModes; ++m) life[m] = 0; }

    static float bandInterp (const float* v, float lf)   // per-band value at log2 frequency lf, interpolated between band centres
    {
        float c[kWindBands];
        for (int b = 0; b < kWindBands; ++b) c[b] = std::log2 (b == 0 ? 0.5f * kWindBandEdges[1] : std::sqrt (kWindBandEdges[b] * kWindBandEdges[b + 1]));
        if (lf <= c[0]) return v[0];
        if (lf >= c[kWindBands - 1]) return v[kWindBands - 1];
        int b = 0; while (lf > c[b + 1]) ++b;
        return v[b] + (lf - c[b]) / (c[b + 1] - c[b]) * (v[b + 1] - v[b]);
    }

    static float bodyAt (const PluckProfile& w, float hz)   // third-octave body curve, linear in log frequency between bin centres
    {
        const float x = 3.0f * std::log2 (std::fmax (20.0f, hz) / 20.0f) - 0.5f;   // bin index of the centre
        if (x <= 0) return w.bodyDb[0];
        if (x >= (float) (kPluckBody - 1)) return w.bodyDb[kPluckBody - 1];
        const int i = (int) x; const float t = x - (float) i;
        return w.bodyDb[i] + t * (w.bodyDb[i + 1] - w.bodyDb[i]);
    }

    // a new pluck at hz. pick: 1 = the measured pick noise; course: x the measured course detune (0 = one string per partial);
    // decay: x the measured T60; body: 1 = the measured body curve, 0 = none, 2 = twice. Ringing modes are damped by 10 dB
    // (a re-pluck stops most of the string's old motion) and the new pluck is added.
    void start (uint64_t seed, float sr, double hz, float vel, float pick, float course, float decay, float body)
    {
        if (! life) return;   // not prepared
        const PluckProfile& w = kPluckProfiles[profile < 0 ? 0 : profile];
        Rng rng; rng.seed (seed);
        pi = (int) ((rng.uni() * 0.5f + 0.5f) * (float) (PluckBank::kLen - 1));
        pickEnv = pick * w.pickGain * (0.5f + 0.5f * vel);
        pickMul = (float) std::pow (10.0, -1.0 / (std::fmax (0.5f, w.pickMs) * 0.001 * sr));   // -20 dB in pickMs
        // registers: mix of the two nearest on log frequency
        const float l = (float) std::log2 (std::fmax (1.0, hz));
        int r = 0; float t = 0;
        float rl[kPluckReg]; for (int i = 0; i < kPluckReg; ++i) rl[i] = std::log2 (w.regHz[i]);
        if (l <= rl[0]) { r = 0; t = 0; }
        else if (l >= rl[kPluckReg - 1]) { r = kPluckReg - 2; t = 1; }
        else { while (r < kPluckReg - 2 && l > rl[r + 1]) ++r; t = (l - rl[r]) / std::fmax (1e-6f, rl[r + 1] - rl[r]); }
        const float B = w.inharmB[r] + t * (w.inharmB[r + 1] - w.inharmB[r]);
        // course: the main string exactly on the pitch (the ear follows the stronger string of a beating pair), the others at
        // courseGain, detuned by the measured course detune d: three strings g, 1, g at -d, 0, +d; two strings 1, g at 0, +d
        const int nc = course > 0 ? std::max (1, std::min (kMaxCourse, w.courses)) : 1;
        const float d = course * w.courseCt, g = w.courseGain;
        float coff[kMaxCourse] = { 0, 0, 0 }, cgain[kMaxCourse] = { 1, 0, 0 };
        if (nc == 2) { coff[0] = 0; coff[1] = d; cgain[1] = g; }
        else if (nc == 3) { coff[0] = -d; coff[1] = 0; coff[2] = d; cgain[0] = g; cgain[1] = 1; cgain[2] = g; }
        float csum = 0; for (int c = 0; c < nc; ++c) csum += cgain[c];
        const float fmax = std::min (0.45f * sr, 16000.0f);
        // initial levels of the partials below fmax (the highest string of the course decides)
        float a[kPluckHarm], rk[kPluckHarm]; float e = 0; int nk = 0;
        for (int k = 0; k < kPluckHarm; ++k)
        {
            const float kk = (float) (k + 1);
            rk[k] = kk * std::sqrt ((1.0f + B * kk * kk) / (1.0f + B));
            if (rk[k] * (float) hz * std::exp2 (std::fmax (std::fabs (coff[0]), std::fabs (coff[nc - 1])) / 1200.0f) > fmax) break;
            const float lk = std::log2 ((float) hz * rk[k]);
            float db = w.harmDb[r][k] + t * (w.harmDb[r + 1][k] - w.harmDb[r][k]);
            db += bandInterp (w.harmEqDb, lk) + body * bodyAt (w, (float) hz * rk[k]);
            a[k] = dbToGain (db); e += a[k] * a[k]; nk = k + 1;
        }
        const double norm = (double) w.outNorm / std::sqrt (std::fmax (1e-12f, e)) / (double) csum;   // the course sums to one string at the pluck
        // slots k * kMaxCourse + c: a re-pluck adds into the slot's old state, damped by 10 dB (the finger and pick stop most of it)
        const int oldN = nModes;
        nModes = nk * kMaxCourse;
        // start phases (18 Dec): partials that all start as sines at phase 0 add up to one spike per period (crest 11-15 dB
        // over the loudness, against 3-5 dB for the bowed and wind presets). A real pluck's bridge force changes sign along
        // the partials and the body adds its own phase, so the partials start at Schroeder phases from this note's own
        // partial powers: phi_k = -2 pi sum_{l<k} (k - l) p_l, the lowest crest for this magnitude spectrum. Magnitudes,
        // decays and pitch are unchanged.
        double s1 = 0, s2 = 0;
        for (int k = 0; k < nk; ++k)
        {
            const double phi = -2.0 * 3.14159265358979323846 * ((double) k * s1 - s2);
            const double pk = (double) (a[k] * a[k]) / (double) std::fmax (1e-12f, e);
            s1 += pk; s2 += (double) k * pk;
            const double cph = std::cos (phi), sph = std::sin (phi);
            const float lk = std::log2 ((float) hz * rk[k]);
            // T60 of the partial: the registers' values (log mix), the calibrated band correction, the decay knob
            const float tl = std::log2 (w.t60[r][k]) + t * (std::log2 (w.t60[r + 1][k]) - std::log2 (w.t60[r][k]));
            const float T = std::fmax (0.005f, std::exp2 (tl + bandInterp (w.decayEqLog2, lk)) * decay);
            const float mag = (float) std::pow (10.0, -3.0 / (T * sr));
            const int lifeN = (int) std::fmin (2.0e9f, 100.0f / 60.0f * T * sr);
            for (int c = 0; c < kMaxCourse; ++c)
            {
                const int s = k * kMaxCourse + c;
                const bool old = s < oldN && life[s] > 0;
                const double ozr = old ? 0.316 * zr[s] : 0.0, ozi = old ? 0.316 * zi[s] : 0.0;
                if (c < nc)
                {
                    ratio[s] = rk[k] * std::exp2 (coff[c] / 1200.0f);
                    rmag[s] = mag; life[s] = lifeN;
                    // z = A e^(i phi): the output is the imaginary part, A sin (w t + phi)
                    const double A = (double) (a[k] * cgain[c]) * norm;
                    zr[s] = ozr + A * cph; zi[s] = ozi + A * sph;
                }
                else { ratio[s] = 0; rmag[s] = 0; life[s] = 0; zr[s] = zi[s] = 0; }
            }
        }
        curHz = -1; retuneWait = 0;
        tune (hz, sr);
    }

    void tune (double hz, float sr)
    {
        curHz = hz;
        for (int s = 0; s < nModes; ++s)
        {
            if (life[s] <= 0) continue;
            const double th = 2.0 * kPi * hz * (double) ratio[s] / sr;
            wr[s] = (double) rmag[s] * std::cos (th); wi[s] = (double) rmag[s] * std::sin (th);
        }
    }

    // one sample. A pitch change (glide, bend, vibrato) re-tunes the rotators at most every 16 samples; a held pitch is exact
    float next (double hz, float sr)
    {
        if (hz != curHz)
        {
            if (retuneWait <= 0) { tune (hz, sr); retuneWait = 16; }
        }
        if (retuneWait > 0) --retuneWait;
        double sum = 0;
        for (int s = 0; s < nModes; ++s)
        {
            if (life[s] <= 0) continue;
            --life[s];
            const double r = zr[s] * wr[s] - zi[s] * wi[s];
            zi[s] = zr[s] * wi[s] + zi[s] * wr[s]; zr[s] = r;
            sum += zi[s];
        }
        float y = (float) sum;
        if (pickEnv > 1e-6f && ptab)
        {
            y += pickEnv * ptab[pi];
            pi = (pi + 1) & (PluckBank::kLen - 1);
            pickEnv *= pickMul;
        }
        return y;
    }
};

} // namespace svl
