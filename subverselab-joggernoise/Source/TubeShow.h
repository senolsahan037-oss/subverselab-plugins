#pragma once

#include <algorithm>
#include <cmath>
#include <vector>

/*  What the tube broadcasts. Each kind of preset has its own programme, drawn here in code and played by the INPUT as it comes in:
      VOICE  a singing mouth: opens with the level, goes wide on bright sounds and round on dark ones
      DRUMS  a kit: the lows hit the kick, the middle the snare, the top the hi-hat
      BASS   four strings: the one whose range the lowest note lies in swings, a finger plucks at each attack
      SYNTH  a keyboard: the keys of the notes that are in the sound go down
    Plain C++, message thread only. The picture is a small grey image (0..1); CrtScreen lays the dirt over it as snow. */
class TubeShow
{
public:
    enum Kind { kNone = 0, kDrums, kBass, kVoice, kSynth };
    static constexpr int W = 264, H = 132, kNeed = 8192;

    TubeShow() : pic ((size_t) (W * H), 0.0f)
    {
        for (int i = 0; i < kLow; ++i) window[i] = 0.5f - 0.5f * std::cos (2.0f * kPi * ((float) i + 0.5f) / (float) kLow);
        for (int i = 0; i < 6; ++i) turn[i] = -2.2f + 4.4f * (0.15f + 0.7f * hash ((float) i + 3.0f));
    }
    const std::vector<float>& picture() const noexcept { return pic; }

    // what the last frame heard (the checks read it)
    float mouth() const noexcept { return open; }
    float kick() const noexcept { return hit[0]; }
    float snare() const noexcept { return hit[1]; }
    float hat() const noexcept { return hit[2]; }
    int string() const noexcept { return str; }
    bool keyDown (int semitoneFromC) const noexcept { return key[semitoneFromC] > 0.5f; }

    /** One 30 Hz frame from the newest kNeed input samples (mono, oldest first). */
    void frame (const float* s, double fs, Kind kind)
    {
        ++count;
        listen (s, fs);
        if (kind == kSynth)
        {
            findKeys (s, fs);
            for (int i = 0; i < 6; ++i) { const float g = turn[i] + 0.5f * (i % 2 ? open : wide); ks[i] = std::sin (g); kc[i] = std::cos (g); }
        }
        if (kind == kBass) findString (s, fs);
        if (kind == kNone) { std::fill (pic.begin(), pic.end(), 0.0f); return; }
        for (int y = 0; y < H; ++y)
            for (int x = 0; x < W; ++x)
            {
                const float u = (((float) x + 0.5f) / W * 2.0f - 1.0f) * kAspect, v = ((float) y + 0.5f) / H * 2.0f - 1.0f;
                at = (size_t) (y * W + x);
                float l = 0.0f;
                switch (kind) { case kVoice: l = drawMouth (u, v, x, y); break; case kDrums: l = drawKit (u, v); break; case kBass: l = drawStrings (u, v); break; case kSynth: l = drawKeys (u, v); break; case kNone: break; }
                pic[(size_t) (y * W + x)] = std::clamp (l, 0.0f, 1.0f);
            }
        if (kind == kBass) drawHands();
    }

private:
    static constexpr float kAspect = 1.47f, kPi = 3.14159265f;
    static float sq (float a) { return a * a; }
    static float hyp (float a, float b) { return std::sqrt (a * a + b * b); }
    static float fexp (float v) { float t = std::max (0.0f, 1.0f + v / 64.0f); t *= t; t *= t; t *= t; t *= t; t *= t; return t * t; }   // e^v for v <= 0, within 0.005
    static float lerp (float a, float b, float t) { return a + (b - a) * t; }
    static float step (float e0, float e1, float x) { const float t = std::clamp ((x - e0) / (e1 - e0), 0.0f, 1.0f); return t * t * (3.0f - 2.0f * t); }
    static float inside (float d, float soft = 0.014f) { return step (soft, -soft, d); }
    static float ell (float x, float y, float a, float b) { const float k = std::sqrt (sq (x / a) + sq (y / b)); return (k - 1.0f) * std::min (a, b); }
    static float box (float x, float y, float hx, float hy, float r) { const float qx = std::abs (x) - hx + r, qy = std::abs (y) - hy + r; return hyp (std::max (qx, 0.0f), std::max (qy, 0.0f)) + std::min (std::max (qx, qy), 0.0f) - r; }
    static float limb (float x, float y, float ax, float ay, float bx, float by, float ra, float rb, float* along = nullptr)
    {
        const float dx = bx - ax, dy = by - ay, t = std::clamp (((x - ax) * dx + (y - ay) * dy) / (dx * dx + dy * dy), 0.0f, 1.0f);
        if (along != nullptr) *along = t;
        return hyp (x - ax - dx * t, y - ay - dy * t) - lerp (ra, rb, t);
    }
    static float hash (float a) { const float s = std::sin (a * 127.1f) * 43758.5f; return s - std::floor (s); }

