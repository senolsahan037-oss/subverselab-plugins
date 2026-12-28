// engine2_check: the 1.1.0 engine (Source/HavaEngine2.h) against its own promises and against 1.0.x.
//   engine2_check        exit code 0 only if every check passes
// Synthetic signals only (no files), 48 kHz unless a check says otherwise. The 1.0.x figures are measured here
// too, from Source/YayEngine.h, so every line shows the old number next to the new one.
#include "../Source/HavaEngine2.h"
#include <cstdarg>
#include <cstdio>
#include <memory>
#include <random>
#include <vector>

namespace {
int fails = 0, checks = 0;
#if defined(__GNUC__) || defined(__clang__)
void check(bool ok, const char* name, const char* fmt, ...) __attribute__((format(printf, 3, 4)));
#endif
void check(bool ok, const char* name, const char* fmt, ...) {
    ++checks; if (!ok) ++fails;
    std::printf("%s %s  ", ok ? "PASS" : "FAIL", name);
    va_list a; va_start(a, fmt); std::vprintf(fmt, a); va_end(a); std::printf("\n");
}
constexpr double kPi = 3.141592653589793;
using Buf = std::vector<float>;
double db(double p) { return 10.0 * std::log10(std::max(p, 1e-30)); }

template <class E> void run(E& e, Buf& l, Buf& r, const yay::Controls& c, int block = 512) {
    for (size_t p = 0; p < l.size(); p += size_t(block)) {
        const int n = int(std::min<size_t>(size_t(block), l.size() - p));
        e.process(l.data() + p, r.data() + p, n, c);
    }
}
yay::Controls airOnly(float air) { yay::Controls c; c.air = air; c.sheen = 0.0f; return c; }

/** Gain (dB) of a steady sine through the engine, measured on its last 0.5 s. */
template <class E> double sineGain(E& e, double sr, double f, float amp, const yay::Controls& c) {
    e.prepare(sr);
    const size_t n = size_t(sr * 1.5);
    Buf l(n), r(n);
    for (size_t i = 0; i < n; ++i) l[i] = r[i] = amp * float(std::sin(2.0 * kPi * f * double(i) / sr));
    Buf in = l;
    run(e, l, r, c);
    // project on the input frequency over the last 0.5 s
    double si = 0, co = 0, ri = 0;
    for (size_t i = n - size_t(sr / 2); i < n; ++i) {
        const double w = 2.0 * kPi * f * double(i) / sr;
        si += l[i] * std::sin(w); co += l[i] * std::cos(w); ri += in[i] * std::sin(w);
    }
    return 20.0 * std::log10(std::sqrt(si * si + co * co) / std::abs(ri));
}

/** Folded and other non-harmonic products of a -1 dBFS sine (dBc), Blackman window, +-40 Hz kept around f. */
template <class E> double aliasDbc(E& e, double sr, double f, float air) {
    e.prepare(sr);
    const size_t n = size_t(sr * 1.5), m = size_t(sr);
    Buf l(n), r(n);
    const float a = std::pow(10.0f, -1.0f / 20.0f);
    for (size_t i = 0; i < n; ++i) l[i] = r[i] = a * float(std::sin(2.0 * kPi * f * double(i) / sr));
    run(e, l, r, airOnly(air));
    double keep = 0, rest = 0;
    const size_t o = n - m;
    for (int k = 1; k < int(m / 2); k += 3) {   // a coarse DFT, every 3rd bin, enough for a ratio
        const double fk = double(k) * sr / double(m);
        if (fk < 20.0) continue;
        double re = 0, im = 0;
        for (size_t i = 0; i < m; i += 1) {
            const double w = 0.42 - 0.5 * std::cos(2 * kPi * double(i) / double(m - 1)) + 0.08 * std::cos(4 * kPi * double(i) / double(m - 1));
            const double ph = 2 * kPi * fk * double(i) / sr;
            re += w * l[o + i] * std::cos(ph); im -= w * l[o + i] * std::sin(ph);
        }
        (std::abs(fk - f) < 40.0 ? keep : rest) += re * re + im * im;
    }
    // the coarse grid can miss the exact bin of f: take the strongest kept bin's neighbourhood by a direct projection
    double si = 0, co = 0;
    for (size_t i = 0; i < m; ++i) { const double w = 2 * kPi * f * double(o + i) / sr; si += l[o + i] * std::sin(w); co += l[o + i] * std::cos(w); }
    keep = std::max(keep, (si * si + co * co));
    return db(rest / keep);
}

/** A sung vowel (150 Hz harmonics to 4 kHz) with an "s" (noise 5-11 kHz, 160 ms) in the middle, or a snare
    (noise 1.2-7 kHz with an 80 ms decay plus a 200 Hz body) instead of the "s". */
void phrase(double sr, bool snare, Buf& l, Buf& r, size_t& s0, size_t& s1) {
    const size_t n = size_t(sr * 2.0);
    l.assign(n, 0.0f); r.assign(n, 0.0f);
    std::mt19937 rng(7);
    std::normal_distribution<float> g(0.0f, 1.0f);
    yay::detail::Biquad hp, lp;
    hp.setHP(snare ? 1200.0 : 5000.0, sr); lp.setLP(snare ? 7000.0 : 11000.0, sr);
    s0 = size_t(sr * 0.9); s1 = s0 + size_t(sr * 0.16);
    for (size_t i = 0; i < n; ++i) {
        const double t = double(i) / sr;
        double v = 0;
        for (int h = 1; h * 150 < 4000; ++h) v += 0.05 / h * std::sin(2 * kPi * 150 * h * t + h);
        if (i >= s0 && i < s1) v *= 0.15;   // the vowel stops for the consonant
        float x = float(v);
        const float nz = lp.run(hp.run(g(rng)));
        if (i >= s0 && i < s1) {
            const double u = double(i - s0) / sr;
            x += snare ? float(0.5 * std::exp(-u / 0.08)) * nz + float(0.3 * std::exp(-u / 0.05) * std::sin(2 * kPi * 200 * u))
                       : 0.35f * nz;
        }
        l[i] = r[i] = x;
    }
}
double bandPower(const Buf& x, double sr, double lo, double hi, size_t a, size_t b) {
    yay::detail::Biquad h1, h2, l1, l2;
    h1.setHP(lo, sr, 0.5412); h2.setHP(lo, sr, 1.3066); l1.setLP(hi, sr, 0.5412); l2.setLP(hi, sr, 1.3066);
    double p = 0;
    for (size_t i = 0; i < x.size(); ++i) { const float y = l2.run(l1.run(h2.run(h1.run(x[i])))); if (i >= a && i < b) p += double(y) * y; }
    return p;
}
}  // namespace

