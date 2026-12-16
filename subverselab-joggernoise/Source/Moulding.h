#pragma once

#include <JuceHeader.h>
#include <cmath>
#include <vector>

/** Light past full goes towards white instead of clipping a channel: yellow stays yellow, it does not turn to lemon. */
inline void keepHue (float& r, float& g, float& b)
{
    const float m = std::max ({ r, g, b });
    if (m <= 1.0f) return;
    const float w = std::min (0.6f, (m - 1.0f) * 0.55f);
    for (auto* c : { &r, &g, &b }) { *c /= m; *c += (1.0f - *c) * w; }
}

/*  The moulded parts of the panel. The whole face is one relief (a height for every pixel and a material), lit by one lamp
    from the upper left with real cast shadows, contact shade in the corners and a soft window in the glossy parts, so every
    part sits in the same light. Built once per display scale; nothing here runs while the panel moves. */
class Relief
{
public:
    struct Material { float r, g, b, gloss, shine, grain; };       // colour, sharpness and strength of the highlight, surface grain
    using R = juce::Rectangle<float>;

    Relief (int w, int h, float s) : W (juce::roundToInt ((float) w * s)), H (juce::roundToInt ((float) h * s)), S (s),
        z ((size_t) (W * H), 0.0f), cast ((size_t) (W * H), 0.0f), mat ((size_t) (W * H), 0) {}

    int material (Material m) { mats.push_back (m); return (int) mats.size() - 1; }
    void fill (int m) { std::fill (mat.begin(), mat.end(), (juce::uint8) m); }

    /** A rounded plate: inside its outline the surface goes to 'to' over an edge 'edge' wide (round = a rolled edge, else a straight slope).
        m < 0 keeps the material that is there. */
    void plate (R box, float radius, float to, float edge, int m, bool round = true, float shear = 0.0f)
    {
        shape (box.expanded (2.0f + std::abs (shear) * box.getHeight(), 2.0f), [=] (float x, float y)
        {
            const float px = x - box.getCentreX() + shear * (y - box.getCentreY());
            const float qx = std::abs (px) - box.getWidth() * 0.5f + radius, qy = std::abs (y - box.getCentreY()) - box.getHeight() * 0.5f + radius;
            return std::sqrt (juce::square (std::max (0.0f, qx)) + juce::square (std::max (0.0f, qy))) + std::min (0.0f, std::max (qx, qy)) - radius;
        }, to, edge, m, round);
    }
    void disc (float cx, float cy, float r, float to, float edge, int m, bool round = true)
    {
        shape (R (cx - r, cy - r, 2 * r, 2 * r).expanded (2.0f), [=] (float x, float y) { return std::hypot (x - cx, y - cy) - r; }, to, edge, m, round);
    }
    /** A thin groove along a rounded outline. */
    void groove (R box, float radius, float width, float depth)
    {
        const R b = box;
        area (b.expanded (width), [&] (float x, float y, size_t i)
        {
            const float qx = std::abs (x - b.getCentreX()) - b.getWidth() * 0.5f + radius, qy = std::abs (y - b.getCentreY()) - b.getHeight() * 0.5f + radius;
            const float d = std::abs (std::sqrt (juce::square (std::max (0.0f, qx)) + juce::square (std::max (0.0f, qy))) + std::min (0.0f, std::max (qx, qy)) - radius);
            if (d < width) z[i] -= depth * 0.5f * (1.0f + std::cos (juce::MathConstants<float>::pi * d / width));
        });
    }
    /** Something standing on the panel that is drawn elsewhere (a knob): it only throws a shadow here. */
    void caster (float cx, float cy, float r, float height)
    {
        area (R (cx - r, cy - r, 2 * r, 2 * r), [&] (float x, float y, size_t i) { if (std::hypot (x - cx, y - cy) < r) cast[i] = std::max (cast[i], height); });
    }