    //== listening ===============================================================
    void listen (const float* s, double fs)
    {
        // the newest frame in three bands; every band against its own recent loudest, so a quiet track plays as well as a loud one
        const int n = std::min (kNeed, (int) (fs / 30.0));
        const float aL = (float) (1.0 - std::exp (-2.0 * kPi * 130.0 / fs)), aH = (float) (1.0 - std::exp (-2.0 * kPi * 5000.0 / fs)), aM = (float) (1.0 - std::exp (-2.0 * kPi * 350.0 / fs));
        double e[3] {}, all = 0.0, bright = 0.0; float last = s[std::max (0, kNeed - n - 1)];
        for (int i = kNeed - n; i < kNeed; ++i)
        {
            const float x = s[i];
            l1 += aL * (x - l1); l2 += aL * (l1 - l2); h1 += aH * (x - h1); m1 += aM * (x - m1);
            const float b[3] = { l2, h1 - m1, x - h1 };
            for (int k = 0; k < 3; ++k) e[k] += (double) b[k] * b[k];
            all += (double) x * x; bright += (double) sq (x - last); last = x;
        }
        const float lv = (float) std::sqrt (all / n);
        static constexpr float share[3] = { 0.15f, 0.25f, 0.05f };       // a band counts as struck only with a real part in the sound
        for (int k = 0; k < 3; ++k)
        {
            const float v = (float) std::sqrt (e[k] / n);
            top[k] = std::max ({ v, top[k] * 0.992f, 1.0e-4f });
            const float now = v / top[k], rise = now - was[k];
            was[k] = std::max (now, was[k] * 0.80f);
            if (rise > 0.22f && now > 0.30f && v > share[k] * lv) hit[k] = 1.0f; else hit[k] *= k == 2 ? 0.62f : 0.74f;
        }
        topAll = std::max ({ lv, topAll * 0.994f, 1.0e-4f });
        level = lv < 2.0e-4f ? 0.0f : lv / topAll;
        const float to = step (0.10f, 0.95f, level);
        open += (to - open) * (to > open ? 0.65f : 0.38f);
        const float br = lv > 2.0e-4f ? std::clamp ((float) (std::sqrt (bright / (all + 1e-12)) * fs / 48000.0) * 2.6f - 0.25f, 0.0f, 1.0f) : 0.4f;
        wide += (br - wide) * 0.3f;
        const float jump = level - slow; slow += 0.35f * (level - slow);
        pluck = (jump > 0.20f && pluck < 0.5f) ? 1.0f : pluck * 0.72f;
        ring = std::max (level, ring * 0.86f);
    }
    /** The newest samples taken down four times and windowed (the pitches looked for lie below 1 kHz). */
    void takeDown (const float* s)
    {
        for (int i = 0; i < kLow; ++i)
        {
            low[i] = 0.25f * (s[i * 4] + s[i * 4 + 1] + s[i * 4 + 2] + s[i * 4 + 3]) * window[i];
        }
    }
    float tone (double fs, double f) const
    {
        const double c = 2.0 * std::cos (2.0 * 3.14159265358979 * f * 4.0 / fs); double a = 0, b = 0;
        for (int i = 0; i < kLow; ++i) { const double q = low[i] + c * a - b; b = a; a = q; }
        return (float) (std::sqrt (std::max (0.0, a * a + b * b - c * a * b)) * 4.0 / kLow);
    }
    void findKeys (const float* s, double fs)
    {
        takeDown (s);
        float v[24] {}, most = 0.0f;
        for (int k = 0; k < 24; ++k)
        {
            const double f = 130.8128 * std::pow (2.0, k / 12.0);
            v[k] = tone (fs, f);
            if (k < 12) v[k] = std::max (v[k], tone (fs, f * 0.5)); else v[k] = std::max (v[k], tone (fs, f * 2.0));
            most = std::max (most, v[k]);
        }
        for (int k = 0; k < 24; ++k)
        {
            const bool peak = v[k] >= (k > 0 ? v[k - 1] : 0.0f) && v[k] >= (k < 23 ? v[k + 1] : 0.0f);
            const bool down = most > 5.0e-4f && peak && v[k] > most * (key[k] > 0.5f ? 0.25f : 0.38f);
            key[k] += ((down ? 1.0f : 0.0f) - key[k]) * (down ? 0.65f : 0.4f);
        }
    }
    void findString (const float* s, double fs)
    {
        takeDown (s);
        float v[29], most = 0.0f;
        for (int k = 0; k < 29; ++k) { v[k] = tone (fs, 41.2034 * std::pow (2.0, k / 12.0)); most = std::max (most, v[k]); }
        if (most < 5.0e-4f) return;
        int n = 0; while (n < 28 && ! (v[n] > 0.45f * most && v[n] >= v[n + 1])) ++n;
        str = std::min (3, n / 5); fret = n - 5 * str;
        fretX += (((float) fret) - fretX) * 0.5f;
    }

