#pragma once

/*  The second reverb engine (after KUBBE 1.1.0). Same three places, same numbers for their first sound (ReverbEngine.h:
    taps, flutter, echoes, body), a new way of carrying them. Projects saved before it keep the first engine.

        in L/R -> place low/high cut -> pre-delay (interpolated, gliding)
            -> early reflections, flutter, smear        } left and right stay apart: what plays on the left
            -> discrete echoes                          } is answered from the left first
            -> diffusion, left and right apart -> 16-line feedback network
               (Hadamard mix, slow energy-preserving rotations, four-point decay per line)
        wet = early + echoes + late -> body -> LOW CUT (24 dB/oct) / HIGH CUT -> DISTANCE -> WIDTH

    What the first engine got wrong, measured with tools/olcum/olc.py, and what answers it here:
      - it summed the input to mono, so a sound living only in the sides had no reverb   -> two paths all the way
      - its top end rang longer at higher sample rates                                   -> decay solved against the running rate
      - single notes stuck out of the tail                                               -> twice the lines, longer, with allpasses in the loop
      - FREEZE lost its top end                                                          -> whole-sample delays and no filters while held
      - LOW CUT was shallow                                                              -> fourth order
*/

#include "ReverbEngine.h"
#include <cstdint>

namespace svrb
{
/** The tail of a place: what the 16-line network needs beyond the Character. */
struct Tail
{
    float seconds;                 // decay at 1 kHz with DECAY at x1
    float low, high, air;          // decay at 125 Hz, 4 kHz, 10 kHz as a ratio of it
    float sizeMs, diffMs;          // mean line; diffusion scale
    float modMs, modHz;
    float level;                   // late against early, matched to the first engine
    float bodyDb;
    float outGain;                 // wet level, matched to the first engine
};

inline const Tail& tailOf (const Character& ch)
{
    static const Tail hammamTail  { 2.88f, 0.96f, 0.82f, 0.47f,  72.0f, 0.85f,  0.25f, 0.42f,  0.600f, 4.0f,  0.600f };
    static const Tail cisternTail { 7.00f, 1.08f, 0.72f, 0.36f, 122.0f, 1.70f,  0.90f, 0.17f,  0.600f, 1.2f,  0.900f };
    static const Tail valleyTail  { 1.90f, 0.92f, 0.70f, 0.42f,  92.0f, 1.60f,  0.22f, 0.30f,  0.280f, 0.0f,  1.670f };
    return &ch == &cistern() ? cisternTail : &ch == &valley() ? valleyTail : hammamTail;
}

namespace two
{
constexpr int kTick = 32;          // controls glide in steps of this many samples, on the engine's own count

/** Ring buffer with a power-of-two length. at (d): the sample written d pushes ago, d >= 1. */
struct Line
{
    std::vector<float> buf = std::vector<float> (8, 0.0f);
    uint32_t mask = 7, w = 0;
    void setMax (int n)
    {
        uint32_t size = 8;
        while ((int) size < n + 8) size <<= 1;
        buf.assign (size, 0.0f); mask = size - 1; w = 0;
    }
    void clear() { std::fill (buf.begin(), buf.end(), 0.0f); }
    void push (float x) { buf[w & mask] = x; ++w; }
    float at (int d) const { return buf[(w - (uint32_t) d) & mask]; }
    /** Third-order Lagrange, d >= 2. A whole-number d returns the stored sample exactly. */
    float frac (float d) const
    {
        const int i = (int) d;
        const float f = d - (float) i;
        if (f == 0.0f) return at (i);
        const float f1 = f - 1.0f, f2 = f - 2.0f, fp = f + 1.0f;
        return -f * f1 * f2 * (1.0f / 6.0f) * at (i - 1) + fp * f1 * f2 * 0.5f * at (i)
               - fp * f * f2 * 0.5f * at (i + 1) + fp * f * f1 * (1.0f / 6.0f) * at (i + 2);
    }
};

struct Diffuser
{
    Line d; int len = 1; float g = 0.5f;
    void setup (int samples, float gain) { len = std::max (1, samples); g = gain; d.setMax (len); }
    float process (float x)
    {
        const float old = d.at (len), v = x + g * old;
        d.push (v);
        return old - g * v;
    }
};

struct Cut
{
    float b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
    void clear() { z1 = z2 = 0.0f; }
    void set (bool high, float hz, float q, float sr)
    {
        const float w = 2.0f * kPi * std::min (hz, 0.45f * sr) / sr, al = std::sin (w) / (2.0f * q), c = std::cos (w), n = 1.0f / (1.0f + al);
        b0 = (high ? 1.0f + c : 1.0f - c) * 0.5f * n; b1 = (high ? -(1.0f + c) : 1.0f - c) * n; b2 = b0;
        a1 = -2.0f * c * n; a2 = (1.0f - al) * n;
    }
    float process (float x)
    {
        const float y = b0 * x + z1;
        z1 = b1 * x - a1 * y + z2; z2 = b2 * x - a2 * y;
        return y;
    }
};
} // namespace two

class ReverbEngine2
{
public:
    static constexpr int N = 16;
    static constexpr float kMaxPreMs = 3000.0f, kMaxTapMs = 4700.0f;   // a quarter note at 20 BPM; the latest echo

