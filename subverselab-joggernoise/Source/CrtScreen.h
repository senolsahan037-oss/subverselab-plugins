#pragma once

#include <JuceHeader.h>
#include <cmath>
#include <vector>
#include "Theme.h"

/*  The JOGGERNOISE picture tube: a small 80s television tube that receives the dirt, never the input. The newest dirt samples
    are written line by line as a television draws a signal: noise is snow, harmonics are bars, crushed steps are blocks.
    No dirt: the picture falls together into one still line, as a tube without deflection; with dirt it opens again.
    Everything on the glass (the on-screen print too) goes through the same beam: scan lines whose spot grows with the light,
    phosphor that glows on, bloom, the bowed glass, and the light the picture throws on the walls of the recess around it.
    Drawn at the display's own pixels (setScale). */
class CrtScreen
{
public:
    static constexpr int kLines = 132, kPer = 118;                 // scan lines; dirt samples in one line
    static constexpr int kNeed = kLines * kPer + 2;
    static constexpr float kW = 340.0f, kH = 240.0f;               // the recess, in panel points
    static constexpr float kTubeW = 312.0f, kTubeH = 212.0f;       // the glass in its middle

    CrtScreen() { setScale (2.0f); }

    void setScale (float s)
    {
        s = juce::jlimit (1.0f, 3.0f, s);
        if (std::abs (s - scale) < 0.01f) return;
        scale = s;
        pw = juce::roundToInt (kW * s); ph = juce::roundToInt (kH * s);
        cols = juce::roundToInt (kTubeW * s);
        image = juce::Image (juce::Image::ARGB, pw, ph, true);
        raster.assign ((size_t) (cols * kLines), 0.0f);
        light.assign ((size_t) (pw * ph), 0.0f);
        px.assign ((size_t) (pw * ph), {});
        bw = (pw + kB - 1) / kB; bh = (ph + kB - 1) / kB;
        bloom.assign ((size_t) (bw * bh), 0.0f); halo = bloom; tmp = bloom;
        for (int y = 0; y < ph; ++y)
            for (int x = 0; x < pw; ++x)
            {
                auto& p = px[(size_t) (y * pw + x)];
                const float u = ((float) x + 0.5f - 0.5f * (float) pw) / (0.5f * kTubeW * s), v = ((float) y + 0.5f - 0.5f * (float) ph) / (0.5f * kTubeH * s);
                // the bowed face: the sides bulge, the corners fall away
                const float su = u * (1.0f + 0.050f * v * v), sv = v * (1.0f + 0.070f * u * u);
                const float hx = kTubeW * 0.5f, hy = kTubeH * 0.5f, rad = 20.0f;
                const float qx = std::abs (su) * hx - hx + rad, qy = std::abs (sv) * hy - hy + rad;
                const float sdf = std::sqrt (juce::square (std::max (0.0f, qx)) + juce::square (std::max (0.0f, qy))) + std::min (0.0f, std::max (qx, qy)) - rad;
                p.glass = juce::jlimit (0.0f, 1.0f, 0.5f - sdf * s);
                p.lit = juce::jlimit (0.0f, 1.0f, (-sdf - 3.0f) / 2.5f);       // the phosphor ends a little before the glass
                p.col = juce::jlimit (0, cols - 1, (int) ((su * 1.01f + 1.0f) * 0.5f * (float) cols));
                p.v = (sv * 1.01f + 1.0f) * 0.5f;
                p.dark = 1.0f - 0.42f * std::pow (juce::jlimit (0.0f, 1.0f, (u * u + v * v) * 0.5f), 1.4f);
                // the room on the glass: a tall window at the top left bent by the bow, a faint second one, the rim
                const float wx = u + 0.10f * v * v, wy = v + 0.12f * u * u;
                auto pane = [&] (float x0, float x1, float y0, float y1, float soft)
                { auto e = [soft] (float d) { return juce::jlimit (0.0f, 1.0f, d / soft); };
                  return e (wx - x0) * e (x1 - wx) * e (wy - y0) * e (y1 - wy); };
                p.shine = 0.115f * pane (-0.86f, -0.30f, -0.84f, -0.22f, 0.05f) * (0.55f - 0.6f * v) * (std::abs (wx + 0.58f) < 0.012f ? 0.35f : 1.0f)
                        + 0.020f * pane (0.30f, 0.82f, 0.40f, 0.86f, 0.20f)
                        + 0.10f * std::exp (-juce::square ((sdf + 1.6f) / 1.1f)) * (v < 0.0f ? 0.9f : 0.35f);
                // the recess wall mirrors the picture beside it
                if (sdf > -1.0f)
                {
                    auto mirror = [] (float a) { return a > 1.0f ? std::max (0.0f, 1.94f - a) : (a < -1.0f ? std::min (0.0f, -1.94f - a) : a * 0.97f); };
                    const float mu = mirror (su), mv = mirror (sv);
                    p.bx = juce::jlimit (0, bw - 1, (int) ((mu * 0.5f * kTubeW * s + 0.5f * (float) pw) / (float) kB));
                    p.by = juce::jlimit (0, bh - 1, (int) ((mv * 0.5f * kTubeH * s + 0.5f * (float) ph) / (float) kB));
                    p.wall = std::exp (-std::max (0.0f, sdf) / 6.5f) * 0.62f;
                }
            }
        // what the colour pass needs, laid out flat: the glass, the unlit face with the room on it, the glow cells of each column, the wall pixels
        for (auto& f : face) f.assign (px.size(), 0.0f);
        walls.clear();
        for (size_t i = 0; i < px.size(); ++i)
        {
            const auto& p = px[i]; const float k = 0.60f + 0.40f * p.dark;
            face[0][i] = p.glass; face[1][i] = p.glass * (0.072f * k + p.shine * 0.92f); face[2][i] = p.glass * (0.086f * k + p.shine); face[3][i] = p.glass * (0.088f * k + p.shine * 1.06f);
            if (p.wall > 0.0f) walls.push_back ((int) i);
        }
        cell.resize ((size_t) pw); next = cell; part.resize ((size_t) pw); soft.resize ((size_t) pw);
        for (int x = 0; x < pw; ++x)
        {
            const float gx = std::max (0.0f, ((float) x + 0.5f) / kB - 0.5f); const int x0 = std::min (bw - 1, (int) gx);
            cell[(size_t) x] = x0; next[(size_t) x] = std::min (bw - 1, x0 + 1); part[(size_t) x] = gx - (float) x0;
        }
        osdKey = {};
        compose();
    }

