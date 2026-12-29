#include "PluginEditor.h"
#include "Theme.h"
#include "BinaryData.h"

/*  The legends and the label window are the family kit of 1.0 (ported from
    subverselab-koro/tools/concepts.py); the hardware under them is the picture.
    Coordinates are panel units: the face is 1600 x 640, the rear 1200 x 480.
*/
namespace
{
using juce::Colour;
using juce::Graphics;
using juce::Path;
using juce::Point;
using juce::Rectangle;
using juce::String;

const Colour kCream { 242, 239, 231 }, kInk { 3, 55, 51 }, kInk2 { 73, 108, 104 }, kGold { 197, 160, 89 },
             kGoldL { 223, 191, 122 }, kMuted { 143, 170, 165 }, kLedRed { 255, 64, 40 }, kLedRedOff { 70, 14, 10 },
             kLampRedOff { 80, 18, 12 };

// Knob travel: -135 .. +135 degrees from 12 o'clock.
constexpr float kStart = juce::MathConstants<float>::pi * 1.25f, kEnd = juce::MathConstants<float>::pi * 2.75f;

String utf (const char* s) { return String::fromUTF8 (s); }
Colour rgba (int r, int g, int b, int a) { return Colour ((juce::uint8) r, (juce::uint8) g, (juce::uint8) b, (juce::uint8) a); }
float rad (float deg) { return juce::degreesToRadians (deg); }

Point<float> polar (float cx, float cy, float r, float deg)
{
    const float a = rad (deg);
    return { cx + r * std::sin (a), cy - r * std::cos (a) };
}

// ---- text: the concept's anchors (l/m/r, vertically centred) and tracking in units -------------
enum class Anchor { left, middle, right };

float textWidth (juce::Font f, const String& s, float track)
{
    if (track > 0.0f)
        f = f.withExtraKerningFactor (track / f.getHeight());
    const float w = juce::GlyphArrangement::getStringWidth (f, s);
    return track > 0.0f && s.isNotEmpty() ? w - track : w;
}

float text (Graphics& g, float x, float y, const String& s, juce::Font f, Colour col, Anchor a = Anchor::middle, float track = 0.0f)
{
    if (track > 0.0f)
        f = f.withExtraKerningFactor (track / f.getHeight());
    const float w = juce::GlyphArrangement::getStringWidth (f, s) - (track > 0.0f && s.isNotEmpty() ? track : 0.0f);
    const float x0 = a == Anchor::left ? x : a == Anchor::middle ? x - w * 0.5f : x - w;
    juce::GlyphArrangement ga;
    ga.addLineOfText (f, s, x0, y + (f.getAscent() - f.getDescent()) * 0.5f);
    g.setColour (col);
    ga.draw (g);
    return w;
}

juce::Font legend (float em) { return Theme::legendEm (em); }
juce::Font fine (float em) { return Theme::fineEm (em); }

/** Panel legend in the silkscreen cream (the concept's f.lt). */
float lt (Graphics& g, float x, float y, const String& s, float size = 10.0f, float track = 2.0f, bool isFine = false,
          Anchor a = Anchor::middle, Colour col = kCream)
{
    return text (g, x, y, s, isFine ? fine (size) : legend (size), col, a, track);
}

// ---- light and shadow ---------------------------------------------------------------------------
void soft (Graphics& g, const Path& shape, float blur, Colour col, float opacity, Point<float> offset = {})
{
    juce::DropShadow ds (col.withAlpha (opacity), juce::jmax (1, juce::roundToInt (blur * 2.2f)), {});
    Path p (shape);
    p.applyTransform (juce::AffineTransform::translation (offset));
    ds.drawForPath (g, p);
}

Path ellipse (float cx, float cy, float r)
{
    Path p;
    p.addEllipse (cx - r, cy - r, 2.0f * r, 2.0f * r);
    return p;
}

Path rrect (Rectangle<float> b, float r)
{
    Path p;
    p.addRoundedRectangle (b, r);
    return p;
}

/** The concept's grad(): a linear blend across a box at an angle (90 = top to bottom, 45 = top left to bottom right). */
juce::ColourGradient grad (Rectangle<float> b, Colour c0, Colour c1, float angleDeg)
{
    const float ca = std::cos (rad (angleDeg)), sa = std::sin (rad (angleDeg));
    const Point<float> gv (ca / b.getWidth(), sa / b.getHeight());
    const float len2 = gv.x * gv.x + gv.y * gv.y;
    const float fmax = 0.5f * (std::abs (ca) + std::abs (sa));
    const auto c = b.getCentre();
    return juce::ColourGradient (c0, c - gv * (fmax / len2), c1, c + gv * (fmax / len2), false);
}

void fillGrad (Graphics& g, const Path& p, Rectangle<float> b, Colour c0, Colour c1, float angleDeg)
{
    g.setGradientFill (grad (b, c0, c1, angleDeg));
    g.fillPath (p);
}

void line (Graphics& g, Point<float> a, Point<float> b, float width, Colour col)
{
    g.setColour (col);
    g.drawLine ({ a, b }, width);
}

void groove (Graphics& g, float y, float x0 = 64.0f, float x1 = 1536.0f)
{
    line (g, { x0, y }, { x1, y }, 1.0f, rgba (0, 0, 0, 120));
    line (g, { x0, y + 1.2f }, { x1, y + 1.2f }, 0.8f, rgba (255, 255, 255, 34));
}

void bracket (Graphics& g, float x0, float x1, float y, const String& title, float size = 10.5f)
{
    const float cx = (x0 + x1) * 0.5f, tw = textWidth (legend (size), title, 3.0f), gap = 10.0f;
    line (g, { x0, y }, { cx - tw * 0.5f - gap, y }, 1.1f, kCream);
    line (g, { cx + tw * 0.5f + gap, y }, { x1, y }, 1.1f, kCream);
    line (g, { x0, y }, { x0, y + 7.0f }, 1.1f, kCream);
    line (g, { x1, y }, { x1, y + 7.0f }, 1.1f, kCream);
    lt (g, cx, y, title, size, 3.0f);
}

// ---- the stroked wordmark (KUBBE/KASET letterforms; H, A, V as in tools/concepts.py) -------------
void quadTo (Path& p, Point<float> ctrl, Point<float> end) { p.quadraticTo (ctrl, end); }

void drawWordmark (Graphics& g, const String& name, float x, float y, float h, Colour col)
{
    const float w = 1.34f * h, t = 0.19f * h, r = 0.30f * h, gap = 0.30f * h, inn = t * 0.5f;
    Path all;
    float cx = x;
    for (auto ch : name)
    {
        const float L = cx + inn, R = cx + w - inn, T = y + inn, B = y + h - inn, M = y + h * 0.5f;
        Path p;
        if (ch == 'H')
        {
            p.startNewSubPath (L, T - inn); p.lineTo (L, B + inn);
            p.startNewSubPath (R, T - inn); p.lineTo (R, B + inn);
            p.startNewSubPath (L, M + t * 0.1f); p.lineTo (R, M + t * 0.1f);
        }
        else if (ch == 'A')
        {
            p.startNewSubPath (L, B + inn); p.lineTo (L, T + r); quadTo (p, { L, T }, { L + r, T });
            p.lineTo (R - r, T); quadTo (p, { R, T }, { R, T + r }); p.lineTo (R, B + inn);
            p.startNewSubPath (L, M + t * 0.35f); p.lineTo (R, M + t * 0.35f);
        }
        else if (ch == 'V')
        {
            p.startNewSubPath (L - inn * 0.2f, T - inn); p.lineTo ((L + R) * 0.5f, B); p.lineTo (R + inn * 0.2f, T - inn);
        }
        all.addPath (p);
        cx += w + gap;
    }
    const juce::PathStrokeType stroke (t, juce::PathStrokeType::curved, juce::PathStrokeType::butt);
    // The strokes are turned into an outline and filled (the KASET / TUTKAL way) instead of being
    // stroked by the renderer, so the letters come out the same on Windows (Direct2D) as on macOS.
    juce::Path outline;
    stroke.createStrokedPath (outline, all);
    g.setColour (rgba (0, 0, 0, 95));
    g.fillPath (outline, juce::AffineTransform::translation (0.0f, 1.3f));
    g.setColour (col);
    g.fillPath (outline);
}
/** Ticks, the three numbers, the name and the sub-legend around a knob. */
void knobScale (Graphics& g, float cx, float cy, float r, const String& label, const String& sub, float lsize, float labelDy,
                const String& n0 = "0", const String& n1 = "5", const String& n2 = "10")
{
    for (int i = 0; i <= 10; ++i)
    {
        const float a = -135.0f + 27.0f * (float) i;
        const bool major = i == 0 || i == 5 || i == 10;
        line (g, polar (cx, cy, r * 1.20f, a), polar (cx, cy, r * (major ? 1.42f : 1.31f), a), major ? 1.5f : 1.0f, kCream);
    }
    const std::pair<float, String> nums[] { { -135.0f, n0 }, { 0.0f, n1 }, { 135.0f, n2 } };
    for (const auto& [a, s] : nums)
    {
        const float ns = s.length() <= 3 ? juce::jmax (7.0f, r * 0.3f) : juce::jmax (7.0f, r * 0.22f);
        const auto p = polar (cx, cy, r * 1.66f, a);
        text (g, p.x, p.y + (juce::exactlyEqual (a, 0.0f) ? 0.0f : 1.0f), s, legend (ns), kCream);
    }
    lt (g, cx, cy + labelDy, label, lsize, 2.4f);
    if (sub.isNotEmpty())
        lt (g, cx, cy + labelDy + lsize * 1.25f, sub, lsize * 0.72f, 1.5f, true, Anchor::middle, kMuted);
}
// ---- lamps, keys, toggles ------------------------------------------------------------------------
void lamp (Graphics& g, float cx, float cy, float r, bool on, Colour col, Colour off)
{
    g.setColour (Colour (12, 14, 13));
    g.fillPath (ellipse (cx, cy, r * 1.4f));
    const Rectangle<float> box (cx - r, cy - r, 2 * r, 2 * r);
    if (on)
    {
        soft (g, ellipse (cx, cy, r * 3.0f), r * 1.2f, col, 0.55f);
        fillGrad (g, ellipse (cx, cy, r), box, Colour (255, 246, 222), col, 60.0f);
    }
    else
    {
        fillGrad (g, ellipse (cx, cy, r), box, off,
                  Colour ((juce::uint8) (off.getRed() * 0.4f), (juce::uint8) (off.getGreen() * 0.4f), (juce::uint8) (off.getBlue() * 0.4f)), 60.0f);
    }
    g.setColour (rgba (255, 255, 255, 70));
    g.fillEllipse (Rectangle<float>::leftTopRightBottom (cx - r * 0.55f, cy - r * 0.7f, cx - r * 0.05f, cy - r * 0.25f));
}

void redLed (Graphics& g, float cx, float cy, float r, bool on) { lamp (g, cx, cy, r, on, kLedRed, kLampRedOff); }
// ---- red LEDs: windows, 7-segment digits, ladders -------------------------------------------------
void glowPaths (Graphics& g, const Path& lit, float blur, float strength)
{
    if (lit.isEmpty())
        return;
    juce::DropShadow (kLedRed.withAlpha (strength), juce::jmax (1, juce::roundToInt (blur * 2.2f)), {}).drawForPath (g, lit);
    g.setColour (kLedRed);
    g.fillPath (lit);
}

void redWindow (Graphics& g, Rectangle<float> b)
{
    g.setColour (Colour (12, 12, 12));
    g.fillRoundedRectangle (b.expanded (2.0f), 3.0f);
    g.setColour (Colour (28, 6, 5));
    g.fillRoundedRectangle (b, 2.0f);
}

const char* segmentsOf (juce::juce_wchar ch)
{
    switch (ch)
    {
        case '0': return "abcdef"; case '1': return "bc";    case '2': return "abged"; case '3': return "abgcd";
        case '4': return "fgbc";   case '5': return "afgcd"; case '6': return "afgedc"; case '7': return "abc";
        case '8': return "abcdefg"; case '9': return "abcdfg"; case '-': return "g";
        default: return "";
    }
}

/** A 7-segment string; a '.' lights the decimal point of the digit before it. */
void sevenDp (Graphics& g, float x, float y, float h, const String& s, float pitch)
{
    String digits;
    std::vector<int> dps;
    for (auto ch : s)
    {
        if (ch == '.') dps.push_back (digits.length() - 1);
        else digits += String::charToString (ch);
    }
    const float w = 0.56f * h, th = 0.13f * h, gp = th * 0.16f, sl = std::tan (rad (7.0f));
    Path lit;
    for (int i = 0; i < digits.length(); ++i)
    {
        const float ox = x + (float) i * pitch;
        auto map = [&] (float px, float py) { return Point<float> (ox + px - (py - h * 0.5f) * sl, y + py); };
        auto hs = [&] (float xa, float xb, float yc)
        {
            Path p;
            p.startNewSubPath (map (xa, yc)); p.lineTo (map (xa + th / 2, yc - th / 2)); p.lineTo (map (xb - th / 2, yc - th / 2));
            p.lineTo (map (xb, yc)); p.lineTo (map (xb - th / 2, yc + th / 2)); p.lineTo (map (xa + th / 2, yc + th / 2));
            p.closeSubPath();
            return p;
        };
        auto vs = [&] (float xc, float ya, float yb)
        {
            Path p;
            p.startNewSubPath (map (xc, ya)); p.lineTo (map (xc + th / 2, ya + th / 2)); p.lineTo (map (xc + th / 2, yb - th / 2));
            p.lineTo (map (xc, yb)); p.lineTo (map (xc - th / 2, yb - th / 2)); p.lineTo (map (xc - th / 2, ya + th / 2));
            p.closeSubPath();
            return p;
        };
        const float L = th / 2, R = w - th / 2, T = th / 2, M = h / 2, B = h - th / 2;
        const std::pair<char, Path> segs[] { { 'a', hs (L + gp, R - gp, T) }, { 'b', vs (R, T + gp, M - gp) }, { 'c', vs (R, M + gp, B - gp) },
                                             { 'd', hs (L + gp, R - gp, B) }, { 'e', vs (L, M + gp, B - gp) }, { 'f', vs (L, T + gp, M - gp) },
                                             { 'g', hs (L + gp, R - gp, M) } };
        const String on (segmentsOf (digits[i]));
        for (const auto& [k, p] : segs)
        {
            if (on.containsChar (k)) lit.addPath (p);
            else { g.setColour (kLedRedOff); g.fillPath (p); }
        }
        // decimal point
        const float d = 0.12f * h, dx = x + (float) (i + 1) * pitch - 0.13f * h;
        const Rectangle<float> dp (dx, y + h - d, d, d);
        if (std::find (dps.begin(), dps.end(), i) != dps.end())
            lit.addRectangle (dp);
        else
        {
            g.setColour (kLedRedOff);
            g.fillRect (dp);
        }
    }
    glowPaths (g, lit, h * 0.05f, 0.7f);
}

void ladder (Graphics& g, float x0, float x1, float y, int n, int litN)
{
    redWindow (g, Rectangle<float>::leftTopRightBottom (x0 - 5.0f, y - 8.0f, x1 + 5.0f, y + 8.0f));
    const float cw = (x1 - x0) / (float) n;
    Path lit;
    for (int i = 0; i < n; ++i)
    {
        const auto b = Rectangle<float>::leftTopRightBottom (x0 + (float) i * cw + 0.9f, y - 4.5f, x0 + (float) (i + 1) * cw - 0.9f, y + 4.5f);
        if (i < litN) lit.addRectangle (b);
        else { g.setColour (kLedRedOff); g.fillRect (b); }
    }
    glowPaths (g, lit, 2.0f, 0.8f);
}

// ---- the face ------------------------------------------------------------------------------------
const Rectangle<float> kWin = Rectangle<float>::leftTopRightBottom (450.0f, 34.0f, 1400.0f, 296.0f);
constexpr float kSecAir0 = 462.0f, kSecAir1 = 700.0f, kSecSheen0 = 720.0f, kSecSheen1 = 944.0f, kSecSafe0 = 964.0f, kSecSafe1 = 1388.0f;
constexpr float kKnobY = 458.0f, kKnobR = 58.0f;
constexpr float kRearKnobY = 248.0f, kRearKnobR = 40.0f;

void labelWindow (Graphics& g, const DisplayState& st)
{
    const float x0 = kWin.getX(), y0 = kWin.getY(), x1 = kWin.getRight(), y1 = kWin.getBottom();
    // The cream label, laid into the frame of the picture.
    fillGrad (g, rrect (kWin, 4.0f), kWin, Colour (245, 241, 229), Colour (222, 214, 193), 90.0f);

    // headings + gold rule (the KASET cassette-label setting)
    text (g, kSecAir0 + 4, y0 + 16, utf ("AIR · TOP-BAND LIFT"), legend (8.0f), kInk, Anchor::left, 1.8f);
    text (g, kSecSheen0 + 4, y0 + 16, utf ("SHEEN · ACTIVITY"), legend (8.0f), kInk, Anchor::left, 1.8f);
    text (g, kSecSafe0 + 4, y0 + 16, "MASTER SAFE", legend (8.0f), kInk, Anchor::left, 1.8f);
    text (g, x1 - 14, y0 + 16, "SUBVERSELAB", legend (7.5f), kInk, Anchor::right, 1.8f);
    g.setColour (kGold);
    g.fillRect (Rectangle<float>::leftTopRightBottom (x0 + 12, y0 + 27, x1 - 12, y0 + 30));
    g.setColour (kGold.withAlpha ((juce::uint8) 150));
    for (float xs : { kSecSheen0 - 10, kSecSafe0 - 10, kSecSafe0 + 212 })
        g.fillRect (Rectangle<float>::leftTopRightBottom (xs, y0 + 40, xs + 1.0f, y1 - 26));

    // ---- AIR: the shelf target in 7-segment (6 x AIR dB at 11 kHz), the live lift on a 0..6 dB ladder
    const float ax = kSecAir0 + 4;
    redWindow (g, Rectangle<float>::leftTopRightBottom (ax, y0 + 42, ax + 118, y0 + 118));
    sevenDp (g, ax + 12, y0 + 52, 56, st.airDigits, 46);
    text (g, ax + 128, y0 + 58, "dB", legend (12.0f), kInk, Anchor::left, 1.2f);
    text (g, ax + 128, y0 + 78, "AT 11 kHz", legend (7.5f), kInk, Anchor::left, 1.0f);
    text (g, ax + 128, y0 + 92, "SET BY AIR", fine (7.0f), kInk2, Anchor::left, 0.8f);
    redLed (g, ax + 134, y0 + 111, 3.0f, st.liftOn);
    text (g, ax + 143, y0 + 111.5f, "LIFT", legend (7.5f), st.liftOn ? kInk : kInk2, Anchor::left, 1.2f);
    const float lx0 = ax + 6, lx1 = kSecAir1 - 10, ly = y0 + 170;
    text (g, ax, ly - 22, utf ("LIVE · dB ADDED ABOVE 8 kHz"), legend (7.5f), kInk, Anchor::left, 1.2f);
    ladder (g, lx0, lx1, ly, 12, st.liftLamps);
    for (int db = 0; db <= 6; ++db)
    {
        const float xx = lx0 + (lx1 - lx0) * (float) db / 6.0f;
        line (g, { xx, ly + 9 }, { xx, ly + 14 }, 1.0f, kInk);
        text (g, xx, ly + 22, String (db), legend (7.5f), kInk);
    }
    text (g, ax, y1 - 14, "AIR 10 = +6 dB SHELF AT 11 kHz", fine (7.0f), kInk2, Anchor::left, 0.8f);

    // ---- SHEEN: activity ladders (no time, no decay read-out: a colour, not a room)
    const float sx0 = kSecSheen0, sx1 = kSecSheen1;
    redLed (g, sx0 + 10, y0 + 50, 4.2f, st.sheenOn);
    text (g, sx0 + 22, y0 + 50.5f, "SHEEN ON", legend (9.0f), st.sheenOn ? kInk : kInk2, Anchor::left, 1.6f);
    text (g, sx0 + 4, y0 + 74, utf ("CHIRP · TWANG · SPARKLE"), legend (7.5f), kInk, Anchor::left, 1.2f);
    text (g, sx0 + 4, y0 + 88, "SPRING RETURN RE INPUT, dB", fine (7.0f), kInk2, Anchor::left, 0.8f);
    const float bx0 = sx0 + 24, bx1 = sx1 - 12, by = y0 + 116;
    for (int i = 0; i < 2; ++i)
    {
        const float yy = by + (float) i * 22.0f;
        text (g, bx0 - 12, yy + 0.5f, i == 0 ? "L" : "R", legend (8.0f), kInk);
        ladder (g, bx0, bx1, yy, 16, st.sheenLamps[i]);
    }
    const char* scale[] { "\xe2\x88\x92" "30", "\xe2\x88\x92" "24", "\xe2\x88\x92" "18", "\xe2\x88\x92" "12", "\xe2\x88\x92" "6", "0" };
    for (int k = 0; k < 6; ++k)
    {
        const float xx = bx0 + (bx1 - bx0) * (float) k / 5.0f;
        line (g, { xx, by + 31 }, { xx, by + 36 }, 1.0f, kInk);
        text (g, xx, by + 44, utf (scale[k]), legend (7.5f), kInk);
    }
    text (g, sx0 + 4, y0 + 214, "LIGHTS ON TRANSIENTS,", fine (7.0f), kInk2, Anchor::left, 0.8f);
    text (g, sx0 + 4, y0 + 226, "FALLS AWAY AT ONCE", fine (7.0f), kInk2, Anchor::left, 0.8f);
    text (g, sx0 + 4, y1 - 14, utf ("SHEEN · SHORT SPRING GLUE · NOT A ROOM"), fine (7.0f), kInk2, Anchor::left, 0.8f);

    // ---- MASTER SAFE: MID ONLY, CEILING and LATENCY lamps, the auto-gain read-out
    const float mx = kSecSafe0 + 4;
    const bool on = st.safeOn;
    redLed (g, mx + 8, y0 + 50, 4.2f, on);
    text (g, mx + 20, y0 + 50.5f, "MID ONLY", legend (9.0f), on ? kInk : kInk2, Anchor::left, 1.6f);
    text (g, mx + 20, y0 + 64, "SIDE PASSES UNTOUCHED", fine (6.8f), kInk2, Anchor::left, 0.6f);
    redLed (g, mx + 8, y0 + 92, 4.2f, on);
    text (g, mx + 20, y0 + 92.5f, utf ("CEILING \xe2\x88\x92" "0.3 dBTP"), legend (9.0f), on ? kInk : kInk2, Anchor::left, 1.4f);
    text (g, mx + 20, y0 + 106, utf ("TRUE-PEAK, 4\xc3\x97 ESTIMATE"), fine (6.8f), kInk2, Anchor::left, 0.6f);
    redLed (g, mx + 8, y0 + 134, 4.2f, on);
    text (g, mx + 20, y0 + 134.5f, "LATENCY " + st.latency + " SMP", legend (9.0f), on ? kInk : kInk2, Anchor::left, 1.4f);
    text (g, mx + 20, y0 + 148, utf ("AT 48 kHz · 74 AT 44.1 kHz"), fine (6.8f), kInk2, Anchor::left, 0.6f);
    text (g, mx + 4, y1 - 14, "OFF: FULL STEREO, 0 LATENCY", fine (7.0f), kInk2, Anchor::left, 0.8f);
    const float gx = kSecSafe0 + 222;
    text (g, gx + 4, y0 + 50.5f, "AUTO-GAIN", legend (9.0f), on ? kInk : kInk2, Anchor::left, 1.6f);
    text (g, gx + 4, y0 + 64, "K-WEIGHTED, HOLDS LOUDNESS", fine (6.8f), kInk2, Anchor::left, 0.6f);
    redWindow (g, Rectangle<float>::leftTopRightBottom (gx + 4, y0 + 82, gx + 142, y0 + 150));
    sevenDp (g, gx + 14, y0 + 91, 48, st.gainDigits, 38);
    text (g, gx + 150, y0 + 104, "dB", legend (12.0f), kInk, Anchor::left, 1.0f);
    text (g, gx + 4, y0 + 176, utf ("\xc2\xb1" "12 dB RANGE, 1.5 S WINDOW"), fine (6.8f), kInk2, Anchor::left, 0.6f);
    text (g, gx + 4, y0 + 188, "DARK WHEN MASTER SAFE IS OFF", fine (6.8f), kInk2, Anchor::left, 0.6f);
    juce::ignoreUnused (kSecSafe1);
}
void toggleLegends (Graphics& g, float cx, float cy, const String& label)
{
    text (g, cx + 20.0f, cy - 26.0f, "ON", fine (7.5f), kCream);
    text (g, cx + 20.0f, cy + 26.0f, "OFF", fine (7.5f), kCream);
    if (label.isNotEmpty())
        lt (g, cx, cy + 50.0f, label, 10.5f, 2.4f);
}

/** A logo image drawn at a height, anchored at its right edge; returns its width. */
float logoRight (Graphics& g, const juce::Image& img, float xRight, float yMid, float h)
{
    if (img.isNull())
        return 0.0f;
    const float w = h * (float) img.getWidth() / (float) img.getHeight();
    g.setOpacity (1.0f);
    g.drawImage (img, Rectangle<float> (xRight - w, yMid - h * 0.5f, w, h), juce::RectanglePlacement::stretchToFit);
    return w;
}

/** A soft lamp glow over the picture. */
void glow (Graphics& g, Point<float> c, float r, Colour col, float strength)
{
    g.setGradientFill (juce::ColourGradient (col.withAlpha (strength), c, col.withAlpha (0.0f), c.translated (r, 0.0f), true));
    g.fillEllipse (c.x - r, c.y - r, 2.0f * r, 2.0f * r);
}

/** One note of the "?" overlay. */
void note (Graphics& g, float x, float y, float w, const String& head, const String& body)
{
    juce::AttributedString a;
    a.append (head + "\n", legend (10.5f).withExtraKerningFactor (0.08f), Theme::goldLight);
    a.append (body, fine (11.0f), Theme::ink);
    a.setLineSpacing (1.5f);
    juce::TextLayout t;
    t.createLayout (a, w - 24.0f);
    const Rectangle<float> box (x, y, w, t.getHeight() + 18.0f);
    g.setColour (Theme::panelDeep.withAlpha (0.96f));
    g.fillRoundedRectangle (box, 5.0f);
    g.setColour (kGold);
    g.drawRoundedRectangle (box, 5.0f, 1.0f);
    t.draw (g, box.reduced (12.0f, 9.0f));
}

// Where the lit parts of the "on" picture are (front units).
Rectangle<int> keyArea (const juce::Component& key) { return key.getBounds().reduced (4); }
const Point<float> kBypassAt { 1478.0f, 118.0f }, kSafeAt { 124.0f, 440.0f }, kLampAt { 204.0f, 404.0f };
Rectangle<int> leverArea (Point<float> c) { return Rectangle<float> (c.x - 26.0f, c.y - 50.0f, 52.0f, 100.0f).toNearestInt(); }
constexpr float kFootY = 611.0f, kHelpX = 1478.0f;
// The rear in its own units (front x 3/4): the foot line, the "?" and the icon stand where they stand on the front.
constexpr float kRearUnit = 0.75f, kRearFootY = kFootY * kRearUnit, kRearHelpX = kHelpX * kRearUnit, kRearMarkRight = 1530.0f * kRearUnit;
} // namespace