int main() {
    const double sr = 48000.0;
    auto e1 = std::make_unique<yay::YayEngine>();
    auto e2 = std::make_unique<hava2::Engine>();

    // 1. Neutral (AIR 0, SHEEN 0, OUTPUT 0, MASTER SAFE off): the buffer is not touched.
    {
        e2->prepare(sr);
        Buf l(48000), r(48000);
        std::mt19937 rng(1); std::uniform_real_distribution<float> u(-0.5f, 0.5f);
        for (size_t i = 0; i < l.size(); ++i) { l[i] = u(rng); r[i] = u(rng); }
        Buf a = l, b = r;
        run(*e2, l, r, yay::Controls{});
        check(l == a && r == b, "neutral_bit_exact", "AIR 0 SHEEN 0: output == input, every sample");
    }
    // 2. Latency: the same as 1.0.x in both modes at 44.1 / 48 / 96 kHz (the processor reports one number).
    {
        bool ok = true;
        for (double rate : {44100.0, 48000.0, 96000.0}) {
            e1->prepare(rate); e2->prepare(rate);
            ok = ok && e1->latency(false) == e2->latency(false) && e1->latency(true) == e2->latency(true);
        }
        e2->prepare(48000.0);
        check(ok && e2->latency(true) == 80, "latency_as_1_0", "off 0, on %d at 48 kHz (1.0.x %d), equal at 44.1 and 96 kHz too", e2->latency(true), 80);
    }
    // 3. The AIR curve is 1.0.x's where it was right: AIR 10 = +6 dB at 11 kHz; and the dry below is untouched now.
    {
        const double g11 = sineGain(*e2, sr, 11000.0, 0.05f, airOnly(1.0f)), g11o = sineGain(*e1, sr, 11000.0, 0.05f, airOnly(1.0f));
        const double g1k = sineGain(*e2, sr, 1000.0, 0.05f, airOnly(1.0f)), g1ko = sineGain(*e1, sr, 1000.0, 0.05f, airOnly(1.0f));
        check(std::abs(g11 - 6.0) < 0.5, "air_11k", "AIR 10 at 11 kHz %+.2f dB (1.0.x %+.2f; spec +6)", g11, g11o);
        check(std::abs(g1k) < 0.1, "below_untouched_1k", "AIR 10 at 1 kHz %+.2f dB (1.0.x %+.2f; need within 0.1)", g1k, g1ko);
    }
    // 4. The comb: ripple of the AIR 8 curve from 3 to 14 kHz, steady sines on a fine grid, minus a smooth fit.
    {
        auto ripple = [&](auto& e) {
            std::vector<double> f, gdb;
            for (double q = 3000.0; q < 14000.0; q *= 1.006) { f.push_back(q); gdb.push_back(sineGain(e, sr, q, 0.03f, airOnly(0.8f))); }
            double lo = 1e9, hi = -1e9;
            for (size_t i = 0; i < f.size(); ++i) {   // deviation from the mean over +-1/6 octave
                double s = 0; int k = 0;
                for (size_t j = 0; j < f.size(); ++j) if (f[j] > f[i] / 1.1225 && f[j] < f[i] * 1.1225) { s += gdb[j]; ++k; }
                const double d = gdb[i] - s / k; lo = std::min(lo, d); hi = std::max(hi, d);
            }
            return hi - lo;
        };
        const double r2 = ripple(*e2), r1 = ripple(*e1);
        check(r2 < 2.0 && r2 < 0.5 * r1, "air_comb", "AIR 8, 3-14 kHz: %.2f dB peak to peak (1.0.x %.2f; need < 2 and under half)", r2, r1);
    }
    // 5. Aliasing from the guard: -1 dBFS 13 kHz sine at AIR 10 (the lift drives it over the knee).
    {
        const double a2 = aliasDbc(*e2, sr, 13000.0, 1.0f), a1 = aliasDbc(*e1, sr, 13000.0, 1.0f);
        check(a2 < -40.0 && a2 < a1 - 15.0, "guard_aliasing_13k", "%.0f dBc (1.0.x %.0f; need < -40 and 15 dB better)", a2, a1);
    }
    // 6. The "s": AIR FULL on a vowel with an "s"; its 6-9 kHz lift is held down, the vowel's air before it is kept.
    //    A snare in the same place must not move the detector.
    {
        auto c = yay::defaultControls();
        Buf l, r; size_t s0, s1;
        phrase(sr, false, l, r, s0, s1);
        const Buf in = l;
        auto lift = [&](auto& e, double lo, double hi, size_t a, size_t b) {
            Buf x = in, y = in; e.prepare(sr); run(e, x, y, c);
            return db(bandPower(x, sr, lo, hi, a, b) / bandPower(in, sr, lo, hi, a, b));
        };
        const double s2 = lift(*e2, 6000, 9000, s0 + 2400, s1), s1o = lift(*e1, 6000, 9000, s0 + 2400, s1);
        const double v2 = lift(*e2, 3000, 4000, size_t(sr * 0.3), s0 - 4800), v1 = lift(*e1, 3000, 4000, size_t(sr * 0.3), s0 - 4800);
        check(s2 < s1o - 1.0, "s_held_down", "\"s\" 6-9 kHz lift %+.2f dB (1.0.x %+.2f; need 1 dB less)", s2, s1o);
        check(std::abs(v2 - v1) < 0.5, "vowel_as_before", "the vowel before it, 3-4 kHz: %+.2f dB (1.0.x %+.2f)", v2, v1);

        phrase(sr, true, l, r, s0, s1);
        e2->prepare(sr);
        float duck = 0.0f;
        for (size_t p = 0; p < l.size(); p += 512) {
            const int n = int(std::min<size_t>(512, l.size() - p));
            e2->process(l.data() + p, r.data() + p, n, c);
            duck = std::min(duck, e2->liftDuckDb());
        }
        check(duck > -1.0f, "snare_not_ducked", "a snare in the same place: lift moved %.2f dB (need less than 1)", double(duck));
    }
    // 7. Never below the dry: a steady 7 kHz sine under a hard "s" burst, AIR 10; the sine stays at or above itself.
    {
        e2->prepare(sr);
        const size_t n = size_t(sr * 1.2);
        Buf l(n), r(n), tone(n);
        std::mt19937 rng(3); std::normal_distribution<float> g(0.0f, 0.3f);
        yay::detail::Biquad hp; hp.setHP(6000.0, sr);
        for (size_t i = 0; i < n; ++i) {
            tone[i] = 0.05f * float(std::sin(2 * kPi * 7000.0 * double(i) / sr));
            l[i] = r[i] = tone[i] + (i > size_t(sr * 0.6) && i < size_t(sr * 0.8) ? hp.run(g(rng)) : 0.0f);
        }
        run(*e2, l, r, airOnly(1.0f));
        double si = 0, ri = 0;   // the 7 kHz component during the burst
        for (size_t i = size_t(sr * 0.65); i < size_t(sr * 0.8); ++i) { const double w = 2 * kPi * 7000.0 * double(i) / sr; si += l[i] * std::sin(w); ri += tone[i] * std::sin(w); }
        const double gdb = 20.0 * std::log10(std::abs(si / ri));
        check(gdb > -0.3, "never_below_dry", "7 kHz under a ducked lift: %+.2f dB re the dry (need > -0.3; the burst adds its own share)", gdb);
    }
    // 8. Stability: 60 s of loud noise, every control at its top, both modes.
    {
        bool ok = true; float peak = 0.0f;
        for (int safe = 0; safe < 2; ++safe) {
            e2->prepare(sr);
            yay::Controls c; c.air = 1; c.sheen = 1; c.output = 12; c.drip = 1; c.twang = 1; c.tension = 1; c.lowcut = 20; c.masterSafe = safe;
            std::mt19937 rng(5); std::uniform_real_distribution<float> u(-1.0f, 1.0f);
            Buf l(48000), r(48000);
            for (int s = 0; s < 60; ++s) {
                for (size_t i = 0; i < l.size(); ++i) { l[i] = u(rng); r[i] = u(rng); }
                run(*e2, l, r, c);
                for (size_t i = 0; i < l.size(); ++i) { ok = ok && std::isfinite(l[i]) && std::isfinite(r[i]); peak = std::max(peak, std::abs(l[i])); }
            }
        }
        check(ok && peak < 8.0f, "stability_all_max", "60 s noise x2 modes, all controls at the top: finite, peak %.2f (guard 1.98 then OUTPUT +12 dB: < 8)", double(peak));
    }
    std::printf("%s (%d checks)\n", fails == 0 ? "ALL PASS" : "FAILED", checks);
    return fails == 0 ? 0 : 1;
}