    /** The programme (TubeShow.h): a grey picture of showW x showH, or none. 'snow' = how much dirt there is against the input, 0..1 (snowFor). 'sound' = the input plays: the programme shows, with or without dirt. */
    /** What each engine does to the picture, as its knobs stand (already times MIX and the input's level; 0 = none). Every engine bends the tube its own way:
        DRIVE blows the whites, BIAS lifts the blacks, TRACE bends the lines sideways (TONE: how close the waves), PINCH squeezes the picture in the middle,
        CRACKLE tears white dropouts, GRIT lays grain (NOISE fine, WIDE coarse and drifting, SINE an interference pattern, FREQ: how fine), CRUSH cuts blocks
        (DOWN: how wide, BITS: how few greys, JITTER: blocks out of line), JOG dims the picture between its steps and throws it at each new one, OUT is the
        tube's brightness. */
    struct Marks { float drive = 0, bias = 0, trace = 0, tone = 0.5f, pinch = 0, crackle = 0, grit = 0, fine = 0.5f, crush = 0, block = 1, greys = 0, jitter = 0, dim = 0, throwAt = 0, bright = 1; int mode = 0; };
    struct Show { const float* pic = nullptr; int w = 0, h = 0; float snow = 1.0f; bool sound = false; float gone = 0.0f; Marks m {}; };   // gone: 0 .. 1, the picture lost in the snow
    /** The scale of the snow, from the damage: what of the sound did not arrive whole against what did (dB). 54 dB under (DRIVE at 1 %) is where it
        starts; from there every dB more is more snow, without a ceiling. The factory presets lie between -17 and 0 dB (measured, --meter): 0.25 .. 0.52,
        where the picture sizzles but still reads. */
    static float snowFor (double damageDb) { const double x = std::max (0.0, (damageDb + 54.0) / 54.0); return (float) (1.0 - std::exp (-0.734 * std::pow (x, 2.5))); }
    /** How much of the picture is lost, from the damage over the last second: none up to +2 dB (the dirtiest preset sits at 0), all of it from +5 dB
        (every control open: +4.6 .. +34 dB measured). */
    static float goneFor (double damageDb) { const float t = juce::jlimit (0.0f, 1.0f, (float) (damageDb - 2.0) / 3.0f); return t * t * (3.0f - 2.0f * t); }
    struct Print { juce::String topLeft, bottomLeft, centre; bool on = true; };