//==============================================================================
HavaLookAndFeel::HavaLookAndFeel()
{
    // Menus, tooltips and buttons too: nothing on the panel asks the system for a font.
    setDefaultSansSerifTypeface (faces->regular);
    setColour (juce::PopupMenu::backgroundColourId, Theme::panelDeep);
    setColour (juce::PopupMenu::textColourId, Theme::ink);
    setColour (juce::TooltipWindow::backgroundColourId, Theme::panelDeep);
    setColour (juce::BubbleComponent::backgroundColourId, Theme::panelDeep);
    setColour (juce::BubbleComponent::outlineColourId, Theme::gold);
    setColour (juce::TooltipWindow::textColourId, Theme::ink);
}

//==============================================================================
const juce::Image& Art::at (juce::Graphics& g, int unitsW, int unitsH)
{
    // The picture is brought to the size of this screen once and copied from then on.
    const float s = juce::jlimit (0.25f, 4.0f, g.getInternalContext().getPhysicalPixelScaleFactor());
    if (! juce::exactlyEqual (s, scaledFor))
    {
        scaledFor = s;
        const int w = juce::roundToInt ((float) unitsW * s), h = juce::roundToInt ((float) unitsH * s);
        scaled = (original.getWidth() == w ? original : original.rescaled (w, h, juce::Graphics::highResamplingQuality)).convertedToFormat (juce::Image::RGB);
    }
    return scaled;
}