    //== the programmes ==========================================================
    float drawMouth (float x, float y, int col, int row)
    {
        x += 0.02f * std::sin ((float) count * 0.05f); y += 0.03f + 0.015f * std::sin ((float) count * 0.037f) - 0.05f * open;
        const float o = open, a = 0.60f + 0.20f * wide * (1.0f - 0.3f * o) - 0.14f * o * (1.0f - wide), A = a + 0.17f;
        if (row == 0)                                                  // the edges of the lips hang on the column only
        {
            const float xi = std::clamp (1.0f - sq (x / a), 0.0f, 1.0f), xo = std::clamp (1.0f - sq (x / A), 0.0f, 1.0f);
            const float innerU = -(0.012f + 0.26f * o) * std::pow (xi, 0.75f), innerL = (0.012f + 0.50f * o) * std::pow (xi, 0.62f);
            const float outerU = -(0.24f + 0.25f * o) * std::pow (xo, 0.80f) + 0.055f * fexp (-sq (x / 0.11f)) - 0.018f * fexp (-sq ((std::abs (x) - 0.17f) / 0.10f));
            const float outerL = (0.31f + 0.50f * o) * std::pow (xo, 0.66f);
            edge[col] = { xi, innerU, innerL, outerU, outerL, 0.030f * std::sin (x * 46.0f + 2.5f * std::sin (x * 9.0f)) + 0.018f * std::sin (x * 83.0f) };
        }
        const auto [xi, innerU, innerL, outerU, outerL, crease] = edge[col];
        // the face around it, lit from the upper left
        float face = 0.56f - 0.10f * x - 0.20f * sq (x / kAspect) - 0.05f * y;
        face += 0.05f * fexp (-sq ((x + 0.085f) / 0.05f)) * step (-0.30f, -0.62f, y) - 0.10f * fexp (-sq (x / 0.055f)) * step (-0.24f, -0.58f, y);   // the groove under the nose
        face -= 0.26f * fexp (-sq ((y - outerL - 0.09f) / 0.07f)) * fexp (-sq (x / 0.42f));                                                    // shade under the lower lip
        face += 0.08f * fexp (-sq ((y - outerL - 0.30f) / 0.14f)) * fexp (-sq ((x + 0.05f) / 0.4f));                                        // the chin
        face -= 0.22f * fexp (-(sq ((std::abs (x) - A - 0.02f) / 0.10f) + sq (y / 0.13f)));                                                   // the corners
        face -= 0.14f * fexp (-sq ((std::abs (x) - A - 0.20f - 0.10f * y) / 0.05f)) * step (-0.75f, 0.1f, y) * (0.4f + 0.6f * wide);         // the cheek folds
        if (y < -0.80f) face -= 0.38f * step (-0.80f, -0.98f, y) * fexp (-sq ((std::abs (x) - 0.17f) / 0.10f));                                // the nostrils
        float l = face;
        if (std::abs (x) < A)
        {
            const float lipU = inside (std::max (outerU - y, y - innerU), 0.012f), lipL = inside (std::max (innerL - y, y - outerL), 0.012f);
            if (lipU > 0.0f) { const float t = std::clamp ((y - outerU) / std::max (0.02f, innerU - outerU), 0.0f, 1.0f);
                const float c = 0.27f - 0.15f * t + 0.10f * fexp (-sq ((t - 0.10f) / 0.12f)) + crease * t - 0.06f * x; l = lerp (l, c, lipU); }
            if (lipL > 0.0f) { const float t = std::clamp ((y - innerL) / std::max (0.02f, outerL - innerL), 0.0f, 1.0f);
                float c = 0.22f + 0.15f * std::sin (kPi * std::pow (t, 0.8f)) + crease * (1.0f - t) - 0.06f * x;
                c += 0.44f * fexp (-sq ((t - 0.36f) / 0.15f)) * (fexp (-sq ((x + 0.15f) / 0.13f)) + 0.45f * fexp (-sq ((x - 0.14f) / 0.08f)));     // wet light
                l = lerp (l, c, lipL); }
            const float in = inside (std::max (innerU - y, y - innerL), 0.010f) * step (0.0f, 0.06f, xi);
            if (in > 0.0f)
            {
                float c = 0.035f;
                // tongue, then the teeth over it
                const float ton = inside (ell (x - 0.01f, y - innerL - 0.02f + 0.04f * wide, a * 0.64f, 0.24f * o + 0.02f), 0.03f);
                c = lerp (c, 0.30f + 0.12f * fexp (-sq ((x + 0.10f) / 0.16f)) - 0.14f * fexp (-sq (x / 0.025f)), ton);
                const float arc = std::sqrt (std::max (0.0f, 1.0f - sq (x / (a * 0.96f))));
                const float tw = 0.145f * (1.0f - 0.22f * std::abs (x)), i = x / tw, f = std::abs (i - std::round (i)), gap = step (0.5f, 0.44f, f);     // a gap between the two front ones
                const float edgeU = -0.26f * o * 0.96f + 0.155f * std::min (1.0f, o * 3.0f) * (1.0f - 0.10f * f) + 0.05f * sq (x / a), edgeL = innerL - 0.075f * o * arc - 0.02f;
                const float tooth = (0.93f - 0.35f * sq (x / a) - 0.9f * sq (f) * 0.35f) * lerp (0.45f, 1.0f, gap);
                if (o > 0.04f) { c = lerp (c, tooth * step (innerU - 0.02f, innerU + 0.06f, y + 0.02f), inside (y - edgeU, 0.012f) * step (0.04f, 0.16f, o));
                                 c = lerp (c, 0.62f * tooth, inside (edgeL - y, 0.012f) * step (0.45f, 0.75f, o) * step (0.55f, 0.40f, std::abs (x) / a)); }
                l = lerp (l, c, in);
            }
        }
        l = std::max (0.0f, l);
        return 1.10f * l * std::sqrt (std::sqrt (l));                    // l^1.25
    }