    void prepare (double sampleRate, const Character& ch)
    {
        sr = (float) sampleRate; c = &ch; t = tailOf (ch);
        for (int k = 0; k < 2; ++k)
        {
            pre[k].setMax (ms (kMaxPreMs) + 8);
            hist[k].setMax (ms (kMaxTapMs) + 8);
            inLow[k].setLowpass (c->lowCutHz, sr);
            inHigh[k].setLowpass (std::min (c->highCutHz, 0.45f * sr), sr);
            body[k].setup (c->bodyHz, t.bodyDb, c->bodyQ, sr);
            erSmear[k][0].setup (ms (4.3f + 1.1f * k), c->erSmear);
            erSmear[k][1].setup (ms (7.9f - 1.3f * k), c->erSmear);
            flutterLen[k] = std::max (1, ms (c->flutterMs + 0.38f * k));
            flutter[k].setMax (flutterLen[k]);
            flutterDamp[k].setLowpass (std::min (5000.0f, 0.45f * sr), sr);
            for (int e = 0; e < 6; ++e)
            {
                echoLp[e][k].setLowpass (6500.0f / (1.0f + 0.9f * (float) e), sr);
                const float g = std::min (0.35f + 0.08f * (float) e, 0.72f);
                echoAp[e][k][0].setup (ms (3.1f + 2.3f * (float) e + 0.7f * k), g);
                echoAp[e][k][1].setup (ms (9.7f + 4.1f * (float) e - 0.9f * k), g);
            }
            static constexpr float dm[2][4] = { { 4.77f, 7.91f, 12.73f, 18.31f }, { 5.23f, 7.13f, 13.67f, 17.29f } };
            for (int i = 0; i < 4; ++i) diff[k][i].setup (ms (dm[k][i] * t.diffMs), i < 2 ? 0.72f : 0.62f);
        }
        for (int i = 0; i < c->numTaps; ++i) tapD[i] = std::max (1, ms (c->predelayMs + c->taps[(size_t) i].ms));
        lateD = std::max (1, ms (c->predelayMs));

        // Whole-sample, odd line lengths, spread evenly on a log scale: no two lines share a common period.
        for (int i = 0; i < N; ++i)
        {
            const int slot = (i * 7) % N;                          // neighbours in the mix are far apart in length
            const float ratio = 0.62f * std::pow (1.55f / 0.62f, ((float) slot + 0.31f * std::sin (9.0f * (float) slot)) / (float) (N - 1));
            len[i] = ms (t.sizeMs * std::max (0.6f, ratio)) | 1;
            line[i].setMax (len[i] + ms (t.modMs) + 8);
            const float ap = 5.3f + 1.27f * (float) ((i * 5) % N);
            loopAp[i].setup (ms (ap * std::max (0.8f, t.sizeMs / 95.0f)) | 1, 0.55f);
            loopSecs[i] = (float) (len[i] + loopAp[i].len) / sr;
            rate[i] = t.modHz * (0.78f + 0.44f * (float) ((i * 3) % N) / (float) N) * (float) two::kTick / sr;
        }
        for (int i = 0; i < N / 2; ++i) rotRate[i] = (0.11f + 0.017f * (float) i) * (float) two::kTick / sr;
        buildSolver();
        reset();
    }