    /** One frame from the newest kNeed dirt samples (oldest first). */
    void frame (const float* s, const Print& print, const Show& show)
    {
        ++count;
        float peak = 0.0f;
        double now = 0.0;
        for (int i = 0; i < kNeed; ++i) peak = std::max (peak, std::abs (s[i]));
        for (int i = kNeed - 1600; i < kNeed; ++i) now += (double) s[i] * s[i];
        dirty = print.on && peak > 1.0e-4f;
        live = dirty || (print.on && show.pic != nullptr && show.sound);
        const float loud = std::min (1.0f, 3.7f * std::pow ((float) std::sqrt (now / 1600.0), 0.5f));
        glow = std::max (dirty ? loud : 0.0f, glow * 0.92f);
        open += ((live ? 1.0f : 0.0f) - open) * (live ? 0.42f : 0.30f);
        if (open < 0.004f) open = 0.0f;
        power += ((print.on ? 1.0f : 0.0f) - power) * 0.25f;

        roll = roll < 0.01f ? 0.0f : roll * 0.72f;
        drawOsd (print);
        const float keep = 0.34f;                                   // what the phosphor still holds from the last frame
        juce::Random rnd ((juce::int64) count * 7919);
        float row[kPer + 2];
        const Marks& m = show.m;
        const float burn = m.drive * std::sqrt (m.drive), driveK = 0.35f + 2.9f * burn, driveN = (1.0f + 0.25f * burn) / std::tanh (driveK);   // slow at first: room up to 100
        if (sine.empty()) { sine.resize (1024); for (int i = 0; i < 1024; ++i) sine[(size_t) i] = std::sin (6.2831853f * (float) i / 1024.0f); }
        const float wave = m.trace * (0.35f + 0.65f * m.trace);      // TRACE: gentle where the presets live, all of it at 100
        // CRACKLE: white dropouts torn across a line or two, as many as the ticks
        int drop[6]; int drops = 0;
        if (show.pic != nullptr) for (int k = 0; k < 6; ++k) if (rnd.nextFloat() < m.crackle * (0.9f - 0.12f * (float) k)) drop[drops++] = rnd.nextInt (kLines);
        for (int r = 0; r < kLines; ++r)
        {
            float* out = raster.data() + (size_t) (r * cols);
            const float* p = s + r * kPer + 1;
            if (! live) { for (int x = 0; x < cols; ++x) out[x] *= keep; continue; }
            // the low end is turned down, so a bass note does not paint the whole screen; it pulls at the line instead
            double e = 0.0, mean = 0.0;
            for (int i = 0; i <= kPer; ++i) { const float a = p[std::min (i, kPer - 1)]; row[i] = a - 0.62f * p[std::min (i, kPer - 1) - 1]; e += (double) row[i] * row[i]; mean += a; }
            const float rms = (float) std::sqrt (e / kPer);
            hold = std::max (rms, hold * 0.96f);
            const float own = std::min (1.0f, 3.6f * std::pow (hold, 0.5f));
            const float lift = glow * (0.55f + 0.45f * own), gain = 0.62f / std::max (rms, 0.22f * hold + 1.0e-6f);
            pull += (juce::jlimit (-1.0f, 1.0f, (float) (mean / kPer) * 5.0f) - pull) * 0.35f;
            const int shift = juce::roundToInt ((pull * 11.0f + roll * 90.0f * std::sin ((float) r * 0.045f + roll * 9.0f) + (rnd.nextFloat() - 0.5f) * (1.2f * std::min (1.0f, 4.0f * show.snow) + 5.0f * show.snow * show.snow)) * scale);
            const float step = (float) kPer / (float) cols, plain = std::min (1.0f, show.snow / 0.40f);
            // the blanket of snow over the programme starts straight (35 % of the dirt, so the first step shows) and bends up: at the presets' levels (0.2 .. 0.5) the picture still reads
            // and the sizzle carries the dirt; past them the blanket takes over. Both start at 0 and grow with every step, without a ceiling.
            const float blanket = show.snow * (0.35f + 0.65f * show.snow);
            // JOG throws the picture at each new step: the lines slip down and tear sideways, then settle
            const float rc = (float) r / (float) (kLines - 1) * 2.0f - 1.0f;
            const int slip = juce::roundToInt (m.throwAt * 14.0f);
            // CRUSH: the lines go in bands as high as half a block
            const int bandH = std::max (1, juce::roundToInt (0.5f * m.block * m.crush * 2.0f));
            const int rr = juce::jlimit (0, kLines - 1, (r - slip + kLines) % kLines / bandH * bandH);
            const float* shown = show.pic != nullptr ? show.pic + (size_t) (juce::jlimit (0, show.h - 1, rr * show.h / kLines) * show.w) : nullptr;
            // TRACE bends the line sideways in slow waves, closer with TONE; JOG's throw tears it; PINCH squeezes the middle of the picture
            const float bendX = (wave * 17.0f * std::sin ((float) r * (0.04f + 0.30f * m.tone) + (float) count * 0.55f)
                                 + m.throwAt * 26.0f * std::sin ((float) r * 0.21f + (float) count)) * scale;
            const float squeeze = 1.0f + m.pinch * 0.30f * (1.0f - rc * rc) * (0.75f + 0.25f * std::sin ((float) count * 0.8f));
            // TRACE also lays the bars it had from the start (v0.5): bright and dark bands rolling down the tube, closer with TONE
            const float bar = 0.5f + 0.5f * std::sin ((float) r * (0.10f + 0.35f * m.tone) - (float) count * 0.45f);
            const float sineStep = (4.0f + 40.0f * m.fine) / (float) cols, sinePhase = (float) r * (0.05f + 0.25f * m.fine) + (float) count * 0.37f;
            const float marked = (1.0f - m.dim) * (1.0f - 0.62f * wave + 1.35f * wave * bar * bar * bar);
            const float lineLight = m.bright * (marked + (1.0f - marked) * 0.7f * show.gone);      // a lost picture leaves a full, bright tube of static
            bool dropped = false; for (int k = 0; k < drops; ++k) dropped = dropped || drop[k] == r || drop[k] + 1 == r;
            // what is the same for the whole line
            const float picStep = (float) show.w / (float) cols, bwid = 1.0f + (m.block - 1.0f) * m.crush, perBwid = 1.0f / bwid;
            const float greyL = 2.0f + 14.0f * (1.0f - m.greys), perGrey = 1.0f / greyL;
            // GRIT's grains: long and coarse at a low FREQ, a fine dust at a high one; WIDE: twice as coarse, and the two halves drift apart
            const float coarse = (1.0f - m.fine) * (1.0f - m.fine);
            const int grain = std::max (1, juce::roundToInt (scale * (m.mode == 1 ? 2.0f : 1.0f) * (0.6f + 22.0f * coarse)));
            const int grainRow = r / std::max (1, juce::roundToInt ((m.mode == 1 ? 2.0f : 1.0f) * (0.6f + 7.0f * coarse))), drift = count * 5 * (int) std::ceil (scale);
            const float held = 1.0f - show.gone, sat = blanket + (1.0f - blanket) * show.gone;   // past the presets the snow eats the picture
            const float eaten = 0.96f * held * (1.0f - 0.6f * blanket), glowing = 0.45f + 0.55f * glow;
            for (int x = 0; x < cols; ++x)
            {
                const float f = juce::jlimit (0.0f, (float) kPer - 0.001f, (float) (x + shift) * step);
                const int i = (int) f; float t = f - (float) i; t = t * t * (3.0f - 2.0f * t);
                const float v = (row[i] + (row[i + 1] - row[i]) * t) * gain;
                const float b = juce::jlimit (0.0f, 1.25f, 0.38f + 1.05f * v);
                float now = lift * plain * (0.05f + 0.95f * b);
                if (shown != nullptr)
                {   // the programme, pulled sideways with its line; the dirt eats into it
                    const float cx = 0.5f * (float) cols, xs = cx + ((float) (x + shift) + bendX - cx) * squeeze;
                    float q = (xs + 0.5f) * picStep - 0.5f;
                    const bool off = q < -0.5f || q > (float) show.w - 0.5f;                       // squeezed or bent off the picture: black
                    float jit = 0.0f;
                    if (m.crush > 0.0f)
                    {   // the blocks: held for a block's width, a little out of line with JITTER
                        const int bi = (int) std::floor (q * perBwid);
                        std::uint32_t hb = (std::uint32_t) bi * 2654435761u + (std::uint32_t) (rr / bandH) * 40503u + (std::uint32_t) (count / 2) * 97u; hb ^= hb >> 15;
                        jit = m.jitter * bwid * ((float) (hb & 0xff) / 255.0f - 0.5f) * 1.6f;
                        q = (float) bi * bwid + 0.5f * bwid + jit;
                    }
                    q = juce::jlimit (0.0f, (float) show.w - 1.001f, q); const int a = (int) q;
                    float p0 = off ? 0.0f : shown[a] + (shown[a + 1] - shown[a]) * (q - (float) a);
                    if (m.greys > 0.0f) p0 += (std::round (p0 * greyL) * perGrey - p0) * m.crush;   // BITS: few greys
                    // DRIVE blows the whites and BIAS lifts the blacks
                    if (m.drive > 0.0f) { const float z = p0 * driveK; p0 = z * (27.0f + z * z) / (27.0f + 9.0f * z * z) * driveN; }   // tanh, close enough for light
                    p0 = p0 * (1.0f - 0.35f * m.bias) + 0.35f * m.bias;
                    // GRIT: grain over the picture, its own kind for each mode
                    if (m.grit > 0.0f)
                    {
                        if (m.mode == 2)
                            p0 += m.grit * 0.45f * sine[(size_t) ((int) (((float) x * sineStep + sinePhase) * 1024.0f) & 1023)];
                        else
                        {
                            const int gx = m.mode == 1 ? (x < cols / 2 ? (cols - x + cols * 64 - drift % (cols * 32)) / grain : 100000 + (x + cols * 64 - drift % (cols * 32)) / grain) : x / grain;
                            std::uint32_t hg = (std::uint32_t) gx * 2246822519u + (std::uint32_t) grainRow * 3266489917u + (std::uint32_t) (m.mode == 1 ? count / 12 : count) * 668265263u; hg ^= hg >> 13; hg *= 1274126177u; hg ^= hg >> 16;
                            p0 += m.grit * (m.mode == 1 ? 0.7f : 0.55f) * ((float) (hg & 0xffff) / 65535.0f - 0.5f);
                        }
                    }
                    p0 = juce::jmax (0.0f, p0);
                    // the snow sizzles ON the picture: brighter where the picture is bright, so its shapes still show through it at the presets' levels
                    now = juce::jmax (0.0f, p0 * eaten + 1.6f * sat * (held * (0.35f + 0.9f * p0) + show.gone * 0.75f) * (1.05f * v * glowing + 0.04f));
                    if (show.gone > 0.0f)
                    {   // ... and the tube fills with static of its own, whatever is left of the dirt (CRUSH can take the sound down to nothing)
                        std::uint32_t h = (std::uint32_t) (x * 2 / std::max (1, juce::roundToInt (2.0f * scale))) * 374761393u + (std::uint32_t) r * 668265263u + (std::uint32_t) count * 2246822519u;
                        h = (h ^ (h >> 13)) * 1274126177u; h ^= h >> 16;
                        const float g = (float) (h & 0xffff) / 65535.0f;
                        now = std::max (now, show.gone * (0.08f + 1.05f * g * g * g));
                    }
                    // the marks that lie over everything, snow too: the bars, JOG's dark, OUT, the squeezed edges, the dropouts
                    now *= off ? 0.0f : lineLight;
                    if (dropped) now = juce::jmax (now, 0.95f + 0.3f * rnd.nextFloat());
                }
                out[x] = std::max (now, out[x] * keep);
            }
            // the sizzle: where the dirt of this line peaks a spark jumps and tears off to the right; the more dirt, the more lines spark
            if (dirty && rnd.nextFloat() < 0.45f * show.snow + 0.9f * show.snow * show.snow)
            {
                int top = 0; for (int i = 1; i < kPer; ++i) if (std::abs (row[i]) > std::abs (row[top])) top = i;
                const int from = (int) ((float) top / step) - shift, len = std::max (2, juce::roundToInt ((3.0f + 26.0f * rnd.nextFloat() * rnd.nextFloat() * (0.4f + show.snow)) * scale));
                const float hot = (0.8f + 0.8f * rnd.nextFloat()) * std::min (1.0f, 0.5f + show.snow);
                for (int k = 0; k < len; ++k) if (from + k >= 0 && from + k < cols) out[from + k] = std::max (out[from + k], hot * (1.0f - (float) k / (float) len));
            }
        }
        compose();
    }