    float drawKit (float x, float y) const
    {
        const float k = hit[0], sn = hit[1], hh = hit[2];
        // a dark stage, a spot from above, a riser
        float l = 0.09f + 0.20f * fexp (-(sq (x / 0.95f) + sq ((y + 0.2f) / 0.9f)));
        if (y > 0.80f) l = 0.24f - 0.10f * std::abs (x) + 0.03f * std::sin (x * 60.0f);
        auto put = [&] (float d, float c, float soft = 0.012f) { l = lerp (l, c, inside (d, soft)); };
        // a drum standing: body with hardware, its top head seen from a little above
        auto drum = [&] (float cx, float cy, float a, float h, float lit)
        {
            const float bx = x - cx; if (std::abs (bx) > a * 1.03f + 0.02f || y < cy - a * 0.27f - 0.02f || y > cy + h + 0.09f) return;
            const float side = std::sqrt (std::max (0.0f, 1.0f - sq (bx / a)));
            const float d = std::max ({ std::abs (bx) - a, cy - y, y - (cy + h + 0.07f * side * a / 0.3f) });
            float c = 0.30f + 0.50f * fexp (-sq ((bx / a + 0.45f) / 0.26f)) + 0.10f * fexp (-sq ((bx / a - 0.6f) / 0.15f));
            const float lug = std::abs (bx / a * 2.5f - std::round (bx / a * 2.5f)); if (lug < 0.09f) c += 0.22f;
            put (d, c);
            put (ell (bx, y - cy, a * 1.03f, a * 0.27f), 0.85f); put (ell (bx, y - cy, a * 0.94f, a * 0.225f), 0.66f + 0.40f * lit - 0.10f * (bx / a));
        };
        auto cymbal = [&] (float cx, float cy, float a, float b, float tilt, float lit)
        {
            if (std::abs (x - cx) > a + 0.04f || std::abs (y - cy) > 0.16f) return;
            const float ct = std::cos (tilt), st = std::sin (tilt), px = (x - cx) * ct + (y - cy) * st, py = -(x - cx) * st + (y - cy) * ct;
            const float g = std::atan2 (py / b, px / a);
            put (ell (px, py, a, b), 0.62f + 0.34f * std::pow (std::abs (std::cos (g * 1.0f + 0.9f)), 6.0f) + 0.35f * lit + 0.04f * std::sin (hyp (px / a, py / b) * 40.0f));
            put (ell (px, py + 0.02f, a * 0.17f, b * 0.8f), 0.78f);
        };
        if (x < -0.95f) put (limb (x, y, -1.02f, -0.22f, -1.02f, 0.86f, 0.012f, 0.014f), 0.45f);                 // stands
        if (x > 0.90f) put (limb (x, y, 1.02f, -0.50f, 0.96f, 0.86f, 0.012f, 0.014f), 0.45f);
        drum (-0.31f, -0.36f + 0.012f * sn, 0.25f, 0.26f, 0.0f); drum (0.31f, -0.36f, 0.27f, 0.28f, 0.0f);
        drum (0.86f, 0.16f, 0.30f, 0.50f, 0.25f * k);
        // the kick, its front head moving
        {
            const float d = hyp (x, y - 0.36f), r = 0.50f;
            if (d < r + 0.02f)
            {
            put (d - r, 0.95f - 0.35f * step (-0.2f, 0.5f, y - 0.36f)); put (d - r + 0.035f, 0.10f);
            const float wave = k * 0.16f * std::sin (d * 34.0f - (1.0f - k) * 16.0f);
            put (d - r + 0.055f, 0.66f + 0.30f * k - 0.16f * d - 0.10f * x + wave); put (std::abs (d - 0.30f) - 0.008f, 0.22f);
            put (d - 0.13f - 0.02f * k, 0.10f + 0.10f * k);
            }
            if (y > 0.55f && std::abs (x) < 0.65f) for (float s : { -1.0f, 1.0f }) put (limb (x, y, 0.43f * s, 0.62f, 0.58f * s, 0.88f, 0.014f, 0.016f), 0.60f);
        }
        drum (-0.74f, 0.20f + 0.015f * sn, 0.27f, 0.20f, sn);
        cymbal (-1.02f, -0.20f + 0.02f * hh, 0.30f, 0.045f, 0.03f, 0.0f); cymbal (-1.02f, -0.27f - 0.02f * (1.0f - hh), 0.30f, 0.045f, -0.03f - 0.05f * hh * std::sin ((float) count * 2.1f), hh);
        cymbal (1.02f, -0.56f, 0.38f, 0.07f, 0.16f + 0.10f * k * std::sin ((float) count * 1.3f), 0.5f * k);
        // the sticks: up between the hits, down on them
        auto stick = [&] (float hx, float hy, float tx, float ty, float down)
        {
            if (x > hx * 1.02f + 0.18f || x < tx - 0.10f) return;
            const float lift = 0.42f * (1.0f - step (0.15f, 0.75f, down)), ex = tx + 0.10f * lift, ey = ty - lift; float t = 0;
            // the forearm, round and lit from the left, narrowing to the wrist
            const float ax = hx * 1.02f + 0.06f; float ta = 0;
            const float da = limb (x, y, hx + 0.01f, hy - 0.05f, ax, -1.2f, 0.048f, 0.088f, &ta);
            if (da < 0.02f) { const float rr = lerp (0.048f, 0.088f, ta), side = std::clamp (-da / rr, 0.0f, 1.0f), across = (x - lerp (hx + 0.01f, ax, ta)) / rr;
                              put (da, 0.20f + 0.36f * std::sqrt (side) - 0.14f * across + 0.05f * fexp (-sq ((ta - 0.15f) / 0.08f))); }
            const float d = limb (x, y, hx, hy, ex, ey, 0.024f, 0.013f, &t);
            put (d, 0.95f - 0.15f * t); put (ell (x - ex, y - ey, 0.030f, 0.020f), 1.0f);
            // the fist around the stick: four knuckles in a row, the thumb laid over the stick
            const float sx = ex - hx, sy = ey - hy, sl = hyp (sx, sy), ux = sx / sl, uy = sy / sl, fx = x - hx, fy = y - hy;
            const float fa = fx * ux + fy * uy, fb = -fx * uy + fy * ux;
            const float fist = box (fa + 0.005f, fb, 0.050f, 0.066f, 0.035f);
            if (fist < 0.02f)
            {
                const float side = std::clamp (-fist / 0.05f, 0.0f, 1.0f);
                float c = 0.26f + 0.36f * std::sqrt (side) - 0.10f * fb / 0.066f;
                const float row = fb / 0.033f + 2.0f, kn = std::abs (row - std::round (row));
                c += 0.14f * fexp (-sq ((fa + 0.030f) / 0.016f)) * (1.0f - 2.0f * kn) - 0.10f * fexp (-sq (kn / 0.08f)) * step (0.0f, -0.03f, fa);   // knuckles, the gaps between the fingers
                put (fist, std::clamp (c, 0.05f, 0.9f));
                const float thumb = limb (fa, fb, -0.035f, -0.050f, 0.040f, -0.012f, 0.024f, 0.020f);
                put (thumb, 0.30f + 0.32f * std::clamp (-thumb / 0.022f, 0.0f, 1.0f));
                put (ell (fa - 0.048f, fb + 0.010f, 0.012f, 0.010f), 0.70f);                                               // the thumbnail
            }
        };
        stick (-0.28f, -0.30f, -0.70f, 0.18f, sn); stick (-0.58f, -0.62f, -0.98f, -0.30f, hh);
        return l;
    }