    void reset()
    {
        for (int k = 0; k < 2; ++k)
        {
            pre[k].clear(); hist[k].clear(); flutter[k].clear();
            inLow[k].z = inHigh[k].z = flutterDamp[k].z = farLp[k].z = 0.0f;
            body[k].z1 = body[k].z2 = 0.0f;
            for (auto& f : wetLow[k]) f.clear();
            wetHigh[k].clear();
            for (auto& a : erSmear[k]) a.d.clear();
            for (auto& a : diff[k]) a.d.clear();
            for (int e = 0; e < 6; ++e) { echoLp[e][k].z = 0.0f; for (auto& a : echoAp[e][k]) a.d.clear(); }
        }
        for (int i = 0; i < N; ++i)
        {
            line[i].clear(); loopAp[i].d.clear();
            z0[i] = z1[i] = z2[i] = mod[i] = modStep[i] = 0.0f;
            phase[i] = (float) ((i * 11) % N) / (float) N;
        }
        for (int i = 0; i < N / 2; ++i) { cosA[i] = 1.0f; sinA[i] = 0.0f; rotPhase[i] = (float) ((i * 3) % 8) / 8.0f; }
        count = 0; snap = true;
        update (ctl);
        snap = true;                                                   // the next update() lands at once too, instead of gliding from these
    }

    /** Cheap. The values glide on the engine's own sample count, never on the host's blocks. */
    void update (const Controls& n)
    {
        ctl = n;
        const float t50 = std::max (1.0f, 0.05f * sr / (float) two::kTick), s50 = std::max (1.0f, 0.05f * sr);
        const float dec = std::log2 (n.decay), lo = std::log2 (n.lowCutHz), hi = std::log2 (n.highCutHz);
        const float preMs = std::min (n.predelayMs, kMaxPreMs - 5.0f), fz = n.freeze ? 1.0f : 0.0f;
        if (snap)
        {
            decayGl.jump (dec); lowGl.jump (lo); highGl.jump (hi); preGl.jump (preMs); widthGl.jump (n.width); distGl.jump (n.distance); freezeGl.jump (fz);
            for (int e = 0; e < c->numEchoes; ++e) echoMs[e].jump (echoTarget (e));
            snap = false; applyDecay(); applyTone(); applyMix();
        }
        else
        {
            decayGl.set (dec, t50); lowGl.set (lo, t50); highGl.set (hi, t50); distGl.set (n.distance, t50); widthGl.set (n.width, t50); freezeGl.set (fz, t50);
            preGl.set (preMs, s50, 250.0f / sr);                    // a moving delay bends the pitch: 25 % at most
            for (int e = 0; e < c->numEchoes; ++e) echoMs[e].set (echoTarget (e), s50, 250.0f / sr);
        }
    }

    const Character& character() const { return *c; }