//==============================================================================
Knob::Knob (HavaProcessor& p, const char* paramId, const char* n, const char* w, float x, float y, float radius)
    : id (paramId), name (n), cx (x), cy (y), r (radius), proc (p)
{
    what = w;
    setSliderStyle (RotaryVerticalDrag);
    setTextBoxStyle (NoTextBox, false, 0, 0);
    setRotaryParameters (kStart, kEnd, true);
    setTitle (name);
    attachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (proc.apvts, id, *this);
    setDoubleClickReturnValue (false, 0.0);   // the attachment sets one; ours goes through a gesture, so it can be undone
    const float half = r * 1.3f;
    setBounds (Rectangle<float> (cx - half, cy - half, 2 * half, 2 * half).toNearestInt());
    settle();
}

juce::String Knob::valueText() const { return proc.apvts.getParameter (id)->getCurrentValueAsText(); }

void Knob::mouseDoubleClick (const juce::MouseEvent&)
{
    // Back to its default: where the loaded MOOD puts it (UI signature 2; owner 29 Dec 2026: "knoba çift tıklayınca yerine dönecek").
    if (isEnabled())
        svl::setParamAsGesture (proc.apvts.getParameter (id), proc.moodValue (id));
}

void Knob::openEntry (Point<float> at)
{
    auto* face = getParentComponent();
    if (face == nullptr)
        return;
    if (entry == nullptr)
    {
        entry = std::make_unique<juce::TextEditor> (name + " value");
        entry->setJustification (juce::Justification::centred);
        entry->setFont (legend (11.0f));
        entry->setIndents (4, 4);
        entry->setColour (juce::TextEditor::backgroundColourId, Theme::panelDeep);
        entry->setColour (juce::TextEditor::textColourId, Theme::goldLight);
        entry->setColour (juce::TextEditor::highlightColourId, kGold.withAlpha (0.35f));
        entry->setColour (juce::TextEditor::highlightedTextColourId, kCream);
        entry->setColour (juce::CaretComponent::caretColourId, kCream);
        entry->setColour (juce::TextEditor::outlineColourId, kGold);
        entry->setColour (juce::TextEditor::focusedOutlineColourId, kGold);
        entry->setSelectAllWhenFocused (true);
        // Closing only hides the box, so it is safe inside its own callbacks.
        entry->onReturnKey = [this] { closeEntry (true); };
        entry->onEscapeKey = [this] { closeEntry (false); };
        entry->onFocusLost = [this] { closeEntry (false); };
        face->addChildComponent (*entry);
    }
    const bool onValue = at.x >= 0.0f;   // opened from the gold value: sit on its line, clear of the knob's name above it
    const float w = juce::jmax (96.0f, r * 1.9f), h = onValue ? 20.0f : 26.0f;
    at = onValue ? at.translated (0.0f, 3.0f) : Point<float> (cx, cy);
    auto box = juce::Rectangle<float> (w, h).withCentre (at);
    box = box.constrainedWithin (face->getLocalBounds().toFloat().reduced (4.0f));   // never outside the panel
    entry->setBounds (box.toNearestInt());
    entry->setText (valueText(), juce::dontSendNotification);
    entry->setVisible (true);
    entry->toFront (true);
    entry->grabKeyboardFocus();
    entry->selectAll();
}