    float drawStrings (float x, float y)
    {
        x = -x;                                                       // the neck to the right, as one faces the player
        // the body of the bass close up: lacquered wood, neck at the left, pick-up, bridge side at the right
        // what does not move (wood, fingerboard, frets, pick-up, bridge) is drawn once and kept
        float l = still[at];
        auto put = [&] (float d, float c, float soft = 0.012f) { l = lerp (l, c, inside (d, soft)); };
        if (l < 0.0f)
        {
        l = 0.20f + 0.05f * std::sin (y * 21.0f + 1.6f * std::sin (x * 2.1f + y * 3.0f)) + 0.03f * std::sin (y * 57.0f + x * 3.0f) + 0.16f * fexp (-sq ((x - 0.5f + y * 0.6f) / 0.35f));
        if (x < -0.18f)
        {
            put (std::max (x + 0.20f, std::abs (y) - 0.80f), 0.125f + 0.02f * std::sin (x * 50.0f + y * 4.0f));                      // the fingerboard
            for (int f = 0; f < 5; ++f) { const float fx = -1.32f + 0.27f * (float) f - 0.006f * (float) (f * f); put (std::max (std::abs (x - fx) - 0.011f, std::abs (y) - 0.80f), 0.74f, 0.008f); }
            put (hyp (x + 0.92f, y) - 0.05f, 0.82f);
        }
        put (box (x - 0.42f, y, 0.15f, 0.84f, 0.05f), 0.075f + 0.08f * step (0.06f, -0.14f, x - 0.42f));                              // the pick-up and its poles
        if (std::abs (x - 0.42f) < 0.05f) for (int i = 0; i < 4; ++i) for (float s : { -0.06f, 0.06f }) { const float py = -0.57f + 0.38f * (float) i; put (hyp (x - 0.42f, y - py - s) - 0.032f, 0.60f - 2.0f * (x - 0.42f)); }
        put (box (x - 1.28f, y, 0.10f, 0.86f, 0.03f), 0.66f - 1.2f * (x - 1.28f));
        still[at] = l;
        }
        // the strings: thick at the bottom (E), thin at the top (G); the one that sounds blurs into its swing
        const float stop = -1.32f + 0.27f * fretX - 0.006f * fretX * fretX;
        for (int i = 0; i < 4; ++i)
        {
            const float sy = -0.57f + 0.38f * (float) i, th = 0.031f - 0.0055f * (float) i; float amp = 0.0f, off = 0.0f;
            if (std::abs (y - sy) > 0.20f) continue;
            if (i == str) { const float u = std::clamp ((x - stop) / (1.2f - stop), 0.0f, 1.0f); amp = 0.085f * ring * std::sin (kPi * u); off = amp * 0.8f * std::sin ((float) count * 2.4f + 3.0f * u); }
            put (std::abs (y - sy - 0.05f) - th, l * 0.45f, 0.03f);                                                                       // its shadow
            if (amp > 0.004f) l = lerp (l, 0.74f, 0.42f * inside (std::abs (y - sy) - amp - th * 0.6f, 0.02f));
            const float yy = (y - sy - off) / th;
            if (std::abs (yy) < 2.0f) put (std::abs (y - sy - off) - th, 0.40f + 0.55f * fexp (-sq ((yy + 0.35f) / 0.35f)) + (i < 3 ? 0.08f * std::sin (x * 150.0f + yy) : 0.0f), 0.008f);
        }
        return l;
    }