    juce::Image render() const
    {
        juce::Image img (juce::Image::ARGB, W, H, true);
        juce::Image::BitmapData d (img, juce::Image::BitmapData::writeOnly);
        std::vector<float> top (z);
        for (size_t i = 0; i < top.size(); ++i) top[i] = std::max (top[i], z[i] + cast[i]);
        std::vector<float> wide (top), near (z);
        blur (wide, juce::roundToInt (5.0f * S)); blur (wide, juce::roundToInt (5.0f * S));
        blur (near, juce::roundToInt (1.4f * S)); blur (near, juce::roundToInt (1.4f * S));
        // the grain of the moulds: a fine random surface, a little smoothed so it reads as texture, not as pixels
        std::vector<float> grain (z.size());
        { juce::Random rnd (11); for (auto& g : grain) g = rnd.nextFloat() - 0.5f; if (S > 1.5f) blur (grain, 1); }
        const float lx = -0.36f, ly = -0.62f, lz = 0.70f;                      // the lamp
        const float hx = lx, hy = ly, hz = lz + 1.0f, hl = std::sqrt (hx * hx + hy * hy + hz * hz);
        const int steps = juce::roundToInt (11.0f * S);
        const float ll = std::hypot (lx, ly), dx = lx / ll, dy = ly / ll, rise = lz / ll / S;
        for (int y = 0; y < H; ++y)
        {
            auto* dst = reinterpret_cast<juce::PixelARGB*> (d.getLinePointer (y));
            for (int x = 0; x < W; ++x)
            {
                const size_t i = (size_t) (y * W + x);
                const auto& m = mats[mat[i]];
                const size_t xl = i - (x > 0), xr = i + (x < W - 1), yu = y > 0 ? i - (size_t) W : i, yd = y < H - 1 ? i + (size_t) W : i;
                const float gx = (z[xr] - z[xl]) * 0.5f * S + (grain[xr] - grain[xl]) * m.grain, gy = (z[yd] - z[yu]) * 0.5f * S + (grain[yd] - grain[yu]) * m.grain;
                const float n = 1.0f / std::sqrt (gx * gx + gy * gy + 1.0f), nx = -gx * n, ny = -gy * n, nz = n;
                float shade = 0.0f;
                for (int t = 2; t <= steps; ++t)
                {
                    const int sx = x + juce::roundToInt (dx * (float) t), sy = y + juce::roundToInt (dy * (float) t);
                    if (sx < 0 || sy < 0 || sx >= W || sy >= H) break;
                    const float over = top[(size_t) (sy * W + sx)] - z[i] - rise * (float) t;
                    if (over > 0.0f) shade = std::max (shade, std::min (1.0f, over / (1.0f + 0.16f * (float) t / S)));
                }
                const float ao = juce::jlimit (0.0f, 0.55f, 0.045f * (wide[i] - z[i])) + juce::jlimit (0.0f, 0.45f, 0.20f * (near[i] - z[i]));
                const float diff = std::max (0.0f, nx * lx + ny * ly + nz * lz) / lz;
                const float u = (float) x / (float) W, v = (float) y / (float) H;
                const float pool = 1.05f - 0.16f * v - 0.10f * juce::square (u - 0.42f);          // the lamp's pool over the whole panel
                const float lit = (0.36f + 0.64f * diff * (1.0f - 0.72f * shade)) * (1.0f - ao) * pool;
                const float spec = m.shine * std::pow (std::max (0.0f, (nx * hx + ny * hy + nz * hz) / hl), m.gloss) * (1.0f - 0.85f * shade) * (1.0f - ao);
                const float sky = m.shine * 0.30f * juce::jlimit (0.0f, 1.0f, -ny * 1.6f) * (1.0f - ao);  // the upper edges catch the room
                auto b8 = [] (float q) { return (juce::uint8) (255.0f * juce::jlimit (0.0f, 1.0f, q)); };
                float cr = m.r * lit + spec + sky, cg = m.g * lit + spec + sky, cb = m.b * lit + spec + sky;
                keepHue (cr, cg, cb);
                dst[x].setARGB (255, b8 (cr), b8 (cg), b8 (cb));
            }
        }
        return img;
    }

private:
    template <typename F> void area (R box, F&& f)
    {
        const int x0 = std::max (0, (int) std::floor (box.getX() * S)), x1 = std::min (W, (int) std::ceil (box.getRight() * S));
        const int y0 = std::max (0, (int) std::floor (box.getY() * S)), y1 = std::min (H, (int) std::ceil (box.getBottom() * S));
        for (int y = y0; y < y1; ++y) for (int x = x0; x < x1; ++x) f (((float) x + 0.5f) / S, ((float) y + 0.5f) / S, (size_t) (y * W + x));
    }
    template <typename D> void shape (R box, D&& dist, float to, float edge, int m, bool round)
    {
        area (box, [&] (float x, float y, size_t i)
        {
            const float d = dist (x, y);
            if (d > 0.0f) return;
            const float t = std::min (1.0f, -d / std::max (0.01f, edge)), k = round ? std::sqrt (1.0f - (1.0f - t) * (1.0f - t)) : t;
            z[i] += (to - z[i]) * k;
            if (m >= 0) mat[i] = (juce::uint8) m;
        });
    }
    void blur (std::vector<float>& f, int r) const
    {
        r = std::max (1, r);
        std::vector<float> t (f.size());
        const float k = 1.0f / (float) (2 * r + 1);
        for (int y = 0; y < H; ++y)
        {
            const float* a = f.data() + (size_t) (y * W); float* o = t.data() + (size_t) (y * W);
            float s = 0; for (int i = -r; i <= r; ++i) s += a[juce::jlimit (0, W - 1, i)];
            for (int x = 0; x < W; ++x) { o[x] = s * k; s += a[std::min (W - 1, x + r + 1)] - a[std::max (0, x - r)]; }
        }
        std::vector<float> sum ((size_t) W, 0.0f);
        for (int i = -r; i <= r; ++i) for (int x = 0; x < W; ++x) sum[(size_t) x] += t[(size_t) (juce::jlimit (0, H - 1, i) * W + x)];
        for (int y = 0; y < H; ++y)
        {
            const float* add = t.data() + (size_t) (std::min (H - 1, y + r + 1) * W); const float* sub = t.data() + (size_t) (std::max (0, y - r) * W);
            float* o = f.data() + (size_t) (y * W);
            for (int x = 0; x < W; ++x) { o[x] = sum[(size_t) x] * k; sum[(size_t) x] += add[x] - sub[x]; }
        }
    }