void Knob::closeEntry (bool apply)
{
    if (! entryOpen())
        return;
    entry->setVisible (false);   // first, so a focus change while setting the value does not come back here
    if (apply)
        if (auto* p = proc.apvts.getParameter (id))
        {
            const auto t = entry->getText().trim();
            if (t.containsAnyOf ("0123456789"))
                svl::setParamAsGesture (p, p->convertFrom0to1 (p->getValueForText (t)));
        }
}

void Knob::settle() { shown = valueToProportionOfLength (getValue()); repaint(); }

void Knob::glide()
{
    const double to = valueToProportionOfLength (getValue());
    if (juce::exactlyEqual (shown, to))
        return;
    if (isMouseButtonDown() || ! isShowing())
        shown = to;
    else
    {
        const double step = juce::jmax (0.004, std::abs (to - shown) * 0.3);
        shown = std::abs (to - shown) <= step ? to : shown + (to > shown ? step : -step);
    }
    repaint();
}

void Knob::paint (juce::Graphics& g)
{
    // Gold index, engraved into the cap and run onto the knurled skirt; the body is the picture's.
    const auto c = getLocalBounds().toFloat().getCentre();
    const float a = -135.0f + 270.0f * (float) shown, alpha = dim ? 0.4f : 1.0f;
    const auto p0 = polar (c.x, c.y, r * 0.23f, a), p1 = polar (c.x, c.y, r * 0.96f, a);
    const float wd = juce::jmax (2.0f, r * 0.075f);
    g.setColour (juce::Colours::black.withAlpha (0.55f * alpha));
    g.drawLine ({ p0.translated (0.0f, r * 0.025f), p1.translated (0.0f, r * 0.025f) }, wd * 1.6f);
    g.setGradientFill (juce::ColourGradient (Theme::goldLight.withMultipliedAlpha (alpha), p1, Theme::gold.withMultipliedAlpha (alpha), p0, false));
    g.drawLine ({ p0, p1 }, wd);
}