    /** The bass player's hands, laid over the picture: each shape is drawn over its own box only (the picture's x mirrored, as drawStrings sees it). */
    void drawHands()
    {
        const float stop = -1.32f + 0.27f * fretX - 0.006f * fretX * fretX;
        auto over = [&] (float x0, float x1, float y0, float y1, auto&& paint)
        {
            const int c0 = std::max (0, (int) std::floor (((-x1 / kAspect) + 1.0f) * 0.5f * W - 0.5f)), c1 = std::min (W - 1, (int) std::ceil (((-x0 / kAspect) + 1.0f) * 0.5f * W - 0.5f));
            const int r0 = std::max (0, (int) std::floor ((y0 + 1.0f) * 0.5f * H - 0.5f)), r1 = std::min (H - 1, (int) std::ceil ((y1 + 1.0f) * 0.5f * H - 0.5f));
            for (int py = r0; py <= r1; ++py)
                for (int px = c0; px <= c1; ++px)
                {
                    const float x = -(((float) px + 0.5f) / W * 2.0f - 1.0f) * kAspect, y = ((float) py + 0.5f) / H * 2.0f - 1.0f;
                    float& l = pic[(size_t) (py * W + px)];
                    paint (x, y, l);
                    l = std::clamp (l, 0.0f, 1.0f);
                }
        };
        // the hands, seen from the front of the bass: real fingers, three joints each, a nail at the tip, creases over the knuckles, the back
        // of the hand at the edge of the picture; the fretting hand comes up from under the neck, the plucking hand down from above
        const float target = -0.57f + 0.38f * (float) str;
        auto finger = [&] (float bx, float by, float tx, float ty, float r, float bend)
        {
            const float dx = tx - bx, dy = ty - by, len = hyp (dx, dy), ux = dx / len, uy = dy / len, nx = -uy, ny = ux;
            const float j1x = bx + dx * 0.50f + nx * bend * len * 0.13f, j1y = by + dy * 0.50f + ny * bend * len * 0.13f;
            const float j2x = bx + dx * 0.79f + nx * bend * len * 0.07f, j2y = by + dy * 0.79f + ny * bend * len * 0.07f;
            const float px[4] = { bx, j1x, j2x, tx }, py[4] = { by, j1y, j2y, ty }, pr[4] = { r * 1.18f, r * 1.04f, r * 0.94f, r * 0.80f };
            over (std::min (bx, tx) - 0.12f, std::max (bx, tx) + 0.12f, std::min (by, ty) - 0.12f, std::max (by, ty) + 0.12f, [&] (float x, float y, float& l)
            {
            auto put = [&] (float d, float c, float soft) { l = lerp (l, c, inside (d, soft)); };
            float d = 1.0e9f, segT = 0.0f, rr = r; int seg = 0;
            for (int k = 0; k < 3; ++k)
            {
                float t = 0.0f; const float dk = limb (x, y, px[k], py[k], px[k + 1], py[k + 1], pr[k], pr[k + 1], &t);
                if (dk < d) { d = dk; segT = t; seg = k; rr = lerp (pr[k], pr[k + 1], t); }
            }
            if (d > 0.012f) { l = lerp (l, l * 0.55f, 0.55f * inside (d - 0.03f, 0.035f)); return; }       // the soft shade it throws on the wood
            // round skin, lit from the upper left; the side away from the light goes warm-dark, a thin rim of light on the far edge
            const float across = ((x - (px[seg] + (px[seg + 1] - px[seg]) * segT)) * nx + (y - (py[seg] + (py[seg + 1] - py[seg]) * segT)) * ny) / rr;
            const float lit = std::clamp (-0.62f * across * (nx < 0 ? -1.0f : 1.0f) - 0.2f, -1.0f, 1.0f), side = std::clamp (-d / rr, 0.0f, 1.0f);
            float c = 0.24f + 0.44f * std::sqrt (side) + 0.14f * lit;
            // creases over the two knuckles: three short lines across the finger
            for (int k = 1; k < 3; ++k)
            {
                const float along = (x - px[k]) * ux + (y - py[k]) * uy;
                c -= (k == 1 ? 0.11f : 0.08f) * fexp (-sq ((along - 0.006f) / 0.010f)) * side;
                c += 0.07f * fexp (-sq ((along + 0.03f) / 0.035f)) * side;                                            // the knuckle stands up a little
            }
            // the nail: a pale shield at the tip, a darker rim, a lighter moon at its root
            const float na = (x - tx) * ux + (y - ty) * uy + pr[3] * 0.45f, nb = (x - tx) * nx + (y - ty) * ny;
            const float nail = ell (na - pr[3] * 0.15f, nb, pr[3] * 0.95f, pr[3] * 0.60f);
            if (nail < 0.01f)
            {
                c = lerp (c, c + 0.10f + 0.10f * fexp (-sq ((nb + pr[3] * 0.2f) / (pr[3] * 0.18f))), inside (nail, 0.008f));
                c -= 0.07f * fexp (-sq (nail / 0.008f));
            }
            put (d, std::clamp (c, 0.05f, 0.9f), 0.010f);
            });
        };
        auto back = [&] (float cx, float cy, float ax, float ay, float knuckles)
        {   // the back of the hand, and the knuckles where the fingers leave it
            over (cx - ax - 0.1f, cx + ax + 0.1f, cy - ay - 0.1f, cy + ay + 0.1f, [&] (float x, float y, float& l)
            {
            auto put = [&] (float d, float c, float soft) { l = lerp (l, c, inside (d, soft)); };
            const float d = ell (x - cx, y - cy, ax, ay); if (d > 0.08f) return;
            l = lerp (l, l * 0.45f, 0.8f * inside (ell (x - cx - 0.04f, y - cy - 0.05f, ax, ay), 0.05f));
            const float side = std::clamp (-d / std::min (ax, ay), 0.0f, 1.0f);
            float c = 0.34f + 0.26f * std::sqrt (side) - 0.10f * (x - cx) / ax + 0.03f * std::sin (y * 40.0f + x * 13.0f);
            c += 0.09f * fexp (-sq ((y - knuckles) / 0.05f)) * (0.5f + 0.5f * std::cos ((x - cx) * 36.0f)) - 0.05f * fexp (-sq ((y - knuckles - (knuckles > cy ? -0.09f : 0.09f)) / 0.04f));   // the row of knuckles, a dip behind it
            put (d, std::clamp (c, 0.05f, 0.85f), 0.014f);
            });
        };
        // fretting: the hand comes into the picture from below the neck; the index presses behind the fret, the others hang over the next strings, curled
        const float hover = target < 0.2f ? 0.24f : -0.24f;
        back (stop - 0.36f, 1.08f, 0.42f, 0.30f, 0.84f);
        finger (stop - 0.60f, 0.86f, stop - 0.66f, target + 0.30f * hover + 0.26f, 0.066f, 0.3f);     // little finger, the shortest
        finger (stop - 0.44f, 0.82f, stop - 0.46f, target + 0.55f * hover + 0.06f, 0.074f, 0.2f);   // ring
        finger (stop - 0.27f, 0.80f, stop - 0.25f, target + 0.70f * hover - 0.04f, 0.080f, -0.1f);  // middle, the longest
        finger (stop - 0.10f, 0.84f, stop - 0.06f, target, 0.078f, -0.35f);                           // index, on the string
        // plucking: from above; index and middle take turns at each attack, the thumb rests on the pick-up
        back (0.14f, -1.10f, 0.42f, 0.30f, -0.86f);
        finger (0.48f, -0.90f, 0.45f, -0.72f, 0.090f, 0.0f);                                           // the thumb, resting on the pick-up
        finger (0.27f, -0.84f, 0.20f, target - 0.12f + 0.20f * pluck, 0.082f, 0.3f);                  // index
        finger (0.08f, -0.82f, 0.00f, target - 0.24f + 0.07f * pluck, 0.084f, 0.3f);                  // middle
        finger (-0.11f, -0.84f, -0.20f, std::min (-0.46f, target - 0.40f), 0.077f, 0.4f);            // ring, curled away
    }