    int W, H; float S;
    std::vector<float> z, cast;
    std::vector<juce::uint8> mat;
    std::vector<Material> mats;
};

/** One knob as a lit solid: a knurled rubber skirt, a chamfer, a slightly hollow top with the pointer let into it. The skirt and
    the pointer turn, the light stays. 'capped' = the top is a yellow cap with a black pointer (DRIVE), as on the 80s sports players. */
inline juce::Image drawKnob (float r, float scale, float degrees, bool capped)
{
    const int n = (int) std::ceil (2.0f * (r + 1.0f) * scale);
    juce::Image img (juce::Image::ARGB, n, n, true);
    juce::Image::BitmapData d (img, juce::Image::BitmapData::writeOnly);
    const float turn = juce::degreesToRadians (degrees), st = std::sin (turn), ct = std::cos (turn);
    const int ridges = r > 40 ? 48 : (r > 24 ? 34 : 24);
    const float topR = r * (r > 40 ? 0.80f : 0.76f), cham = r > 40 ? 3.0f : 2.0f;
    const float lx = -0.36f, ly = -0.62f, lz = 0.70f, hl = std::sqrt (lx * lx + ly * ly + (lz + 1) * (lz + 1));
    const float half = r > 40 ? 2.6f : (r > 24 ? 1.8f : 1.35f), p0 = topR * (r > 40 ? 0.42f : 0.30f), p1 = topR - (r > 40 ? 4.5f : 2.5f);
    auto b8 = [] (float q) { return (juce::uint8) (255.0f * juce::jlimit (0.0f, 1.0f, q)); };
    for (int y = 0; y < n; ++y)
    {
        auto* dst = reinterpret_cast<juce::PixelARGB*> (d.getLinePointer (y));
        for (int x = 0; x < n; ++x)
        {
            float cr = 0, cg = 0, cb = 0, ca = 0;
            for (int s = 0; s < 4; ++s)
            {
                const float fx = ((float) x + 0.25f + 0.5f * (float) (s & 1)) / scale - (float) n * 0.5f / scale, fy = ((float) y + 0.25f + 0.5f * (float) (s >> 1)) / scale - (float) n * 0.5f / scale;
                const float rho = std::hypot (fx, fy);
                if (rho > r) continue;
                const float ux = rho > 1e-4f ? fx / rho : 0.0f, uy = rho > 1e-4f ? fy / rho : 0.0f;
                float gx, gy, R = 0.105f, G = 0.105f, B = 0.112f, shine = 0.16f, gloss = 14.0f, occ = 1.0f;   // black rubber
                if (rho > topR)
                {   // the skirt leans outwards, its ridges run down it
                    const float ang = std::atan2 (fx, -fy) - turn, w = std::sin (ang * (float) ridges), q = (rho - topR) / (r - topR);
                    const float lean = 0.55f + 0.9f * q * q, side = 1.15f * w * juce::jlimit (0.0f, 1.0f, q * 5.0f);
                    gx = ux * lean - uy * side; gy = uy * lean + ux * side;
                    occ = (0.62f + 0.38f * (0.5f + 0.5f * std::cos (ang * (float) ridges))) * (1.0f - 0.35f * q);
                    shine = 0.26f; gloss = 18.0f;
                }
                else
                {
                    const float edge = juce::jlimit (0.0f, 1.0f, (rho - (topR - cham)) / cham), dish = -0.16f * rho / topR;
                    gx = ux * (dish + edge * edge * 0.95f); gy = uy * (dish + edge * edge * 0.95f);
                    if (capped) occ = 1.0f - 0.20f * std::exp (-juce::square ((rho - topR * 0.88f) / 0.7f));        // a fine moulded ring
                    if (capped) { R = 0.957f; G = 0.757f; B = 0.173f; shine = 0.22f; gloss = 26.0f; } else { R = 0.150f; G = 0.150f; B = 0.158f; shine = 0.15f; }
                    // the pointer, in the knob's own turned frame
                    const float along = fx * st - fy * ct, across = fx * ct + fy * st;
                    const float dp = std::hypot (across, along < p0 ? along - p0 : (along > p1 ? along - p1 : 0.0f)) - half;
                    if (dp < 0.0f) { if (capped) { R = G = B = 0.07f; } else { R = 0.957f; G = 0.945f; B = 0.918f; } shine *= 0.5f; }
                    else if (dp < 0.9f) occ = 0.72f;
                }
                const float nl = 1.0f / std::sqrt (gx * gx + gy * gy + 1.0f), nx = gx * nl, ny = gy * nl, nz = nl;
                const float diff = std::max (0.0f, nx * lx + ny * ly + nz * lz) / lz;
                const float spec = shine * std::pow (std::max (0.0f, (nx * lx + ny * ly + nz * (lz + 1)) / hl), gloss) + shine * 0.5f * juce::jlimit (0.0f, 1.0f, -ny * 1.3f);
                const float lit = (0.36f + 0.64f * diff) * occ;
                float q0 = R * lit + spec * occ, q1 = G * lit + spec * occ, q2 = B * lit + spec * occ;
                keepHue (q0, q1, q2);
                cr += q0; cg += q1; cb += q2; ca += 1.0f;
            }
            if (ca > 0.0f) dst[x].setARGB (b8 (ca * 0.25f), b8 (std::min (ca, cr) * 0.25f), b8 (std::min (ca, cg) * 0.25f), b8 (std::min (ca, cb) * 0.25f));
        }
    }
    return img;
}