//==============================================================================
KeyButton::KeyButton (const juce::String& t, float fontSize, float track, const juce::String& w)
    : juce::Button (t), size (fontSize), tracking (track)
{
    what = w;
    setMouseCursor (juce::MouseCursor::PointingHandCursor);
}

void KeyButton::paintButton (juce::Graphics& g, bool, bool down)
{
    // The cap is in the picture, 12 units inside this component; the legend is printed on it.
    const auto b = getLocalBounds().toFloat().reduced (12.0f);
    if (down)
    {
        g.setColour (juce::Colours::black.withAlpha (0.18f));
        g.fillRoundedRectangle (b, 4.0f);
    }
    ::text (g, b.getCentreX(), b.getCentreY() + (down ? 1.5f : 0.5f), getButtonText(), legend (size), kInk, Anchor::middle, tracking);
}

void HelpKey::paintButton (juce::Graphics& g, bool over, bool)
{
    const auto q = getLocalBounds().toFloat().withSizeKeepingCentre (17.0f * unit, 17.0f * unit);
    g.setColour (open || over ? Theme::goldLight : kCream.withAlpha (0.85f));
    g.drawEllipse (q, 1.2f * unit);
    ::text (g, q.getCentreX() + 0.3f * unit, q.getCentreY() + 0.3f * unit, "?", legend (11.0f * unit), open || over ? Theme::goldLight : kCream);
}

void LabelWindow::paint (juce::Graphics& g)
{
    g.addTransform (juce::AffineTransform::translation ((float) -getX(), (float) -getY()));
    labelWindow (g, state);
}

//==============================================================================
Knob& Face::addKnob (const char* id, const char* name, const char* what, float cx, float cy, float r)
{
    knobs.push_back (std::make_unique<Knob> (proc, id, name, what, cx, cy, r));
    addAndMakeVisible (*knobs.back());
    valueSpots.push_back (std::make_unique<ValueSpot> (*knobs.back()));
    addAndMakeVisible (*valueSpots.back());
    return *knobs.back();
}

void Face::placeValueSpot (Knob& k, float y, float w, float h)
{
    if (auto* s = valueSpotOf (k))
        s->setBounds (Rectangle<float> (w, h).withCentre ({ k.cx, y }).toNearestInt());
}

ValueSpot* Face::valueSpotOf (const Knob& k) const
{
    for (auto& s : valueSpots)
        if (&s->knob == &k)
            return s.get();
    return nullptr;
}

void Face::setHovered (juce::Component* c)
{
    if (auto* s = dynamic_cast<ValueSpot*> (c))
        c = &s->knob;   // resting on the value shows the knob's line
    if (dynamic_cast<Described*> (c) == nullptr || c->getParentComponent() != this)
        c = nullptr;
    if (c == hovered)
        return;
    hovered = c;
    lastHover = hoverText();
    repaint (hoverArea);
}

juce::String Face::hoverText() const
{
    if (auto* d = dynamic_cast<Described*> (hovered))
        return d->head() + "\n" + d->what;
    return {};
}

void Face::paintHoverLine (juce::Graphics& g, float x, float y, float maxW) const
{
    const auto t = hoverText();
    if (t.isEmpty())
        return;
    const auto head = t.upToFirstOccurrenceOf ("\n", false, false), body = t.fromFirstOccurrenceOf ("\n", false, false);
    const float w = text (g, x, y, head, legend (9.5f), Theme::goldLight, Anchor::left, 1.4f) + 14.0f;
    g.setColour (kCream);
    g.setFont (fine (10.0f));
    g.drawText (body, Rectangle<float> (x + w, y - 8.0f, maxW - w, 16.0f), juce::Justification::centredLeft, true);
}

void Face::paintOverChildren (juce::Graphics& g)
{
    if (! help.open)
        return;
    g.fillAll (juce::Colours::black.withAlpha (0.5f));
    paintHelp (g);
}