    float drawKeys (float x, float y) const
    {
        // the synth from the player's side: a panel of knobs and a small scope of lights, two octaves under it
        float l = 0.16f - 0.04f * y;
        auto put = [&] (float d, float c, float soft = 0.012f) { l = lerp (l, c, inside (d, soft)); };
        const float py = -0.60f;
        if (std::abs (y - py) < 0.13f && x < 0.26f)
        {
            const int i = std::clamp ((int) std::round ((x + 1.18f) / 0.26f), 0, 5);
            const float cx = -1.18f + 0.26f * (float) i, d = hyp (x - cx, y - py);
            put (d - 0.105f, 0.07f); put (d - 0.088f, 0.34f - 0.9f * (y - py) - 0.6f * (x - cx)); put (limb (x, y, cx + 0.02f * ks[i], py - 0.02f * kc[i], cx + 0.075f * ks[i], py - 0.075f * kc[i], 0.010f, 0.010f), 0.98f, 0.008f);
        }
        if (x > 0.36f && y < -0.40f) put (box (x - 0.86f, y - py, 0.46f, 0.17f, 0.03f), 0.04f);
        if (x > 0.42f && x < 1.31f && std::abs (y - py) < 0.17f)
        {
            const int i = std::clamp ((int) std::round ((x - 0.47f) / 0.071f), 0, 11), r = std::clamp ((int) std::round ((y - py + 0.125f) / 0.05f), 0, 5);
            const float v = std::max (key[i], key[i + 12]) * (0.55f + 0.45f * level), cx = 0.47f + 0.071f * (float) i;
            put (box (x - cx, y - py + 0.125f - 0.05f * (float) r, 0.026f, 0.017f, 0.004f), (float) (5 - r) < 6.0f * v ? 1.0f : 0.15f, 0.008f);
        }
        const float top = -0.30f, bottom = 0.90f, ww = 2.0f * 1.40f / 14.0f;
        if (y < -0.37f) return l;
        put (box (x, y - 0.34f, 1.44f, 0.68f, 0.02f), 0.05f);
        if (y > top && y < bottom + 0.05f && std::abs (x) < 1.40f)
        {
            static const int white[7] = { 0, 2, 4, 5, 7, 9, 11 };
            const int w = std::clamp ((int) ((x + 1.40f) / ww), 0, 13); const float down = key[12 * (w / 7) + white[w % 7]], cx = -1.40f + ww * ((float) w + 0.5f), end = bottom - 0.035f * down;
            const float d = box (x - cx, y - 0.5f * (top + end), ww * 0.5f - 0.007f, 0.5f * (end - top), 0.018f);
            float c = 0.86f - 0.10f * (x + 1.4f) / 2.8f - 0.34f * down - 0.35f * step (top + 0.22f, top, y); c -= 0.30f * down * step (ww * 0.22f, ww * 0.5f, std::abs (x - cx + 0.02f));
            if (y > end - 0.075f) c *= 0.72f;                                                                                              // the front edge
            put (d, c, 0.008f);
            static const int black[5] = { 1, 3, 6, 8, 10 }; static const float at[5] = { 0.93f, 2.07f, 3.90f, 5.0f, 6.10f };
            for (int o = 0; o < 2; ++o) for (int b = 0; b < 5; ++b)
            {
                const float bx = -1.40f + ww * (7.0f * (float) o + at[b]), bd = key[12 * o + black[b]], be = 0.42f - 0.02f * bd;
                if (y > 0.5f || std::abs (x - bx) > ww * 0.5f) continue;
                put (box (x - bx - 0.018f * (1.0f - bd), y - 0.5f * (top + be) - 0.02f * (1.0f - bd), ww * 0.30f, 0.5f * (be - top), 0.02f), 0.30f, 0.03f);   // its shadow on the white ones
                put (box (x - bx, y - 0.5f * (top + be), ww * 0.29f, 0.5f * (be - top), 0.018f), 0.07f, 0.008f);
                put (box (x - bx, y - 0.5f * (top + be) + 0.035f, ww * 0.20f, 0.5f * (be - top) - 0.05f, 0.015f), (0.25f + 0.22f * step (be - 0.22f, be - 0.07f, y)) * (1.0f - 0.45f * bd), 0.012f);
            }
        }
        return l;
    }

    static constexpr int kLow = kNeed / 4;
    std::vector<float> pic;
    struct Edge { float xi, innerU, innerL, outerU, outerL, crease; };
    Edge edge[W] {};
    float window[kLow] {}, low[kLow] {}, turn[6] {}, ks[6] {}, kc[6] {};
    int count = 0, str = 0, fret = 0;
    std::vector<float> still = std::vector<float> ((size_t) (W * H), -1.0f);   // the bass's parts that do not move
    size_t at = 0;
    float l1 = 0, l2 = 0, h1 = 0, m1 = 0, top[3] { 1e-4f, 1e-4f, 1e-4f }, was[3] {}, hit[3] {}, topAll = 1e-4f, level = 0, slow = 0, open = 0, wide = 0.4f, pluck = 0, ring = 0, fretX = 0, key[24] {};
};