    /** The station changes: the picture loses its hold for a moment and rolls back into place. */
    void retune() { roll = 0.55f; }

    const juce::Image& picture() const noexcept { return image; }
    bool hasDirt() const noexcept { return dirty; }
    bool isShowing() const noexcept { return live; }
    /** Mean light of the picture itself, without the on-screen print. */
    float brightness() const
    {
        double s = 0; for (auto g : raster) s += g;
        return open * (float) (s / (double) raster.size()) + (1.0f - open) * 0.018f * power;
    }

private:
    static constexpr int kB = 4;
    struct Px { float glass = 0, lit = 0, v = 0, dark = 1, shine = 0, wall = 0; int col = 0, bx = 0, by = 0; };

    void drawOsd (const Print& p)
    {
        const auto key = p.topLeft + "|" + p.bottomLeft + "|" + p.centre;
        if (key == osdKey) return;
        osdKey = key;
        osd = juce::Image (juce::Image::ARGB, cols, kLines, true);
        juce::Graphics g (osd);
        g.addTransform (juce::AffineTransform::scale ((float) cols / kTubeW, (float) kLines / kTubeH));
        auto put = [&] (const juce::String& t, float x, float y, bool centred)
        {
            if (t.isEmpty()) return;
            const auto f = Theme::mono (15.0f);
            juce::GlyphArrangement ga; ga.addLineOfText (f, t, 0, 0);
            const float w = ga.getBoundingBox (0, -1, true).getWidth();
            const juce::Rectangle<float> box (centred ? x - w * 0.5f : x, y, w + 4.0f, 18.0f);
            g.setColour (juce::Colours::black); g.fillRect (box.expanded (5.0f, 1.5f));      // red = the print, alpha = the patch it clears
            g.setColour (juce::Colours::white); g.setFont (f); g.drawText (t, box, juce::Justification::centredLeft, false);
        };
        put (p.topLeft, 22, 17, false);
        put (p.bottomLeft, 22, kTubeH - 36, false);
        put (p.centre, kTubeW * 0.5f, kTubeH * 0.5f - 42, true);
        osdInk.assign ((size_t) (cols * kLines), 0.0f); osdPatch = osdInk;
        const juce::Image::BitmapData d (osd, juce::Image::BitmapData::readOnly);
        for (int y = 0; y < kLines; ++y)
            for (int x = 0; x < cols; ++x)
            {
                const auto* q = reinterpret_cast<const juce::PixelARGB*> (d.getPixelPointer (x, y));
                osdInk[(size_t) (y * cols + x)] = (float) q->getRed() / 255.0f; osdPatch[(size_t) (y * cols + x)] = (float) q->getAlpha() / 255.0f;
            }
    }