//==============================================================================
FrontPanel::FrontPanel (HavaProcessor& p) : Face (p, HavaEditor::kW, HavaEditor::kH)
{
    mark = juce::ImageCache::getFromMemory (BinaryData::mark_cream_png, BinaryData::mark_cream_pngSize);
    off.original = juce::ImageCache::getFromMemory (BinaryData::front_off_jpg, BinaryData::front_off_jpgSize);
    on.original = juce::ImageCache::getFromMemory (BinaryData::front_on_jpg, BinaryData::front_on_jpgSize);
    setOpaque (true);

    addAndMakeVisible (window);
    air = &addKnob ("air", "AIR", "Opens the top end; AIR 10 = +6 dB shelf at 11 kHz. Sharp S sounds are held back.", 581.0f, kKnobY, kKnobR);
    sheen = &addKnob ("sheen", "SHEEN", "A short spring under the top end: glue, not a room.", 832.0f, kKnobY, kKnobR);
    output = &addKnob ("output", "OUTPUT", "Level after HAVA.", 1176.0f, kKnobY, kKnobR);

    addAndMakeVisible (bypass);
    addAndMakeVisible (masterSafe);
    bypassAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (proc.apvts, "bypass", bypass);
    safeAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (proc.apvts, "masterSafe", masterSafe);
    bypass.setTitle ("Bypass");
    masterSafe.setTitle ("Master Safe");

    const char* moodLines[] { "A little air, a trace of spring.", "Full air with a short spring under it: the state HAVA opens in.",
                              "Air and more spring.", "The spring alone, no air.", "Air for the master: no spring, MASTER SAFE on." };
    for (int i = 0; i < HavaProcessor::kNumMoods; ++i)
    {
        auto k = std::make_unique<KeyButton> (HavaProcessor::moodNames[i], 8.2f, 1.0f,
                                              utf (moodLines[i]) + " Press again to go back to it.");
        k->onClick = [this, i] { proc.selectMood (i); };
        addAndMakeVisible (*k);
        moods.push_back (std::move (k));
    }
    addAndMakeVisible (rearKey);
    addAndMakeVisible (help);
    help.onClick = [this] { setHelp (! help.open); };
    addAndMakeVisible (markLink);

    // CONNECT.md: drawn in the panel's own faces and colours.
    svl::connect::NoticeLine::Style ns;
    ns.font = legend (9.5f);
    ns.tracking = 2.0f;
    ns.text = kCream; ns.action = kGold; ns.edge = kGold; ns.back = Theme::panelDeep;
    notice.setStyle (ns);
    addChildComponent (notice);   // shows itself only when there is something to say
}

void FrontPanel::resized()
{
    markLink.setBounds (svl::markRect (mark, 1530.0f, kFootY, 26.0f).toNearestInt());   // over the icon paint draws
    for (auto* k : { air, sheen, output })
        placeValueSpot (*k, kKnobY + kKnobR * 1.86f + 16.0f, 96.0f, 18.0f);   // over the gold value paint() draws
    help.setBounds (juce::roundToInt (kHelpX) - 12, juce::roundToInt (kFootY) - 12, 24, 24);
    window.setBounds (kWin.toNearestInt());
    notice.setBounds (800, 597, 640, 28);   // right of the hover line, clear of "?" and the icon
    hoverArea = { 60, (int) kFootY - 12, 740, 24 };
    bypass.setBounds (leverArea (kBypassAt));
    masterSafe.setBounds (leverArea (kSafeAt));

    // MOOD keys: 106 x 38, three over two, centred under the MOOD bracket (as in the picture).
    const float bw = 106.0f, bh = 38.0f, gp = 13.0f;
    for (int i = 0; i < (int) moods.size(); ++i)
    {
        const int row = i / 3, col = i % 3, inRow = row == 0 ? 3 : 2;
        const float xStart = 73.0f + (348.0f - ((float) inRow * bw + (float) (inRow - 1) * gp)) * 0.5f;
        const float x0 = xStart + (float) col * (bw + gp), y0 = 190.0f + (float) row * (bh + 14.0f);
        moods[(size_t) i]->setBounds (Rectangle<float> (x0, y0, bw, bh).expanded (12.0f).toNearestInt());
    }
    rearKey.setBounds (Rectangle<float>::leftTopRightBottom (1434.0f, 246.0f, 1522.0f, 280.0f).expanded (12.0f).toNearestInt());
}

void FrontPanel::paint (juce::Graphics& g)
{
    const auto toUnits = [&] (const juce::Image& i) { return juce::AffineTransform::scale ((float) unitsW / (float) i.getWidth(), (float) unitsH / (float) i.getHeight()); };
    const auto& offImg = off.at (g, unitsW, unitsH);
    g.drawImageTransformed (offImg, toUnits (offImg));

    // What is on comes from the second picture: the same hardware with the key lit, the lever up, the lamp lit.
    const auto& onImg = on.at (g, unitsW, unitsH);
    auto lit = [&] (Rectangle<int> r)
    {
        const juce::Graphics::ScopedSaveState keep (g);
        if (g.reduceClipRegion (r))
            g.drawImageTransformed (onImg, toUnits (onImg));
    };
    const int mood = (int) proc.apvts.getRawParameterValue ("mood")->load();
    if (juce::isPositiveAndBelow (mood, (int) moods.size()))
    {
        const auto& k = *moods[(size_t) mood];
        glow (g, k.getBounds().toFloat().getCentre(), 74.0f, Theme::lamp, 0.16f);
        lit (keyArea (k));
    }
    if (bypass.getToggleState())
        lit (leverArea (kBypassAt));
    if (masterSafe.getToggleState())
    {
        lit (leverArea (kSafeAt));
        lit (Rectangle<float> (kLampAt.x - 12.0f, kLampAt.y - 12.0f, 24.0f, 24.0f).toNearestInt());
        glow (g, kLampAt, 22.0f, kLedRed, 0.45f);
    }

    // Top left: the product name only (UI signature 1), as wide as the MOOD keys under it.
    drawWordmark (g, "HAVA", 72.0f, 70.0f, 54.0f, kCream);
    bracket (g, 72.0f, 420.0f, 172.0f, "MOOD");

    // Right column: BYPASS, REAR.
    toggleLegends (g, kBypassAt.x, kBypassAt.y, "BYPASS");
    lt (g, 1478.0f, 292.0f, "SET-UP PANEL", 7.0f, 1.2f, true, Anchor::middle, kMuted);

    // The three big knobs, each under its own section of the window; the gold figure is the value.
    bracket (g, kSecAir0 + 6, kSecAir1 - 6, 334.0f, "AIR");
    bracket (g, kSecSheen0 + 6, kSecSheen1 - 6, 334.0f, "SHEEN");
    bracket (g, kSecSafe0 + 60, kSecSafe1 - 60, 334.0f, "OUT");
    for (auto* k : { air, sheen, output })
    {
        const bool db = k == output;
        knobScale (g, k->cx, kKnobY, kKnobR, k->name, {}, 12.0f, kKnobR * 1.86f,
                   db ? utf ("\xe2\x88\x92" "12") : String ("0"), db ? String ("0") : String ("5"), db ? String ("+12") : String ("10"));
        text (g, k->cx, kKnobY + kKnobR * 1.86f + 16.0f, k->valueText(), legend (10.5f), Theme::goldLight, Anchor::middle, 1.0f);
    }

    // Bottom left: MASTER SAFE and its ceiling lamp.
    bracket (g, 72.0f, 420.0f, 334.0f, "MASTER SAFE");
    toggleLegends (g, kSafeAt.x, kSafeAt.y, {});
    lt (g, kSafeAt.x, 500.0f, "MASTER SAFE", 10.5f, 2.4f);
    lt (g, 218.0f, 404.0f, utf ("CEILING \xe2\x88\x92" "0.3 dBTP · ") + String (latencyShown) + " SMP", 8.0f, 1.2f, false, Anchor::left);
    const char* notes[] { "MID ONLY + AUTO-GAIN.", "FOR THE MIX BUS AND MASTER.", "80 SAMPLES AT 48 kHz,", "74 AT 44.1 kHz; OFF = 0." };
    for (int i = 0; i < 4; ++i)
        lt (g, 200.0f, 432.0f + (float) i * 13.0f, notes[i], 7.0f, 1.0f, true, Anchor::left, kMuted);

    // Footer: what the pointer rests on, then the maker's icon (the link lies over it).
    paintHoverLine (g, 72.0f, kFootY, 720.0f);
    logoRight (g, mark, 1530.0f, kFootY, 26.0f);
}