    /** Wet only. in and out may alias. */
    void process (const float* inL, const float* inR, float* outL, float* outR, int n)
    {
        const Character& ch = *c;
        for (int s = 0; s < n; ++s)
        {
            if (count == 0) tick();
            if (++count == two::kTick) count = 0;

            const float in[2] = { inL[s] * inGain, inR[s] * inGain };
            float er[2] = { 0, 0 }, echo[2] = { 0, 0 }, late[2] = { 0, 0 };
            preGl.advance();
            const float pd = 2.0f + preGl.cur * 0.001f * sr;
            for (int k = 0; k < 2; ++k)
            {
                pre[k].push (inHigh[k].lp (inLow[k].hp (in[k])));
                hist[k].push (pre[k].frac (pd));
            }

            // Early reflections. Each side hears mostly its own; a centred sound gets exactly the taps of the first engine.
            for (int i = 0; i < ch.numTaps; ++i)
            {
                const auto& tap = ch.taps[(size_t) i];
                const float a = hist[0].at (tapD[i]), b = hist[1].at (tapD[i]);
                er[0] += tap.gain * (1.0f - tap.pan) * 0.5f * (0.75f * a + 0.25f * b);
                er[1] += tap.gain * (1.0f + tap.pan) * 0.5f * (0.75f * b + 0.25f * a);
            }
            for (int k = 0; k < 2; ++k)
            {
                float y = er[k];
                if (ch.flutterFb > 0.0f)
                {
                    const float fb = flutterDamp[k].lp (flutter[k].at (flutterLen[k]));
                    flutter[k].push (y + ch.flutterFb * fb);
                    y += ch.flutterLevel * fb;
                }
                er[k] = erSmear[k][1].process (erSmear[k][0].process (y)) * ch.erLevel;
            }

            // Discrete echoes.
            for (int e = 0; e < ch.numEchoes; ++e)
            {
                echoMs[e].advance();
                const float d = std::max (2.0f, echoMs[e].cur * 0.001f * sr), pan = ch.echoes[(size_t) e].pan;
                const float a = hist[0].frac (d), b = hist[1].frac (d);
                for (int k = 0; k < 2; ++k)
                {
                    const float side = (k == 0 ? 1.0f - pan : 1.0f + pan) * 0.5f;
                    const float v = side * echoGain[e] * (k == 0 ? 0.75f * a + 0.25f * b : 0.75f * b + 0.25f * a);
                    echo[k] += echoAp[e][k][1].process (echoAp[e][k][0].process (echoLp[e][k].lp (v)));
                }
            }

            // The tail.
            float into[2];
            for (int k = 0; k < 2; ++k)
            {
                float v = 0.6f * hist[k].at (lateD) + 0.25f * er[k] + ch.echoToLate * echo[k];
                for (auto& a : diff[k]) v = a.process (v);
                into[k] = v * 0.35355f;
            }
            alignas (32) float v[N], w[N];
            for (int i = 0; i < N; ++i) { v[i] = line[i].frac ((float) len[i] + mod[i]); mod[i] += modStep[i]; }
            if (frozen < 1.0f)
            {
                const float keep = frozen, go = 1.0f - frozen;
                for (int i = 0; i < N; ++i)
                {
                    const float q0 = b00[i] * v[i] + z0[i]; z0[i] = b01[i] * v[i] - a01[i] * q0;
                    const float q1 = b10[i] * q0 + z1[i];   z1[i] = b11[i] * q0 - a11[i] * q1;
                    const float q2 = b20[i] * q1 + z2[i];   z2[i] = b21[i] * q1 - a21[i] * q2;
                    v[i] = keep * v[i] + go * q2;
                }
            }
            for (int i = 0; i < N; ++i) v[i] = loopAp[i].process (v[i]);

            static constexpr float sg[N] = { 1, 1, -1, 1, 1, -1, 1, 1, -1, -1, 1, -1, 1, 1, -1, -1 };
            for (int i = 0; i < N; i += 2) { late[0] += sg[i] * v[i]; late[1] += sg[i + 1] * v[i + 1]; }

            // Slow rotations between pairs of lines: they move the resonances without bending the pitch or losing energy.
            for (int i = 0; i < N / 2; ++i)
            {
                const float a = v[i], b = v[i + N / 2];
                w[i] = cosA[i] * a - sinA[i] * b;
                w[i + N / 2] = sinA[i] * a + cosA[i] * b;
            }
            for (int h = 1; h < N; h <<= 1)
                for (int i = 0; i < N; i += h << 1)
                    for (int j = i; j < i + h; ++j) { const float a = w[j], b = w[j + h]; w[j] = a + b; w[j + h] = a - b; }
            for (int i = 0; i < N; ++i) line[i].push (0.25f * w[i] + sg[(i + 5) & 15] * into[i & 1]);

            float y[2];
            for (int k = 0; k < 2; ++k)
            {
                y[k] = body[k].process (er[k] * erGain + echo[k] + late[k] * lateGain) * t.outGain;
                y[k] = farLp[k].lp (wetHigh[k].process (wetLow[k][1].process (wetLow[k][0].process (y[k]))));
            }
            const float mid = 0.5f * (y[0] + y[1]), side = 0.5f * (y[0] - y[1]) * widthGl.cur;
            outL[s] = mid + side;
            outR[s] = mid - side;
        }
    }

private:
    int ms (float m) const { return (int) std::lround (m * 0.001f * sr); }
    float echoTarget (int e) const
    {
        const float at = ctl.bpm > 0.0f ? ReverbEngine::kEchoBeats[e] * 60000.0f / ctl.bpm : c->echoes[(size_t) e].ms;
        return std::min (at + c->predelayMs, kMaxTapMs - 5.0f);
    }