    void compose()
    {
        // the beam: every line is a soft spot that grows with its light
        const bool text = ! osdInk.empty() && osdInk.size() == raster.size();
        const float fine = scale < 1.5f ? 1.5f : 1.0f;              // on a coarse display the lines melt together instead of beating
        auto spot = [fine] (float d, float i) { const float w = (0.62f + 0.34f * std::min (1.0f, i)) * fine, q = 1.0f - (d * d) / (w * w); return q > 0.0f ? q * q : 0.0f; };
        // the lines that carry print; the others need not look for it
        bool inked[kLines + 1] {};
        if (text) for (int a = 0; a < kLines; ++a) for (int c = 0; c < cols && ! inked[a]; ++c) inked[a] = osdInk[(size_t) (a * cols + c)] > 0.0f || osdPatch[(size_t) (a * cols + c)] > 0.0f;
        const float perOpen = open > 0.0f ? 1.0f / open : 0.0f;
        const float lineW = 1.5f / kTubeH, still = (1.0f - open) * power;
        std::fill (bloom.begin(), bloom.end(), 0.0f);
        for (int y = 0; y < ph; ++y)
            for (int x = 0; x < pw; ++x)
            {
                const size_t i = (size_t) (y * pw + x);
                const auto& p = px[i];
                float l = 0.0f;
                if (p.lit > 0.0f)
                {
                    const float fy = p.v * (float) kLines - 0.5f;
                    if (open > 0.0f)
                    {
                        float vy = ((p.v - 0.5f) * perOpen + 0.5f) * (float) kLines - 0.5f;
                        if (roll > 0.0f && vy >= 0.0f && vy < (float) kLines - 1.0f) vy = std::fmod (vy + roll * (float) kLines, (float) kLines - 1.0f);
                        const int a = (int) std::floor (vy);
                        const float d = vy - (float) a;
                        if (a >= 0 && a < kLines)     { float q = raster[(size_t) (a * cols + p.col)];       if (inked[a]) q *= 1.0f - 0.90f * osdPatch[(size_t) (a * cols + p.col)]; l += q * spot (d, q); }
                        if (a + 1 >= 0 && a + 1 < kLines) { float q = raster[(size_t) ((a + 1) * cols + p.col)]; if (inked[a + 1]) q *= 1.0f - 0.90f * osdPatch[(size_t) ((a + 1) * cols + p.col)]; l += q * spot (1.0f - d, q); }
                        l *= std::min (2.0f, 1.0f / (0.3f + 0.7f * open));
                    }
                    if (still > 0.01f) { const float d = (p.v - 0.5f) / lineW; l += still * 1.15f * std::exp (-d * d); }
                    if (text)
                    {
                        const int a = (int) std::floor (fy); const float d = fy - (float) a;
                        if (a >= 0 && a + 1 < kLines && (inked[a] || inked[a + 1])) { const float q0 = osdInk[(size_t) (a * cols + p.col)], q1 = osdInk[(size_t) ((a + 1) * cols + p.col)]; l += 1.15f * (q0 * spot (d, q0) + q1 * spot (1.0f - d, q1)); }
                    }
                    l *= p.lit * p.dark;
                }
                light[i] = l;
                bloom[(size_t) ((y / kB) * bw + x / kB)] += l * (1.0f / (float) (kB * kB));
            }
        const int r1 = std::max (1, juce::roundToInt (0.7f * scale)), r2 = std::max (2, juce::roundToInt (3.2f * scale));
        blur (bloom, r1); blur (bloom, r1);
        halo = bloom; blur (halo, r2); blur (halo, r2);
        around.resize (bloom.size()); glowRow.resize ((size_t) bw);
        for (size_t i = 0; i < bloom.size(); ++i) around[i] = 0.34f * bloom[i] + 0.22f * halo[i];

        // the colour: plain arrays and no branches, so the compiler does four or more pixels at a time
        juce::Image::BitmapData d (image, juce::Image::BitmapData::writeOnly);
        size_t wall = 0;
        for (int y = 0; y < ph; ++y)
        {
            const float gy = std::max (0.0f, ((float) y + 0.5f) / kB - 0.5f); const int y0 = std::min (bh - 1, (int) gy), y1 = std::min (bh - 1, y0 + 1); const float ty = gy - (float) y0;
            auto* dst = reinterpret_cast<juce::uint32*> (d.getLinePointer (y));         // PixelARGB is one 32-bit word, alpha on top
            // the glow between the coarse cells: the two cell rows are mixed once for the row, then stretched over its pixels
            const float* u0 = around.data() + (size_t) (y0 * bw); const float* u1 = around.data() + (size_t) (y1 * bw);
            for (int x = 0; x < bw; ++x) glowRow[(size_t) x] = u0[x] + (u1[x] - u0[x]) * ty;
            for (int x = 0; x < pw; ++x) { const float g = glowRow[(size_t) cell[(size_t) x]]; soft[(size_t) x] = g + (glowRow[(size_t) next[(size_t) x]] - g) * part[(size_t) x]; }
            const size_t o = (size_t) (y * pw);
            const float *lit = light.data() + o, *sg = soft.data(), *gl = face[0].data() + o, *fr = face[1].data() + o, *fg = face[2].data() + o, *fb = face[3].data() + o;
            for (int x = 0; x < pw; ++x)
            {
                // cool white phosphor over the grey-green face of a tube that is off
                const float l = 0.92f * lit[x] + sg[x], over = l - 0.55f, hot = over > 0.0f ? over : 0.0f, A = gl[x];
                const float R = fr[x] + A * (0.80f * l + 0.75f * hot), G = fg[x] + A * (0.93f * l + 0.45f * hot), B = fb[x] + A * (1.00f * l + 0.20f * hot);
                dst[x] = pack (R, G, B, A);
            }
            // the recess wall around the glass mirrors the picture beside it
            for (; wall < walls.size() && walls[wall] < (y + 1) * pw; ++wall)
            {
                const int i = walls[wall], x = i - y * pw;
                const auto& p = px[(size_t) i];
                const float l = 0.92f * lit[x] + sg[x], hot = std::max (0.0f, l - 0.55f), A = gl[x];
                const float w = (1.0f - A) * std::min (0.9f, p.wall * (bloom[(size_t) (p.by * bw + p.bx)] * 0.9f + halo[(size_t) (p.by * bw + p.bx)] * 0.5f));
                dst[x] = pack (fr[x] + A * (0.80f * l + 0.75f * hot) + 0.72f * w, fg[x] + A * (0.93f * l + 0.45f * hot) + 0.87f * w, fb[x] + A * (l + 0.20f * hot) + w, std::min (1.0f, A + w));
            }
        }
    }