void FrontPanel::paintHelp (juce::Graphics& g)
{
    note (g, 60, 150, 372, "MOOD", "Five starting points. A key sets AIR, SHEEN, MASTER SAFE and the rear set-up; press it again to go back to them.");
    note (g, 470, 70, 420, "THE WINDOW", "AIR: the shelf at 11 kHz and how much is added now. SHEEN: how much the spring answers. MASTER SAFE: its lamps and the auto-gain.");
    note (g, 920, 120, 340, "BYPASS, REAR", "BYPASS passes the sound untouched. REAR turns the unit round to the spring set-up.");
    note (g, 60, 352, 372, "MASTER SAFE", "For the mix bus and the master: works on the middle only, holds the loudness, stops peaks at -0.3 dBTP. Adds 80 samples of latency at 48 kHz.");
    note (g, 470, 372, 420, "AIR, SHEEN", "AIR opens the top end; sharp S sounds are held back by themselves. SHEEN is a short spring under it: glue, not a room.");
    note (g, 920, 372, 340, "OUTPUT, KNOBS", "OUTPUT sets the level after HAVA. Double-click a knob to put it back where the MOOD set it. Double-click its gold value to type one.");
}

//==============================================================================
RearPanel::RearPanel (HavaProcessor& p) : Face (p, HavaEditor::kRearW, HavaEditor::kRearH)
{
    mark = juce::ImageCache::getFromMemory (BinaryData::mark_cream_png, BinaryData::mark_cream_pngSize);
    plate.original = juce::ImageCache::getFromMemory (BinaryData::rear_jpg, BinaryData::rear_jpgSize);
    setOpaque (true);
    addKnob ("twang", "TWANG", "Spring tone: up to +10 dB at 1.5 kHz in the spring.", 150.0f, kRearKnobY, kRearKnobR);
    addKnob ("tension", "TENSION", "How long the spring's chirp is.", 400.0f, kRearKnobY, kRearKnobR);
    addKnob ("drip", "DRIP", "How much the spring drips on hits.", 650.0f, kRearKnobY, kRearKnobR);
    addKnob ("lowCut", "LOW CUT", "Cuts the lows on the way into the spring; the dry is never filtered.", 998.0f, kRearKnobY, kRearKnobR);
    addAndMakeVisible (frontKey);
    help.unit = kRearUnit;
    addAndMakeVisible (help);
    help.onClick = [this] { setHelp (! help.open); };
    addAndMakeVisible (markLink);
}

void RearPanel::setSpringIdle (bool idle)
{
    if (idle == springIdle)
        return;
    springIdle = idle;
    for (auto& k : knobs)
        k->setDim (idle);
    repaint();
}

void RearPanel::resized()
{
    // Not on the concept plate: the key back to the front, at the plate's bottom right.
    frontKey.setBounds (Rectangle<float>::leftTopRightBottom (1068.0f, 400.0f, 1156.0f, 428.0f).expanded (12.0f).toNearestInt());
    for (auto& k : knobs)
        placeValueSpot (*k, kRearKnobY + kRearKnobR * 2.0f + 15.0f, 80.0f, 16.0f);   // over the gold value paint() draws
    markLink.setBounds (svl::markRect (mark, kRearMarkRight, kRearFootY, 26.0f * kRearUnit).toNearestInt());   // over the icon paint draws
    help.setBounds (Rectangle<float> (24.0f * kRearUnit, 24.0f * kRearUnit).withCentre ({ kRearHelpX, kRearFootY }).toNearestInt());
    hoverArea = { 30, (int) kRearFootY - 12, 1040, 24 };
}

void RearPanel::paint (juce::Graphics& g)
{
    const auto& img = plate.at (g, unitsW, unitsH);
    g.drawImageTransformed (img, juce::AffineTransform::scale ((float) unitsW / (float) img.getWidth(), (float) unitsH / (float) img.getHeight()));

    lt (g, 44.0f, 60.0f, utf ("HAVA · REAR PANEL"), 11.0f, 3.0f, false, Anchor::left);
    lt (g, 44.0f, 78.0f, "SET-UP FOR THE SPRING SHEEN. EVERY MOOD SETS THESE; CHANGE THEM ONLY TO OVERRIDE.",
        7.5f, 1.2f, true, Anchor::left, kMuted);
    groove (g, 96.0f, 30.0f, 1170.0f);

    const float r = kRearKnobR, cy = kRearKnobY;
    bracket (g, 44.0f, 760.0f, 130.0f, "SPRING SHEEN");
    bracket (g, 840.0f, 1156.0f, 130.0f, "SHEEN SEND");
    // These four act on the SHEEN spring only. With SHEEN at 0 (e.g. MASTER AIR) they do nothing, so they are drawn
    // dimmed (knob bodies, scales, pointers). They stay adjustable.
    if (springIdle)
    {
        g.setColour (Colour (6, 34, 31).withAlpha (0.55f));
        for (auto& k : knobs)
            g.fillEllipse (k->cx - r * 1.04f, cy - r * 1.04f, r * 2.08f, r * 2.08f);
        g.beginTransparencyLayer (0.4f);
    }
    for (auto& k : knobs)
    {
        const bool hz = k->id == "lowCut";
        knobScale (g, k->cx, cy, r, k->name, {}, 10.5f, r * 2.0f, hz ? String ("20") : String ("0"), hz ? String ("80") : String ("5"), hz ? String ("300") : String ("10"));
        text (g, k->cx, cy + r * 2.0f + 15.0f, k->valueText(), legend (9.5f), Theme::goldLight, Anchor::middle, 1.0f);
    }
    if (springIdle)
        g.endTransparencyLayer();

    // Gold dots: where the loaded MOOD puts each control (a double-click returns there).
    g.setColour (kGold);
    for (auto& k : knobs)
    {
        const float v = proc.apvts.getParameter (k->id)->convertTo0to1 (proc.moodValue (k->id));
        const auto p = polar (k->cx, cy, r * 1.2f, -135.0f + 270.0f * v);
        g.fillEllipse (p.x - 2.6f, p.y - 2.6f, 5.2f, 5.2f);
    }
    lt (g, 600.0f, 398.0f, "TWANG, TENSION, DRIP AND LOW CUT ACT ON THE SHEEN SPRING. WITH SHEEN AT 0 THEY DO NOTHING.", 7.5f, 1.2f, true, Anchor::middle,
        springIdle ? kGold : kMuted);
    const int mood = juce::jlimit (0, HavaProcessor::kNumMoods - 1, (int) proc.apvts.getRawParameterValue ("mood")->load());
    lt (g, 600.0f, 416.0f, utf ("\xe2\x97\x8f = WHERE ") + HavaProcessor::moodNames[mood] + " PUTS IT; DOUBLE-CLICK A KNOB TO GO BACK THERE",
        7.5f, 1.2f, true, Anchor::middle, kMuted);

    paintHoverLine (g, 44.0f, kRearFootY, 1020.0f);
    logoRight (g, mark, kRearMarkRight, kRearFootY, 26.0f * kRearUnit);   // icon only, bottom right as on the front
}