    // --- decay: one gain, a low shelf and two high shelves per line, hitting four points of the curve ---
    static constexpr float kFit[4] = { 125.0f, 1000.0f, 4000.0f, 10000.0f }, kShelf[3] = { 320.0f, 2600.0f, 8000.0f };

    static float highShelfDb (float db, float o2, float k2) { const float g = std::pow (10.0f, db * 0.05f); return 10.0f * std::log10 ((g * g * o2 + g * k2) / (o2 + g * k2)); }
    static float lowShelfDb (float db, float o2, float k2) { const float g = std::pow (10.0f, db * 0.05f); return 10.0f * std::log10 ((o2 + g * k2) / (o2 + k2 / g)); }

    void buildSolver()
    {
        double m[4][8] {};
        for (int j = 0; j < 3; ++j) { shelfK[j] = std::tan (kPi * std::min (kShelf[j], 0.42f * sr) / sr); shelfK2[j] = shelfK[j] * shelfK[j]; }
        for (int i = 0; i < 4; ++i)
        {
            const float o = std::tan (kPi * std::min (kFit[i], 0.45f * sr) / sr); fit2[i] = o * o;
            m[i][0] = 1.0; m[i][1] = shelfK2[0] / (fit2[i] + shelfK2[0]);
            m[i][2] = fit2[i] / (fit2[i] + shelfK2[1]); m[i][3] = fit2[i] / (fit2[i] + shelfK2[2]);
            m[i][4 + i] = 1.0;
        }
        for (int a = 0; a < 4; ++a)
        {
            int best = a;
            for (int r = a + 1; r < 4; ++r) if (std::abs (m[r][a]) > std::abs (m[best][a])) best = r;
            for (int k = 0; k < 8; ++k) std::swap (m[a][k], m[best][k]);
            const double d = m[a][a];
            for (auto& v : m[a]) v /= d;
            for (int r = 0; r < 4; ++r) if (r != a) { const double f = m[r][a]; for (int k = 0; k < 8; ++k) m[r][k] -= f * m[a][k]; }
        }
        for (int i = 0; i < 4; ++i) for (int j = 0; j < 4; ++j) inv[i][j] = (float) m[i][4 + j];
    }

    void applyDecay()
    {
        const float mult = std::exp2 (decayGl.cur), secs = t.seconds * mult, curve[4] = { t.low, 1.0f, t.high, t.air };
        for (int i = 0; i < N; ++i)
        {
            float want[4], g[4] {}, miss[4];
            for (int j = 0; j < 4; ++j) miss[j] = want[j] = std::max (-60.0f, -60.0f * loopSecs[i] / (secs * curve[j]));
            for (int round = 0; round < 3; ++round)
            {
                for (int a = 0; a < 4; ++a) for (int b = 0; b < 4; ++b) g[a] += inv[a][b] * miss[b];
                for (int a = 1; a < 4; ++a) g[a] = std::max (-48.0f, std::min (12.0f, g[a]));
                for (int j = 0; j < 4; ++j)
                    miss[j] = want[j] - (g[0] + lowShelfDb (g[1], fit2[j], shelfK2[0]) + highShelfDb (g[2], fit2[j], shelfK2[1]) + highShelfDb (g[3], fit2[j], shelfK2[2]));
            }
            g[0] += miss[1];                                             // the plain gain is exact: 1 kHz lands on DECAY whatever the shelves could reach
            const float ceiling = -0.02f;                                // no frequency may ever gain
            g[1] = std::min (g[1], ceiling - g[0]);
            g[2] = std::min (g[2], ceiling - g[0]);
            g[3] = std::min (g[3], ceiling - g[0] - g[2]);

            const float gain = std::pow (10.0f, g[0] * 0.05f);
            { const float v = std::pow (10.0f, g[1] * 0.05f), r = std::sqrt (v), k = shelfK[0], d = 1.0f / (1.0f + k / r);
              b00[i] = gain * (1.0f + r * k) * d; b01[i] = gain * (r * k - 1.0f) * d; a01[i] = (k / r - 1.0f) * d; }
            auto high = [] (float db, float k, float& b0, float& b1, float& a1)
            {
                const float v = std::pow (10.0f, db * 0.05f), rk = std::sqrt (v) * k, d = 1.0f / (1.0f + rk);
                b0 = (v + rk) * d; b1 = (rk - v) * d; a1 = (rk - 1.0f) * d;
            };
            high (g[2], shelfK[1], b10[i], b11[i], a11[i]);
            high (g[3], shelfK[2], b20[i], b21[i], a21[i]);
        }
        // Decay reaches the echoes too: shorter decay, the far slopes fade sooner.
        for (int e = 0; e < c->numEchoes; ++e) echoGain[e] = std::pow (c->echoes[(size_t) e].gain, 1.0f / mult);
    }