    /** Premultiplied colour, 0..1 each, no part brighter than the alpha. */
    static juce::uint32 pack (float R, float G, float B, float A) noexcept
    {
        R = R < A ? R : A; G = G < A ? G : A; B = B < A ? B : A;
        return ((juce::uint32) (int) (255.0f * A) << 24) | ((juce::uint32) (int) (255.0f * R) << 16) | ((juce::uint32) (int) (255.0f * G) << 8) | (juce::uint32) (int) (255.0f * B);
    }

    void blur (std::vector<float>& f, int r)
    {
        const float k = 1.0f / (float) (2 * r + 1);
        for (int y = 0; y < bh; ++y)
        {
            const float* a = f.data() + (size_t) (y * bw); float* o = tmp.data() + (size_t) (y * bw);
            float s = 0; for (int i = -r; i <= r; ++i) s += i >= 0 && i < bw ? a[i] : 0.0f;
            for (int x = 0; x < bw; ++x) { o[x] = s * k; s += (x + r + 1 < bw ? a[x + r + 1] : 0.0f) - (x - r >= 0 ? a[x - r] : 0.0f); }
        }
        for (int x = 0; x < bw; ++x)
        {
            float s = 0; for (int i = -r; i <= r; ++i) s += i >= 0 && i < bh ? tmp[(size_t) (i * bw + x)] : 0.0f;
            for (int y = 0; y < bh; ++y) { f[(size_t) (y * bw + x)] = s * k; s += (y + r + 1 < bh ? tmp[(size_t) ((y + r + 1) * bw + x)] : 0.0f) - (y - r >= 0 ? tmp[(size_t) ((y - r) * bw + x)] : 0.0f); }
        }
    }

    float scale = 0.0f;
    int pw = 0, ph = 0, cols = 0, bw = 0, bh = 0, count = 0;
    std::vector<float> raster, light, bloom, halo, around, tmp, osdInk, osdPatch, glowRow, sine;   // sine: one turn, for GRIT's SINE pattern
    std::vector<Px> px;
    std::vector<float> face[4], soft, part;                          // the colour pass, see setScale
    std::vector<int> walls, cell, next;
    juce::Image image, osd;
    juce::String osdKey;
    bool live = false, dirty = false;
    float hold = 0.0f, glow = 0.0f, open = 0.0f, power = 1.0f, pull = 0.0f, roll = 0.0f;
};