void RearPanel::paintHelp (juce::Graphics& g)
{
    note (g, 40, 150, 700, "SPRING SHEEN", "TWANG, TENSION and DRIP voice the short spring under the top end. With SHEEN at 0 on the front they do nothing and stand dimmed.");
    note (g, 800, 150, 360, "LOW CUT", "Filters what goes into the spring, so the kick stays out of it. The dry sound is never filtered.");
    note (g, 40, 300, 700, "GOLD DOTS", "Where the loaded MOOD puts each knob. Double-click a knob to go back there. Double-click its gold value to type one. FRONT turns the unit round again.");
}

//==============================================================================
HavaEditor::HavaEditor (HavaProcessor& p)
    : AudioProcessorEditor (&p), proc (p), front (p), rear (p)
#if SVL_LICENSING
    , licenseOverlay (p.license)
#endif
{
    setLookAndFeel (&lnf);
    setWantsKeyboardFocus (true);
    addMouseListener (this, true);
    front.setBounds (0, 0, kW, kH);
    rear.setBounds (0, 0, kRearW, kRearH);
    addAndMakeVisible (front);
    addChildComponent (rear);
    front.rearKey.onClick = [this] { showRear (true); };
    rear.frontKey.onClick = [this] { showRear (false); };

    setResizable (false, false);   // one fixed size, no corner grip (owner 28 Dec 2026, YANKI; the same word for MIHENK on 18 Dec)
    setSize (1280, 1280 * kH / kW);

#if SVL_LICENSING
    licenseButton.setColour (juce::TextButton::buttonColourId, juce::Colours::transparentBlack);
    licenseButton.setColour (juce::TextButton::textColourOffId, Theme::ink.withAlpha (0.6f));
    licenseButton.onClick = [this] { licenseOverlay.refresh(); licenseOverlay.setVisible (true); licenseOverlay.toFront (true); };
    addAndMakeVisible (licenseButton);
    addChildComponent (licenseOverlay);
    licenseOverlay.setVisible (! proc.license.isLicensed());
#endif
    lastTick = juce::Time::getMillisecondCounterHiRes();
    tick (0.0);
    startTimerHz (30);
}

bool HavaEditor::keyPressed (const juce::KeyPress& key)
{
#if SVL_LICENSING
    if (licenseOverlay.isVisible())
        return false;
#endif
    if (face().helpOpen() && key == juce::KeyPress::escapeKey)
    {
        setHelp (false);
        return true;
    }
    return svl::handleUndoKey (proc.undo, key);
}

void HavaEditor::mouseDown (const juce::MouseEvent& e)
{
#if SVL_LICENSING
    if (licenseOverlay.isVisible())
        return;
#endif
    if (face().helpOpen() && e.eventComponent != &face().help)
        setHelp (false);
    svl::takeFocusOnClick (*this, e);
}

void HavaEditor::hover (juce::Component* c)
{
    front.setHovered (c);
    rear.setHovered (c);
}

HavaEditor::~HavaEditor()
{
    setLookAndFeel (nullptr);
}

void HavaEditor::paint (juce::Graphics& g)
{
    g.fillAll (Colour (4, 26, 24));
}

void HavaEditor::resized()
{
    const float s = (float) getWidth() / (float) kW;
    front.setTransform (juce::AffineTransform::scale (s));
    rear.setTransform (juce::AffineTransform::scale (s * (float) kW / (float) kRearW));   // 1200 x 480 is 5:2 too
    proc.editorWidth = getWidth();
#if SVL_LICENSING
    licenseOverlay.setBounds (getLocalBounds());
    licenseButton.setBounds (juce::roundToInt (1380.0f * s), juce::roundToInt ((kFootY - 10.0f) * s), 70, 20);
#endif
}

void HavaEditor::showRear (bool showIt)
{
    front.setHelp (false);
    rear.setHelp (false);
    rear.setVisible (showIt);
    front.setVisible (! showIt);
    hover (nullptr);
}

void HavaEditor::settleForSnapshot()
{
    liftShown = 0.0f;
    sheenShown[0] = sheenShown[1] = -120.0f;
    tick (0.0);
    for (auto* f : { (Face*) &front, (Face*) &rear })
        for (auto& k : f->knobs)
            k->settle();
    front.repaint();
    rear.repaint();
}

void HavaEditor::timerCallback()
{
    const double now = juce::Time::getMillisecondCounterHiRes();
    tick ((now - lastTick) * 0.001);
    lastTick = now;
}

void HavaEditor::tick (double dt)
{
#if SVL_LICENSING
    if (! proc.license.isLicensed() && ! licenseOverlay.isVisible())
    {
        licenseOverlay.refresh();
        licenseOverlay.setVisible (true);
    }
#endif
    auto v = [this] (const char* id) { return proc.apvts.getRawParameterValue (id)->load(); };
    const float air = v ("air"), sheen = v ("sheen");
    const bool safe = v ("masterSafe") > 0.5f, bypassed = v ("bypass") > 0.5f;

    // Ballistics: the ladders jump up and fall back (the lift slowly, the sheen at once).
    const float fdt = (float) dt;
    liftShown = juce::jmax (proc.uiAirLiftDb.load(), liftShown - 12.0f * fdt);
    for (int k = 0; k < 2; ++k)
        sheenShown[k] = juce::jmax (proc.uiSheenReDb[k].load(), sheenShown[k] - 45.0f * fdt);

    DisplayState st;
    st.airDigits = String (6.0f * air, 1);
    st.liftOn = air > 0.0f && ! bypassed;
    st.sheenOn = (air > 0.0f || sheen > 0.0f) && ! bypassed;
    st.liftLamps = juce::jlimit (0, 12, (int) std::floor (liftShown / 0.5f + 1.0e-4f));
    for (int k = 0; k < 2; ++k)
        st.sheenLamps[k] = juce::jlimit (0, 16, (int) std::ceil ((sheenShown[k] + 30.0f) / 1.875f - 1.0e-4f));
    st.safeOn = safe;
    st.latency = String (proc.safeLatency());
    if (safe && proc.uiSafeActive.load())
    {
        float ag = proc.uiAutoGainDb.load();
        if (std::abs (ag) < 0.05f)
            ag = 0.0f;
        const String s = std::abs (ag) < 9.95f ? String::formatted ("%+.1f", (double) ag) : String::formatted ("%+.0f", (double) ag);
        st.gainDigits = s.replaceCharacter ('+', ' ');
    }
    else
        st.gainDigits = "---";
    front.window.show (st);

    for (auto* f : { (Face*) &front, (Face*) &rear })
        for (auto& k : f->knobs)
            k->glide();
    rear.setSpringIdle (sheen <= 0.0f);

    // The panels are drawn again only where something printed on them changed.
    const int mood = (int) v ("mood");
    const int look = mood | (bypassed ? 8 : 0) | (safe ? 16 : 0) | (proc.safeLatency() << 5);
    if (look != lastLook)
    {
        lastLook = look;
        front.latencyShown = proc.safeLatency();
        front.repaint();
        rear.repaint();
    }
    for (auto* f : { (Face*) &front, (Face*) &rear })
    {
        juce::String values;
        for (auto& k : f->knobs)
            values << k->valueText() << '|';
        const auto key = values + f->hoverText();
        if (key != f->lastHover)
        {
            f->lastHover = key;
            for (auto& k : f->knobs)
                f->repaint (Rectangle<float> (k->cx - 70.0f, k->cy + k->r * 1.8f, 140.0f, k->r + 30.0f).toNearestInt());
            f->repaint (f == &front ? Rectangle<int> (60, (int) kFootY - 12, 740, 24) : Rectangle<int> (30, (int) kRearFootY - 12, 1040, 24));
        }
    }
}