    void applyTone()
    {
        const float lo = std::exp2 (lowGl.cur), hi = std::exp2 (highGl.cur);
        for (int k = 0; k < 2; ++k)
        {
            wetLow[k][0].set (true, lo, 0.5412f, sr); wetLow[k][1].set (true, lo, 1.3066f, sr);     // 24 dB per octave
            wetHigh[k].set (false, hi, 0.7071f, sr);
            farLp[k].setLowpass (18000.0f * std::pow (0.25f, distGl.cur), sr);
        }
    }

    void applyMix()
    {
        const float d = distGl.cur;
        frozen = freezeGl.cur; inGain = 1.0f - frozen;
        erGain = 1.5f - 1.2f * d;                                        // far away: less of the first reflections, more of the room, less air
        lateGain = t.level * (0.6f + 0.8f * d);
    }

    void tick()
    {
        if (decayGl.advance()) applyDecay();
        bool tone = lowGl.advance(); tone |= highGl.advance();
        const bool dist = distGl.advance();
        widthGl.advance(); freezeGl.advance();
        if (tone || dist) applyTone();
        applyMix();
        const float depth = t.modMs * 0.001f * sr * (1.0f - frozen);
        for (int i = 0; i < N; ++i)
        {
            phase[i] += rate[i]; if (phase[i] >= 1.0f) phase[i] -= 1.0f;
            const float to = depth * std::sin (2.0f * kPi * phase[i]);
            if (depth == 0.0f && std::abs (mod[i]) < 0.02f) { mod[i] = 0; modStep[i] = 0; }     // frozen: whole samples, no loss
            else modStep[i] = (to - mod[i]) / (float) two::kTick;
        }
        for (int i = 0; i < N / 2; ++i)
        {
            rotPhase[i] += rotRate[i]; if (rotPhase[i] >= 1.0f) rotPhase[i] -= 1.0f;
            const float a = 0.9f * std::sin (2.0f * kPi * rotPhase[i]);
            cosA[i] = std::cos (a); sinA[i] = std::sin (a);
        }
    }

    float sr = 48000.0f;
    const Character* c = &hammam();
    Tail t = tailOf (hammam());
    Controls ctl;
    bool snap = true;
    int count = 0;

    Glide decayGl, lowGl, highGl, preGl, widthGl, distGl, freezeGl, echoMs[6];   // decay, lowCut, highCut glide as log2
    float erGain = 1, lateGain = 1, inGain = 1, frozen = 0, echoGain[6] {};
    int tapD[16] {}, lateD = 1, flutterLen[2] { 1, 1 };

    two::Line pre[2], hist[2], flutter[2], line[N];
    OnePole inLow[2], inHigh[2], farLp[2], flutterDamp[2], echoLp[6][2];
    Peak body[2];
    two::Cut wetLow[2][2], wetHigh[2];
    two::Diffuser erSmear[2][2], echoAp[6][2][2], diff[2][4], loopAp[N];

    int len[N] {};
    float loopSecs[N] {}, phase[N] {}, rate[N] {}, rotPhase[N / 2] {}, rotRate[N / 2] {};
    float shelfK[3] {}, shelfK2[3] {}, fit2[4] {}, inv[4][4] {};
    alignas (32) float mod[N] {}, modStep[N] {}, cosA[N / 2] {}, sinA[N / 2] {};
    alignas (32) float b00[N] {}, b01[N] {}, a01[N] {}, b10[N] {}, b11[N] {}, a11[N] {}, b20[N] {}, b21[N] {}, a21[N] {}, z0[N] {}, z1[N] {}, z2[N] {};
};
} // namespace svrb
