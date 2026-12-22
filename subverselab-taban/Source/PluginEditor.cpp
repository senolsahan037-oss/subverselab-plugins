#include "PluginEditor.h"
#include <map>
#include "BinaryData.h"

/*  The TABAN 2 face (panel sketch v1, approved by the owner 7 Dec 2026): 760 x 500, the family's plate and corner screws, no rails (owner 22 Dec 2026).
    RIDE left: a motor fader that moves by itself to the gain TABAN applies now; LIFT and CUT are two yellow end stops on
    its track (drag them). LEVEL middle: IN and OUT bars, TARGET a yellow arrow on the OUT bar (the OUT bar is seen to
    settle at it). Right: the gain on a VFD read-out with LIFT / CUT / HOLD lamps, SPEED and OUTPUT knobs.
*/
namespace
{
using Pt = juce::Point<float>;
constexpr float kPi = juce::MathConstants<float>::pi;
constexpr float kFallDbPerS = 24.0f;    // meter fall

const juce::String kDot (juce::CharPointer_UTF8 ("\xc2\xb7"));
const juce::String kMinus (juce::CharPointer_UTF8 ("\xe2\x88\x92"));

juce::Colour rgb (int r, int g, int b, int a = 255) { return juce::Colour ((juce::uint8) r, (juce::uint8) g, (juce::uint8) b, (juce::uint8) a); }

/** Degrees clockwise from 12 o'clock. */
Pt polar (float cx, float cy, float r, float deg)
{
    const float a = deg * kPi / 180.0f;
    return { cx + std::sin (a) * r, cy - std::cos (a) * r };
}

/** Text anchored 'l', 'm' or 'r' on x, vertically centred on y; track in px per letter. */
void silk (juce::Graphics& g, const juce::String& s, juce::Font f, float x, float y, char h, float track, juce::Colour c)
{
    if (track > 0.0f)
        f = f.withExtraKerningFactor (track / f.getHeight());
    g.setFont (f);
    g.setColour (c);
    const float w = juce::GlyphArrangement::getStringWidth (f, s) + 40.0f, hh = f.getHeight() + 4.0f;
    const float x0 = h == 'l' ? x : h == 'm' ? x - w * 0.5f : x - w;
    const auto j = h == 'l' ? juce::Justification::centredLeft : h == 'm' ? juce::Justification::centred : juce::Justification::centredRight;
    const float shift = h == 'm' ? track * 0.5f : h == 'r' ? track : 0.0f;
    g.drawText (s, juce::Rectangle<float> (x0 + shift, y - hh * 0.5f, w, hh), j, false);
}

float textWidth (const juce::String& s, juce::Font f, float track)
{
    if (track > 0.0f)
        f = f.withExtraKerningFactor (track / f.getHeight());
    return juce::GlyphArrangement::getStringWidth (f, s) - track;
}

juce::ColourGradient grad (juce::Rectangle<float> b, juce::Colour c0, juce::Colour c1, float angle)
{
    const float a = angle * kPi / 180.0f;
    const Pt d (std::cos (a) * b.getWidth() * 0.5f, std::sin (a) * b.getHeight() * 0.5f);
    return juce::ColourGradient (c0, b.getCentre() - d, c1, b.getCentre() + d, false);
}

void softShadow (juce::Graphics& g, juce::Rectangle<float> b, float blur, float opacity, Pt offset, float radius, bool ellipse)
{
    for (int i = 0; i < 3; ++i)
    {
        const auto r = b.translated (offset.x, offset.y).expanded (blur * (float) i * 0.6f);
        g.setColour (juce::Colours::black.withAlpha (opacity * (i == 0 ? 0.5f : 0.22f)));
        if (ellipse) g.fillEllipse (r);
        else g.fillRoundedRectangle (r, radius + blur * (float) i * 0.6f);
    }
}

void glow (juce::Graphics& g, Pt c, float radius, juce::Colour col, float alpha)
{
    g.setGradientFill (juce::ColourGradient (col.withAlpha (alpha), c.x, c.y, col.withAlpha (0.0f), c.x + radius, c.y, true));
    g.fillEllipse (c.x - radius, c.y - radius, radius * 2.0f, radius * 2.0f);
}

juce::Image brushedPlate (int w, int h, juce::Colour top, juce::Colour bottom, int seed)
{
    // Twice the logical size, so the face stays crisp on a Retina display.
    juce::Image img (juce::Image::RGB, w * 2, h * 2, false);
    juce::Graphics g (img);
    g.setGradientFill (juce::ColourGradient (top, 0.0f, 0.0f, bottom, 0.0f, (float) h * 2.0f, false));
    g.fillAll();
    juce::Random rng (seed);
    for (int y = 0; y < h * 2; ++y)
    {
        const float v = rng.nextFloat();
        g.setColour ((v > 0.5f ? juce::Colours::white : juce::Colours::black).withAlpha (0.016f + 0.028f * std::abs (v - 0.5f)));
        g.fillRect (0, y, w * 2, 1);
    }
    for (int i = 0; i < 2600; ++i)
    {
        const float x = rng.nextFloat() * (float) w * 2.0f, len = 60.0f + rng.nextFloat() * 520.0f;
        const int y = rng.nextInt (h * 2);
        g.setColour ((rng.nextBool() ? juce::Colours::white : juce::Colours::black).withAlpha (0.022f + rng.nextFloat() * 0.03f));
        g.drawHorizontalLine (y, x, x + len);
    }
    return img;
}

void groove (juce::Graphics& g, float y, float x0, float x1)
{
    g.setColour (rgb (0, 0, 0, 120));
    g.drawLine (x0, y, x1, y, 1.0f);
    g.setColour (rgb (255, 255, 255, 34));
    g.drawLine (x0, y + 1.2f, x1, y + 1.2f, 0.8f);
}

void bracket (juce::Graphics& g, float x0, float x1, float y, const juce::String& title, float size = 10.5f)
{
    const auto f = Theme::legendEm (size);
    const float cx = (x0 + x1) * 0.5f, tw = textWidth (title, f, 3.0f), gap = 10.0f;
    g.setColour (Theme::ink);
    g.drawLine (x0, y, cx - tw * 0.5f - gap, y, 1.1f);
    g.drawLine (cx + tw * 0.5f + gap, y, x1, y, 1.1f);
    g.drawLine (x0, y, x0, y + 7.0f, 1.1f);
    g.drawLine (x1, y, x1, y + 7.0f, 1.1f);
    silk (g, title, f, cx, y, 'm', 3.0f, Theme::ink);
}

void screw (juce::Graphics& g, float cx, float cy, float r)
{
    softShadow (g, { cx - r, cy - r, 2 * r, 2 * r }, 1.6f, 0.6f, { 1.0f, 2.0f }, 0.0f, true);
    const juce::Rectangle<float> b (cx - r, cy - r, 2 * r, 2 * r);
    g.setGradientFill (grad (b, rgb (236, 237, 233), rgb (120, 124, 121), 45.0f));
    g.fillEllipse (b);
    g.setColour (rgb (0, 0, 0, 90));
    g.drawEllipse (b, 0.8f);
    g.setColour (rgb (40, 42, 41, 230));
    for (float a : { 45.0f, 135.0f })
        g.drawLine ({ polar (cx, cy, r * 0.62f, a), polar (cx, cy, r * 0.62f, a + 180.0f) }, 2.0f);
}

/** The product name in the family's squared, extended stroke letters.
    Letters drawn: A B I K L N R S T U V (TABAN, TUTKAL). Filled as an outline so every renderer draws the same corners. */
void drawProductName (juce::Graphics& g, const juce::String& name, float x, float y, float h, juce::Colour ink)
{
    const float w = 1.34f * h, t = 0.19f * h, r = 0.30f * h, gap = 0.30f * h, in = t * 0.5f;
    juce::Path all;
    float cx = x;
    for (auto ch : name)
    {
        juce::Path p;
        float adv = w;   // advance of this letter (I is only a stem)
        const float L = cx + in, R = cx + w - in, T = y + in, B = y + h - in, M = y + h * 0.5f;
        switch (ch)
        {
            case 'I':
                p.startNewSubPath (L, T - in); p.lineTo (L, B + in);
                adv = t;
                break;
            case 'S':
            {
                // Squared S: top bar, upper-left corner, middle bar, lower-right corner, bottom bar.
                const float Ms = M - h * 0.02f;
                p.startNewSubPath (R + in * 0.2f, T); p.lineTo (L + r, T); p.quadraticTo (L, T, L, T + r);
                p.lineTo (L, Ms - r * 0.6f); p.quadraticTo (L, Ms, L + r * 0.6f, Ms);
                p.lineTo (R - r * 0.6f, Ms); p.quadraticTo (R, Ms, R, Ms + r * 0.6f);
                p.lineTo (R, B - r); p.quadraticTo (R, B, R - r, B); p.lineTo (L - in * 0.2f, B);
                break;
            }
            case 'V':
                p.startNewSubPath (L, T - in); p.lineTo ((L + R) * 0.5f, B); p.lineTo (R, T - in);
                break;
            case 'R':
            {
                // B's upper bowl, full width, on a straight stem, with a diagonal leg.
                const float rb = 0.20f * h, Mb = M + h * 0.02f;
                p.startNewSubPath (L - in, T); p.lineTo (R - rb, T); p.quadraticTo (R, T, R, T + rb);
                p.lineTo (R, Mb - rb); p.quadraticTo (R, Mb, R - rb, Mb); p.lineTo (L, Mb);
                p.startNewSubPath (L, T - in); p.lineTo (L, B + in);
                p.startNewSubPath (L + (R - L) * 0.42f, Mb); p.lineTo (R + in * 0.2f, B + in);
                break;
            }
            case 'T':
                p.startNewSubPath (L - in, T); p.lineTo (R + in, T);
                p.startNewSubPath ((L + R) * 0.5f, T); p.lineTo ((L + R) * 0.5f, B + in);
                break;
            case 'U':
                p.startNewSubPath (L, T - in); p.lineTo (L, B - r); p.quadraticTo (L, B, L + r, B);
                p.lineTo (R - r, B); p.quadraticTo (R, B, R, B - r); p.lineTo (R, T - in);
                break;
            case 'K':
                p.startNewSubPath (L, T - in); p.lineTo (L, B + in);
                p.startNewSubPath (L, M + t * 0.2f); p.lineTo (R, T - in * 0.3f);
                p.startNewSubPath (L + (R - L) * 0.36f, M - h * 0.12f); p.lineTo (R + in * 0.2f, B + in);
                break;
            case 'A':
                p.startNewSubPath (L, B + in); p.lineTo (L, T + r); p.quadraticTo (L, T, L + r, T);
                p.lineTo (R - r, T); p.quadraticTo (R, T, R, T + r); p.lineTo (R, B + in);
                p.startNewSubPath (L, M + h * 0.06f); p.lineTo (R, M + h * 0.06f);
                break;
            case 'L':
                p.startNewSubPath (L, T - in); p.lineTo (L, B); p.lineTo (R + in * 0.2f, B);
                break;
            case 'B':
            {
                // Two squared bowls on a straight stem; the upper one a little narrower.
                const float rb = 0.20f * h, Ru = R - w * 0.08f, Mb = M + h * 0.02f;
                p.startNewSubPath (L - in, T); p.lineTo (Ru - rb, T); p.quadraticTo (Ru, T, Ru, T + rb);
                p.lineTo (Ru, Mb - rb); p.quadraticTo (Ru, Mb, Ru - rb, Mb); p.lineTo (L, Mb);
                p.startNewSubPath (L, Mb); p.lineTo (R - rb, Mb); p.quadraticTo (R, Mb, R, Mb + rb);
                p.lineTo (R, B - rb); p.quadraticTo (R, B, R - rb, B); p.lineTo (L - in, B);
                p.startNewSubPath (L, T - in); p.lineTo (L, B + in);
                break;
            }
            case 'N':
                p.startNewSubPath (L, B + in); p.lineTo (L, T - in);
                p.startNewSubPath (R, T - in); p.lineTo (R, B + in);
                p.startNewSubPath (L + in * 0.4f, T + in * 0.6f); p.lineTo (R - in * 0.4f, B - in * 0.6f);
                break;
            default: break;
        }
        all.addPath (p);
        cx += adv + gap;
    }
    juce::Path outline;
    juce::PathStrokeType (t, juce::PathStrokeType::mitered, juce::PathStrokeType::butt).createStrokedPath (outline, all);
    g.setColour (juce::Colours::black.withAlpha (0.35f));
    g.fillPath (outline, juce::AffineTransform::translation (0.0f, 1.2f));
    g.setColour (ink);
    g.fillPath (outline);
}

void drawLamp (juce::Graphics& g, float cx, float cy, float r, bool on, juce::Colour col, juce::Colour off)
{
    g.setColour (rgb (12, 14, 13));
    g.fillEllipse (cx - r * 1.4f, cy - r * 1.4f, r * 2.8f, r * 2.8f);
    const juce::Rectangle<float> b (cx - r, cy - r, 2 * r, 2 * r);
    if (on)
    {
        glow (g, { cx, cy }, r * 3.2f, col, 0.55f);
        g.setGradientFill (grad (b, rgb (255, 246, 222), col, 60.0f));
    }
    else
        g.setGradientFill (grad (b, off, off.darker (1.2f), 60.0f));
    g.fillEllipse (b);
    g.setColour (rgb (255, 255, 255, 70));
    g.fillEllipse (cx - r * 0.55f, cy - r * 0.7f, r * 0.5f, r * 0.45f);
}

/** One 7-segment digit, slanted 7 degrees. */
void sevenSegment (juce::Graphics& g, float x, float y, float h, char ch, juce::Colour red)
{
    static const std::map<char, const char*> lit {
        { '0', "abcdef" }, { '1', "bc" }, { '2', "abdeg" }, { '3', "abcdg" }, { '4', "bcfg" }, { '5', "acdfg" },
        { '6', "acdefg" }, { '7', "abc" }, { '8', "abcdefg" }, { '9', "abcdfg" }, { '-', "g" }, { ' ', "" } };
    const float w = 0.56f * h, th = 0.13f * h, gp = th * 0.16f, sl = std::tan (7.0f * kPi / 180.0f);
    const float L = th * 0.5f, R = w - th * 0.5f, T = th * 0.5f, M = h * 0.5f, B = h - th * 0.5f;
    auto hs = [&] (float xa, float xb, float yc)
    {
        return std::vector<Pt> { { xa, yc }, { xa + th / 2, yc - th / 2 }, { xb - th / 2, yc - th / 2 }, { xb, yc }, { xb - th / 2, yc + th / 2 }, { xa + th / 2, yc + th / 2 } };
    };
    auto vs = [&] (float xc, float ya, float yb)
    {
        return std::vector<Pt> { { xc, ya }, { xc + th / 2, ya + th / 2 }, { xc + th / 2, yb - th / 2 }, { xc, yb }, { xc - th / 2, yb - th / 2 }, { xc - th / 2, ya + th / 2 } };
    };
    const std::pair<char, std::vector<Pt>> segs[] {
        { 'a', hs (L + gp, R - gp, T) }, { 'b', vs (R, T + gp, M - gp) }, { 'c', vs (R, M + gp, B - gp) }, { 'd', hs (L + gp, R - gp, B) },
        { 'e', vs (L, M + gp, B - gp) }, { 'f', vs (L, T + gp, M - gp) }, { 'g', hs (L + gp, R - gp, M) } };
    const auto it = lit.find (ch);
    const juce::String on (it != lit.end() ? it->second : "");
    for (const auto& [name, pts] : segs)
    {
        juce::Path p;
        for (size_t i = 0; i < pts.size(); ++i)
        {
            const Pt q (x + pts[i].x - (pts[i].y - h * 0.5f) * sl, y + pts[i].y);
            if (i == 0) p.startNewSubPath (q); else p.lineTo (q);
        }
        p.closeSubPath();
        if (on.containsChar ((juce::juce_wchar) name))
        {
            g.setColour (red.withAlpha (0.22f));
            g.strokePath (p, juce::PathStrokeType (h * 0.09f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            g.setColour (red.withAlpha (0.35f));
            g.strokePath (p, juce::PathStrokeType (h * 0.045f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            g.setColour (red);
        }
        else
            g.setColour (Theme::ledRedOff);
        g.fillPath (p);
    }
}

/** The read-out's sign cell: a bar for minus, the bar and an upright for plus; dark when the gain is 0. */
void segmentSign (juce::Graphics& g, float cx, float cy, float h, int sign, juce::Colour red)
{
    const float half = h * 0.17f, th = h * 0.12f;
    auto bar = [&] (juce::Rectangle<float> r, bool lit)
    {
        if (lit)
        {
            g.setColour (red.withAlpha (0.25f));
            g.fillRoundedRectangle (r.expanded (h * 0.035f), th * 0.6f);
        }
        g.setColour (lit ? red : Theme::ledRedOff);
        g.fillRoundedRectangle (r, th * 0.25f);
    };
    bar ({ cx - th * 0.5f, cy - half, th, half * 2.0f }, sign > 0);
    bar ({ cx - half, cy - th * 0.5f, half * 2.0f, th }, sign != 0);
}

/** The recessed value window (as TUTKAL's ValueBox): cream digits on dark glass. */
void valueBox (juce::Graphics& g, juce::Rectangle<float> b, const juce::String& text, bool lit, float em = 17.0f)
{
    g.setColour (rgb (8, 10, 9));
    g.fillRoundedRectangle (b.expanded (2.5f), 5.0f);
    g.setGradientFill (grad (b, rgb (1, 8, 7), rgb (8, 26, 23), 90.0f));
    g.fillRoundedRectangle (b, 3.0f);
    g.setColour (rgb (0, 0, 0, 170));
    g.drawLine (b.getX() + 3.0f, b.getY() + 1.0f, b.getRight() - 3.0f, b.getY() + 1.0f, 1.6f);
    g.setColour (rgb (255, 255, 255, 34));
    g.drawLine (b.getX() + 4.0f, b.getBottom() + 3.0f, b.getRight() - 4.0f, b.getBottom() + 3.0f, 0.8f);
    silk (g, text, Theme::monoEm (em), b.getCentreX(), b.getCentreY() + 0.5f, 'm', 0.4f, lit ? Theme::lamp : Theme::label);
}

juce::Image loadPng (const void* d, int n) { return juce::ImageCache::getFromMemory (d, n); }
} // namespace

//==============================================================================
namespace layout
{
    // RIDE: the motor fader's track, +24 dB (top) .. -24 dB (bottom).
    constexpr float rideX = 154.0f, rideTop = 160.0f, rideBot = 388.0f, rideRange = 24.0f;
    constexpr float capW = 52.0f, capH = 30.0f;
    // LEVEL: IN and OUT bars, 0 .. -40 dBFS.
    constexpr float levelTop = 160.0f, levelBot = 388.0f, levelFloor = -40.0f;
    constexpr float inBarX = 362.0f, outBarX = 402.0f;
    const juce::Rectangle<float> targetBox { 334.0f, 427.0f, 96.0f, 20.0f };
    // Right: the VFD read-out, lamps, knobs.
    const juce::Rectangle<float> vfd { 499.0f, 158.0f, 218.0f, 88.0f };
    constexpr float lampY = 268.0f;
    constexpr float knobR = 34.0f, knobY = 378.0f, speedX = 554.0f, outputX = 662.0f;
    constexpr float footY = 474.0f;
    // The "?" (top right) and the SubverseLab icon (bottom right) mirror each other about the panel's middle line (owner 22 Dec 2026).
    constexpr float cornerX = 710.0f, cornerInset = 26.0f;
    constexpr float margin = 36.0f, inX = 608.0f;
}

float TabanAudioProcessorEditor::rideY (float db)
{
    using namespace layout;
    return rideTop + (rideRange - juce::jlimit (-rideRange, rideRange, db)) / (2.0f * rideRange) * (rideBot - rideTop);
}

float TabanAudioProcessorEditor::levelY (float db)
{
    using namespace layout;
    return levelTop + (0.0f - juce::jlimit (levelFloor, 0.0f, db)) / -levelFloor * (levelBot - levelTop);
}

//==============================================================================
int TabanLookAndFeel::getSliderThumbRadius (juce::Slider& s)
{
    if (auto* gs = dynamic_cast<GlideSlider*> (&s))
        return gs->kind == GlideSlider::Kind::arrow ? kArrowR : kStopR;
    return kStopR;
}

void TabanLookAndFeel::drawLinearSlider (juce::Graphics& g, int x, int, int w, int, float sliderPos, float, float,
                                         const juce::Slider::SliderStyle, juce::Slider& s)
{
    auto* gs = dynamic_cast<GlideSlider*> (&s);
    if (gs == nullptr) return;
    const bool hot = s.isMouseOverOrDragging();
    const juce::Colour col = hot ? Theme::yellowHot : Theme::yellow;
    const float y = sliderPos;

    if (gs->kind == GlideSlider::Kind::arrow)
    {
        // The TARGET arrow: a yellow flag pointing left at the OUT bar.
        const float x0 = (float) x + 4.0f;
        juce::Path p;
        p.startNewSubPath (x0, y);
        p.lineTo (x0 + 14.0f, y - 8.0f);
        p.lineTo (x0 + 34.0f, y - 8.0f);
        p.lineTo (x0 + 34.0f, y + 8.0f);
        p.lineTo (x0 + 14.0f, y + 8.0f);
        p.closeSubPath();
        g.setColour (juce::Colours::black.withAlpha (0.45f));
        g.fillPath (p, juce::AffineTransform::translation (1.0f, 2.0f));
        g.setColour (col);
        g.fillPath (p);
        g.setColour (rgb (255, 255, 255, 70));
        g.drawLine (x0 + 15.0f, y - 7.0f, x0 + 33.0f, y - 7.0f, 0.8f);
        return;
    }

    // A RIDE end stop: a yellow bar either side of the track, with a tab pointing away from the 0 dB line.
    const bool up = gs->kind == GlideSlider::Kind::stopUp;
    const float cx = (float) x + (float) w * 0.5f;
    for (float sx : { -1.0f, 1.0f })
    {
        const float a = cx + sx * 14.0f, b = cx + sx * 30.0f;
        const juce::Rectangle<float> bar (juce::jmin (a, b), y - 1.6f, 16.0f, 3.2f);
        const float tabX = sx < 0.0f ? b : b - 5.0f;
        const juce::Rectangle<float> tab (tabX, up ? y - 7.0f : y, 5.0f, 7.0f);
        g.setColour (juce::Colours::black.withAlpha (0.45f));
        g.fillRect (bar.translated (0.8f, 1.5f));
        g.fillRect (tab.translated (0.8f, 1.5f));
        g.setColour (col);
        g.fillRect (bar);
        g.fillRect (tab);
    }
}

void TabanLookAndFeel::drawRotarySlider (juce::Graphics& g, int x, int y, int w, int h, float pos,
                                         float startAngle, float endAngle, juce::Slider&)
{
    const float r = ((float) juce::jmin (w, h) - 6.0f) * 0.5f;
    const float cx = (float) x + (float) w * 0.5f, cy = (float) y + (float) h * 0.5f;
    const float ang = (startAngle + pos * (endAngle - startAngle)) * 180.0f / kPi;

    const juce::Rectangle<float> body (cx - r, cy - r, 2 * r, 2 * r);
    softShadow (g, body, r * 0.10f, 0.55f, { r * 0.06f, r * 0.13f }, 0.0f, true);
    g.setGradientFill (grad (body, rgb (43, 48, 46), rgb (11, 13, 12), 90.0f));
    g.fillEllipse (body);
    for (int i = 0; i < 60; ++i)
    {
        const float a = 360.0f * (float) i / 60.0f;
        const float light = 0.5f + 0.5f * std::cos (a * kPi / 180.0f + 0.8f);
        g.setColour (juce::Colours::white.withAlpha (0.05f + 0.15f * light));
        g.drawLine ({ polar (cx, cy, r * 0.86f, a), polar (cx, cy, r * 0.985f, a) }, 0.7f);
    }

    const float cr = r * 0.74f;
    const juce::Rectangle<float> cap (cx - cr, cy - cr, 2 * cr, 2 * cr);
    g.setGradientFill (grad (cap, rgb (222, 223, 218), rgb (110, 116, 113), 45.0f));
    g.fillEllipse (cap);
    int ring = 0;
    for (float rr = cr * 0.15f; rr < cr; rr += juce::jmax (1.0f, cr / 18.0f), ++ring)
    {
        g.setColour ((ring & 1) ? rgb (255, 255, 255, 22) : rgb (0, 0, 0, 14));
        g.drawEllipse (cx - rr, cy - rr, rr * 2.0f, rr * 2.0f, 0.45f);
    }
    juce::Path sheen;
    sheen.addPieSegment (cap, 234.0f * kPi / 180.0f, 291.0f * kPi / 180.0f, 0.0f);
    sheen.addPieSegment (cap, 54.0f * kPi / 180.0f, 111.0f * kPi / 180.0f, 0.0f);
    g.setColour (rgb (255, 255, 255, 45));
    g.fillPath (sheen);
    g.setColour (rgb (0, 0, 0, 80));
    g.drawEllipse (cap, 0.8f);

    const juce::Line<float> index (polar (cx, cy, cr * 0.28f, ang), polar (cx, cy, r * 0.97f, ang));
    g.setColour (rgb (0, 0, 0, 128));
    g.drawLine (index, juce::jmax (2.0f, r * 0.12f));
    g.setColour (Theme::yellow);
    g.drawLine (index, juce::jmax (1.2f, r * 0.08f));
}

//==============================================================================
bool GlideSlider::hitTest (int x, int y)
{
    if (kind == Kind::knob) return juce::Slider::hitTest (x, y);
    const float at = getPositionOfValue (primed ? shown : getValue()), fy = (float) y;
    if (kind == Kind::arrow) return std::abs (fy - at) <= 10.0f;
    // Each stop answers mostly on its own side of the line, so LIFT and CUT can both be taken when they meet at 0.
    return kind == Kind::stopUp ? (fy >= at - 8.0f && fy <= at + 2.0f) : (fy >= at - 2.0f && fy <= at + 8.0f);
}

bool GlideSlider::tick()
{
    const double v = getValue();
    if (! primed || isMouseButtonDown()) { shown = v; primed = true; return false; }
    const double pv = valueToProportionOfLength (v), ps = valueToProportionOfLength (shown), d = pv - ps;
    if (std::abs (d) <= 0.002) { if (shown < v || shown > v) { shown = v; repaint(); } return false; }
    const double step = std::max (std::abs (d) * 0.3, 0.002);
    shown = proportionOfLengthToValue (juce::jlimit (0.0, 1.0, ps + (d > 0.0 ? step : -step)));
    repaint();
    return true;
}

void GlideSlider::paint (juce::Graphics& g)
{
    auto& lf = getLookAndFeel();
    const auto b = lf.getSliderLayout (*this).sliderBounds;
    const double v = primed ? shown : getValue();
    if (isRotary())
    {
        const auto rp = getRotaryParameters();
        lf.drawRotarySlider (g, b.getX(), b.getY(), b.getWidth(), b.getHeight(), (float) valueToProportionOfLength (v),
                             rp.startAngleRadians, rp.endAngleRadians, *this);
    }
    else
    {
        const float pos = getPositionOfValue (v);
        lf.drawLinearSlider (g, b.getX(), b.getY(), b.getWidth(), b.getHeight(), pos, pos, pos, getSliderStyle(), *this);
    }
}

//==============================================================================
void BatToggle::paintButton (juce::Graphics& g, bool, bool)
{
    const float cx = (float) getWidth() * 0.5f, cy = (float) getHeight() * 0.5f;
    const bool on = getToggleState();
    const juce::Rectangle<float> nut (cx - 10.0f, cy - 10.0f, 20.0f, 20.0f);
    softShadow (g, nut, 2.0f, 0.55f, { 1.5f, 3.0f }, 0.0f, true);
    g.setGradientFill (grad (nut, rgb (232, 233, 229), rgb (96, 100, 98), 45.0f));
    g.fillEllipse (nut);
    g.setColour (rgb (40, 43, 42));
    g.fillEllipse (cx - 6.0f, cy - 6.0f, 12.0f, 12.0f);

    const float dir = on ? -1.0f : 1.0f, tipy = cy + dir * 22.0f;
    juce::Path lever;
    lever.addQuadrilateral (cx - 2.8f, cy, cx + 2.8f, cy, cx + 1.8f, tipy, cx - 1.8f, tipy);
    g.setColour (rgb (0, 0, 0, 70));
    g.fillPath (lever, juce::AffineTransform::translation (2.0f, 2.0f));
    g.setColour (rgb (210, 212, 208));
    g.fillPath (lever);
    const juce::Rectangle<float> ball (cx - 4.5f, tipy - 4.5f, 9.0f, 9.0f);
    softShadow (g, ball, 1.2f, 0.5f, { 1.5f, 2.5f }, 0.0f, true);
    g.setGradientFill (grad (ball, rgb (250, 250, 247), rgb (120, 124, 121), 45.0f));
    g.fillEllipse (ball);
}

void HelpKey::paintButton (juce::Graphics& g, bool over, bool)
{
    const auto b = getLocalBounds().toFloat().reduced (1.0f);
    // An outlined ring, as ALEV (the silver dome read as a screw).
    const auto c = Theme::ink.withAlpha (over ? 1.0f : 0.7f);
    g.setColour (c);
    g.drawEllipse (b, 1.1f);
    silk (g, "?", Theme::legendEm (10.5f), b.getCentreX(), b.getCentreY() + 0.5f, 'm', 0.0f, c);
}

void HelpOverlay::paint (juce::Graphics& g)
{
    g.fillAll (juce::Colours::black.withAlpha (0.38f));
    for (const auto& n : notes)
    {
        const auto c = n.box.getConstrainedPoint (n.anchor);
        g.setColour (Theme::yellow);
        g.drawLine ({ c, n.anchor }, 1.2f);
        g.fillEllipse (n.anchor.x - 3.0f, n.anchor.y - 3.0f, 6.0f, 6.0f);
        softShadow (g, n.box, 3.0f, 0.6f, { 1.5f, 3.0f }, 5.0f, false);
        g.setColour (rgb (8, 26, 23));
        g.fillRoundedRectangle (n.box, 5.0f);
        g.setColour (Theme::yellow);
        g.drawRoundedRectangle (n.box, 5.0f, 1.2f);
        g.setColour (Theme::ink);
        g.setFont (Theme::fineEm (8.6f));
        g.drawFittedText (n.text, n.box.reduced (9.0f, 6.0f).toNearestInt(), juce::Justification::centredLeft, 4, 1.0f);
    }
    const juce::Rectangle<float> band ((float) getWidth() * 0.5f - 190.0f, (float) getHeight() - 40.0f, 380.0f, 28.0f);
    g.setColour (rgb (8, 26, 23));
    g.fillRoundedRectangle (band, 5.0f);
    silk (g, "CLICK ANYWHERE OR PRESS ESC TO CLOSE", Theme::legendEm (7.5f), band.getCentreX(), band.getCentreY(), 'm', 1.6f, Theme::ink);
}

//==============================================================================
void TabanAudioProcessorEditor::setUpControl (Control& c, const juce::String& id, GlideSlider::Kind kind)
{
    c.id = id;
    auto& s = c.slider;
    s.kind = kind;
    if (kind == GlideSlider::Kind::knob)
    {
        s.setSliderStyle (juce::Slider::RotaryVerticalDrag);
        s.setRotaryParameters (juce::degreesToRadians (-135.0f), juce::degreesToRadians (135.0f), true);
    }
    else
    {
        s.setSliderStyle (juce::Slider::LinearVertical);
        s.setSliderSnapsToMousePosition (false);
        s.setMouseDragSensitivity (300);
        s.setMouseCursor (juce::MouseCursor::UpDownResizeCursor);
    }
    s.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
    addAndMakeVisible (s);
    c.attach = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (proc.apvts, id, s);
    auto* param = proc.apvts.getParameter (id);
    // UI signature 2: double-click returns to the default (TABAN loads no presets, so the factory default).
    s.setDoubleClickReturnValue (true, param->convertFrom0to1 (param->getDefaultValue()));

    // Type-in: a click on the value window (for a stop, its yellow "LIFT 12.0" label) edits it; the parameter reads the text.
    auto& t = c.typeIn;
    t.setEditable (true, false, true);
    t.setJustificationType (juce::Justification::centred);
    for (auto col : { juce::Label::textColourId, juce::Label::backgroundColourId, juce::Label::outlineColourId })
        t.setColour (col, juce::Colours::transparentBlack);
    t.setColour (juce::Label::textWhenEditingColourId, Theme::lamp);
    t.setColour (juce::Label::backgroundWhenEditingColourId, rgb (4, 16, 14));
    t.setColour (juce::Label::outlineWhenEditingColourId, Theme::yellow);
    t.setMouseCursor (juce::MouseCursor::IBeamCursor);
    t.onEditorShow = [this, &t, param]
    {
        if (auto* ed = t.getCurrentTextEditor())
        {
            ed->setFont (Theme::monoEm (11.5f));
            ed->setJustification (juce::Justification::centred);
            ed->setText (param->getCurrentValueAsText(), false);
            ed->selectAll();
        }
        repaint();
    };
    t.onTextChange = [this, &t, param]
    {
        const auto text = t.getText();
        t.setText ({}, juce::dontSendNotification);
        if (text.trim().isEmpty()) return;
        param->beginChangeGesture();
        param->setValueNotifyingHost (param->getValueForText (text));
        param->endChangeGesture();
        repaint();
    };
    t.onEditorHide = [this] { repaint(); };
    addAndMakeVisible (t);
}

TabanAudioProcessorEditor::TabanAudioProcessorEditor (TabanAudioProcessor& p)
    : AudioProcessorEditor (&p), proc (p)
{
    setLookAndFeel (&lookAndFeel);

    setUpControl (target, "target", GlideSlider::Kind::arrow);
    setUpControl (lift, "lift", GlideSlider::Kind::stopUp);
    setUpControl (cut, "cut", GlideSlider::Kind::stopDown);
    setUpControl (speed, "speed", GlideSlider::Kind::knob);
    setUpControl (output, "output", GlideSlider::Kind::knob);

    // The moving fader cap lies over the stops and takes no clicks.
    rideLayer.draw = [this] (juce::Graphics& g) { paintRideCap (g); };
    addAndMakeVisible (rideLayer);

    addAndMakeVisible (inToggle);
    inAttach = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (proc.apvts, "in", inToggle);

    addAndMakeVisible (helpKey);
    helpKey.onClick = [this] { showHelp (! helpOverlay.isVisible()); };
    helpOverlay.onClose = [this] { showHelp (false); };
    addChildComponent (helpOverlay);

    plate = brushedPlate (kW, kH, Theme::panel, Theme::panelDeep, 83);
    mark  = loadPng (BinaryData::mark_cream_png, BinaryData::mark_cream_pngSize);

    addAndMakeVisible (markLink);
    markLink.toBack();

    // SvlConnect: the panel's embedded face and brand colours; the line shows itself only when there is something to say.
    svl::connect::NoticeLine::Style ns;
    ns.font = Theme::legendEm (7.5f);
    ns.text = Theme::ink;
    ns.action = Theme::yellow;
    ns.back = rgb (8, 26, 23);
    ns.edge = Theme::yellow.withAlpha (0.4f);
    notice.setStyle (ns);
    addChildComponent (notice);

    setWantsKeyboardFocus (true);
    setSize (kW, kH);
    startTimerHz (30);
}

TabanAudioProcessorEditor::~TabanAudioProcessorEditor()
{
    stopTimer();
    setLookAndFeel (nullptr);
}

bool TabanAudioProcessorEditor::keyPressed (const juce::KeyPress& key)
{
    if (key == juce::KeyPress::escapeKey && helpOverlay.isVisible()) { showHelp (false); return true; }
    return svl::handleUndoKey (proc.undo, key);
}

void TabanAudioProcessorEditor::showHelp (bool on)
{
    using namespace layout;
    if (on)
    {
        helpOverlay.notes = {
            { { 36.0f, 392.0f, 250.0f, 56.0f }, { rideX, rideY (0.0f) },
              "RIDE: the fader moves by itself to the gain TABAN applies now. The yellow stops are LIFT (up) and CUT (down): drag them; 0 turns that side off." },
            { { 272.0f, 84.0f, 220.0f, 56.0f }, { outBarX + 24.0f, levelY ((float) target.slider.getValue()) },
              "TARGET: drag the yellow arrow. The level to hold, measured short-term with the bass left out; the OUT bar settles at it." },
            { { 495.0f, 262.0f, 226.0f, 44.0f }, { vfd.getCentreX(), vfd.getBottom() },
              "GAIN: what the ride does now. HOLD lights in a pause: the gain is kept, nothing is dragged up." },
            { { 495.0f, 316.0f, 226.0f, 40.0f }, { speedX, knobY },
              "SPEED: how fast it lifts; it pulls down twice as fast. OUTPUT: trim after the ride." },
        };
        helpOverlay.setBounds (getLocalBounds());
        helpOverlay.setVisible (true);
        helpOverlay.toFront (false);
    }
    else
        helpOverlay.setVisible (false);
    repaint();
}

GlideSlider* TabanAudioProcessorEditor::sliderFor (const juce::String& id)
{
    for (auto* c : { &target, &lift, &cut, &speed, &output })
        if (c->id == id) return &c->slider;
    return nullptr;
}

juce::String TabanAudioProcessorEditor::valueText (const Control& c) const
{
    return proc.apvts.getParameter (c.id)->getCurrentValueAsText();
}

juce::String TabanAudioProcessorEditor::hoverName() const
{
    using namespace layout;
    if (forcedHover.isNotEmpty()) return forcedHover;
    if (helpOverlay.isVisible() || ! isMouseOver (true)) return {};
    const auto pos = getMouseXYRelative();
    auto* c = const_cast<TabanAudioProcessorEditor*> (this)->getComponentAt (pos);
    for (auto* k : { &target, &lift, &cut, &speed, &output })
        if (c == &k->slider || c == &k->typeIn) return k->id;
    if (c == &inToggle) return "in";
    if (c == &helpKey) return "help";
    if (c == &markLink) return "mark";
    const auto p = pos.toFloat();
    if (vfd.expanded (6.0f).contains (p)) return "gain";
    if (juce::Rectangle<float> (rideX - capW * 0.5f, rideTop - 8.0f, capW, rideBot - rideTop + 16.0f).contains (p)) return "gain";
    return {};
}

juce::String TabanAudioProcessorEditor::hoverText (const juce::String& name) const
{
    const auto n = name.isNotEmpty() ? name : hoverName();
    const juce::String d (" " + kDot + " ");
    auto v = [this] (const char* id) { return proc.apvts.getParameter (id)->getCurrentValueAsText(); };
    if (n == "target") return "TARGET " + v ("target") + d + "the level the ride holds (short-term, bass left out); drag the arrow";
    if (n == "lift")   return "LIFT " + v ("lift") + d + "the most a quiet passage is raised; drag the stop, 0 = never lifts";
    if (n == "cut")    return "CUT " + v ("cut") + d + "the most a loud passage is lowered; drag the stop, 0 = never cuts";
    if (n == "speed")  return "SPEED " + v ("speed") + d + "how fast it lifts; it pulls down twice as fast";
    if (n == "output") return "OUTPUT " + v ("output") + d + "trim after the ride";
    if (n == "in")     return juce::String ("IN ") + (inToggle.getToggleState() ? "ON" : "OFF") + d + "off passes the signal through untouched";
    if (n == "gain")
    {
        const auto g = juce::String (std::abs (shownGain), 1);
        return "GAIN " + (shownGain < -0.05f ? kMinus + g : shownGain > 0.05f ? "+" + g : g) + " dB" + d
             + (shownHold ? "a pause: the gain is held" : "what the ride is doing now; the fader shows it");
    }
    if (n == "help")   return "HELP" + d + "short notes over the panel; click or Esc closes them";
    if (n == "mark")   return "SUBVERSELAB" + d + "opens the TABAN manual in your browser";
    return {};
}

void TabanAudioProcessorEditor::advance (float dt)
{
    const float fall = kFallDbPerS * dt;
    const bool on = proc.apvts.getRawParameterValue ("in")->load() > 0.5f;
    const float in = proc.getInputDb(), out = proc.getOutputDb(), gain = on ? proc.getGainDb() : 0.0f;
    shownIn  = in  >= shownIn  ? in  : juce::jmax (in,  shownIn  - fall);
    shownOut = out >= shownOut ? out : juce::jmax (out, shownOut - fall);
    // The motor: ~80 ms to follow the gain, so the fader moves as the ride does, not with every sample.
    const float k = dt <= 0.0f ? 1.0f : juce::jmin (1.0f, dt / 0.08f);
    const float before = shownGain;
    shownGain += (gain - shownGain) * k;
    if (std::abs (shownGain - gain) < 0.01f) shownGain = gain;
    rideMove = shownGain - before;
    shownHold = on && proc.isHolding();
    for (auto* c : { &target, &lift, &cut, &speed, &output })
        c->slider.tick();
    placeStopLabels();
}

void TabanAudioProcessorEditor::timerCallback()
{
    advance (1.0f / 30.0f);
    repaint();
}

juce::Rectangle<float> TabanAudioProcessorEditor::markArea() const
{
    return svl::markRect (mark, layout::cornerX + 14.0f, kH - layout::cornerInset, 20.0f);
}

/** The yellow "LIFT 12.0" / "CUT 12.0" labels ride with their stops; their type-in boxes follow them. */
void TabanAudioProcessorEditor::placeStopLabels()
{
    using namespace layout;
    lift.box = { rideX + 44.0f, rideY ((float) lift.slider.shownValue()) - 9.0f, 82.0f, 18.0f };
    cut.box  = { rideX + 44.0f, rideY (-(float) cut.slider.shownValue()) - 9.0f, 82.0f, 18.0f };
    // At 0 / 0 the two labels would sit on one line: CUT moves under LIFT.
    if (cut.box.getY() < lift.box.getBottom() + 2.0f) cut.box.setY (lift.box.getBottom() + 2.0f);
    lift.typeIn.setBounds (lift.box.toNearestInt());
    cut.typeIn.setBounds (cut.box.toNearestInt());
}

void TabanAudioProcessorEditor::resized()
{
    using namespace layout;
    markLink.setBounds (markArea().toNearestInt());
    const int sr = TabanLookAndFeel::kStopR, ar = TabanLookAndFeel::kArrowR;
    lift.slider.setBounds (juce::Rectangle<float> (rideX - 36.0f, rideY (rideRange) - (float) sr, 72.0f, rideY (0.0f) - rideY (rideRange) + 2.0f * (float) sr).toNearestInt());
    cut.slider.setBounds (juce::Rectangle<float> (rideX - 36.0f, rideY (0.0f) - (float) sr, 72.0f, rideY (-rideRange) - rideY (0.0f) + 2.0f * (float) sr).toNearestInt());
    target.slider.setBounds (juce::Rectangle<float> (outBarX + 6.0f, levelTop - (float) ar, 44.0f, levelBot - levelTop + 2.0f * (float) ar).toNearestInt());
    target.box = targetBox;
    target.typeIn.setBounds (target.box.toNearestInt());
    rideLayer.setBounds (juce::Rectangle<float> (rideX - capW, rideTop - capH, capW * 2.0f, rideBot - rideTop + capH * 2.0f).toNearestInt());
    for (const auto& [c, x] : { std::pair<Control*, float> { &speed, speedX }, { &output, outputX } })
    {
        c->slider.setBounds (juce::Rectangle<float> (x - knobR - 4.0f, knobY - knobR - 4.0f, knobR * 2.0f + 8.0f, knobR * 2.0f + 8.0f).toNearestInt());
        c->box = { x - 48.0f, targetBox.getY(), 96.0f, targetBox.getHeight() };   // one line with the TARGET box
        c->typeIn.setBounds (c->box.toNearestInt());
    }
    placeStopLabels();
    inToggle.setBounds ((int) inX - 16, 32, 32, 60);   // on the right column's centre line
    helpKey.setBounds ((int) cornerX - 10, (int) cornerInset - 10, 20, 20);
    notice.setBounds (160, 481, 440, 16);   // SvlConnect line: bottom centre, under the foot text, clear of the icon
    if (helpOverlay.isVisible()) helpOverlay.setBounds (getLocalBounds());
}

/** The motor fader cap at the gain TABAN applies now, with a faint trail while it travels. */
void TabanAudioProcessorEditor::paintRideCap (juce::Graphics& g)
{
    using namespace layout;
    const auto o = rideLayer.getPosition().toFloat();
    g.addTransform (juce::AffineTransform::translation (-o.x, -o.y));
    const float cy = rideY (shownGain);
    const juce::Rectangle<float> cap (rideX - capW * 0.5f, cy - capH * 0.5f, capW, capH);
    if (std::abs (rideMove) > 0.03f)
    {
        // where it came from: two fading lines behind the cap
        const float dir = rideMove > 0.0f ? 1.0f : -1.0f;   // gain up = cap moving up, trail below
        for (int k = 1; k <= 2; ++k)
        {
            const float yy = (dir > 0.0f ? cap.getBottom() : cap.getY()) + dir * (float) k * 6.0f;
            g.setColour (Theme::ink.withAlpha (k == 1 ? 0.18f : 0.10f));
            g.drawLine (cap.getX() + 6.0f, yy, cap.getRight() - 6.0f, yy, 1.0f);
        }
    }
    softShadow (g, cap, 3.0f, 0.65f, { 1.5f, 4.0f }, 3.0f, false);
    g.setGradientFill (grad (cap, rgb (236, 238, 234), rgb (128, 133, 130), 90.0f));
    g.fillRoundedRectangle (cap, 3.0f);
    g.setColour (rgb (255, 255, 255, 140));
    g.drawLine (cap.getX() + 2.0f, cap.getY() + 1.0f, cap.getRight() - 2.0f, cap.getY() + 1.0f, 0.9f);
    for (int i = 0; i < 4; ++i)
        for (float yy : { cap.getY() + 4.0f + (float) i * 2.4f, cap.getBottom() - 5.0f - (float) i * 2.4f })
        {
            g.setColour (rgb (90, 94, 92, 170));
            g.drawLine (cap.getX() + 4.0f, yy, cap.getRight() - 4.0f, yy, 0.7f);
            g.setColour (rgb (255, 255, 255, 60));
            g.drawLine (cap.getX() + 4.0f, yy + 0.8f, cap.getRight() - 4.0f, yy + 0.8f, 0.5f);
        }
    g.setColour (juce::Colours::black);
    g.fillRect (cap.getX() + 2.0f, cy - 1.6f, capW - 4.0f, 3.2f);
    g.setColour (Theme::yellow);
    g.fillRect (cap.getX() + 2.0f, cy - 0.7f, capW - 4.0f, 1.4f);
}

void TabanAudioProcessorEditor::paint (juce::Graphics& g)
{
    using namespace layout;
    g.drawImage (plate, getLocalBounds().toFloat());

    // Screws in the four corners, equally far from both edges (owner 22 Dec 2026).
    for (float x : { 16.0f, kW - 16.0f })
        for (float y : { 16.0f, kH - 16.0f })
            screw (g, x, y, 6.0f);

    // Name and subtitle (no model line: owner 21 Nov 2026).
    drawProductName (g, "TABAN", margin - 2.0f, 28.0f, 30.0f, Theme::ink);
    silk (g, "TWO-WAY LIMITER", Theme::legendEm (9.5f), margin, 80.0f, 'l', 3.0f, Theme::ink);

    // IN legends.
    {
        const auto t = inToggle.getBounds().toFloat();
        silk (g, "ON",  Theme::legendEm (7.5f), inX + 18.0f, 40.0f, 'l', 1.0f, Theme::ink);
        silk (g, "OFF", Theme::legendEm (7.5f), inX + 18.0f, 84.0f, 'l', 1.0f, Theme::ink);
        silk (g, "IN", Theme::legendEm (10.0f), t.getCentreX(), 98.0f, 'm', 3.0f, Theme::ink);
    }
    groove (g, 112.0f, margin, kW - margin);

    // ---------------- RIDE ----------------
    bracket (g, margin, 272.0f, 134.0f, "RIDE");
    {
        const float liftDb = (float) lift.slider.shownValue(), cutDb = (float) cut.slider.shownValue();
        // the window the ride may use, faintly lit between the stops
        g.setColour (Theme::yellow.withAlpha (0.10f));
        g.fillRoundedRectangle (juce::Rectangle<float> (rideX - 22.0f, rideY (liftDb), 44.0f, rideY (-cutDb) - rideY (liftDb)), 4.0f);
        for (int db = -24; db <= 24; db += 3)
        {
            const float y = rideY ((float) db);
            const bool major = db % 12 == 0;
            const float len = major ? 9.0f : 5.0f;
            g.setColour (major ? Theme::ink : Theme::muted);
            g.drawLine (rideX - 34.0f - len, y, rideX - 34.0f, y, 1.0f);
            g.drawLine (rideX + 34.0f, y, rideX + 34.0f + len, y, 1.0f);
            if (major)
            {
                const juce::String s = db == 0 ? juce::String ("0") : db > 0 ? "+" + juce::String (db) : kMinus + juce::String (-db);
                silk (g, s, Theme::legendEm (8.5f), rideX - 48.0f, y, 'r', 0.5f, Theme::ink);
            }
        }
        silk (g, "LIFT", Theme::legendEm (7.0f), rideX - 48.0f, rideTop - 14.0f, 'r', 1.0f, Theme::muted);
        silk (g, "CUT",  Theme::legendEm (7.0f), rideX - 48.0f, rideBot + 14.0f, 'r', 1.0f, Theme::muted);
        const juce::Rectangle<float> slot (rideX - 5.0f, rideTop - 6.0f, 10.0f, rideBot - rideTop + 12.0f);
        g.setColour (rgb (6, 9, 8));
        g.fillRoundedRectangle (slot, 4.0f);
        g.setColour (rgb (0, 0, 0, 200));
        g.drawRoundedRectangle (slot, 4.0f, 1.0f);

        // The stops' values, beside them in yellow (click to type).
        auto stopLabel = [&] (Control& c, const char* name)
        {
            const bool hot = c.slider.isMouseOverOrDragging() || c.typeIn.isBeingEdited() || forcedHover == c.id;
            if (c.typeIn.isBeingEdited()) return;
            silk (g, juce::String (name) + " " + juce::String (c.slider.shownValue(), 1), Theme::legendEm (8.5f),
                  c.box.getX() + 4.0f, c.box.getCentreY(), 'l', 1.0f, hot ? Theme::yellowHot : Theme::yellow);
        };
        stopLabel (lift, "LIFT");
        stopLabel (cut, "CUT");
        silk (g, "MOVES BY ITSELF  " + kDot + "  DRAG THE YELLOW STOPS", Theme::fineEm (7.0f), rideX, rideBot + 34.0f, 'm', 1.2f, Theme::muted);
    }

    // ---------------- LEVEL ----------------
    bracket (g, 304.0f, 460.0f, 134.0f, "LEVEL");
    {
        for (int db = 0; db >= -40; db -= 5)
        {
            const float y = levelY ((float) db);
            const bool major = db % 10 == 0;
            g.setColour (major ? Theme::ink : Theme::muted);
            g.drawLine (inBarX - 10.0f - (major ? 5.0f : 3.0f), y, inBarX - 10.0f, y, 1.0f);
            if (major)
                silk (g, db == 0 ? juce::String ("0") : kMinus + juce::String (-db), Theme::legendEm (8.0f), inBarX - 20.0f, y, 'r', 0.5f, Theme::ink);
        }
        // An LED ladder behind smoked glass, one segment per dB: unlit segments stay visible, the top one fades in with the
        // fraction of its dB, the lit ones are brighter in the middle and towards the top, with a soft spill on the slot.
        auto bar = [&] (float x, float db, juce::Colour c, const char* label)
        {
            const juce::Rectangle<float> slot (x - 6.5f, levelTop - 4.0f, 13.0f, levelBot - levelTop + 8.0f);
            g.setGradientFill (grad (slot, rgb (2, 4, 4), rgb (11, 15, 14), 90.0f));
            g.fillRoundedRectangle (slot, 2.5f);
            const float pitch = (levelBot - levelTop) / -levelFloor, segH = pitch - 1.5f;
            const float lit = juce::jlimit (0.0f, -levelFloor, db - levelFloor);
            if (lit > 0.05f)
            {
                const float y = levelBot - lit * pitch;
                g.setColour (c.withAlpha (0.10f));
                g.fillRoundedRectangle (juce::Rectangle<float> (x - 6.0f, y - 2.0f, 12.0f, levelBot - y + 3.0f), 2.5f);
            }
            for (int k = 0; k < (int) -levelFloor; ++k)
            {
                const juce::Rectangle<float> seg (x - 4.0f, levelBot - (float) (k + 1) * pitch + 0.75f, 8.0f, segH);
                g.setColour (c.withMultipliedBrightness (0.20f).withAlpha (0.75f));
                g.fillRect (seg);
                const float on = juce::jlimit (0.0f, 1.0f, lit - (float) k);
                if (on <= 0.0f) continue;
                const float power = 0.66f + 0.34f * (lit > 0.0f ? (float) k / lit : 0.0f);   // dimmer at the foot, full at the top
                const auto core = c.withMultipliedBrightness (power).interpolatedWith (juce::Colours::white, 0.16f * power).withMultipliedAlpha (on);
                const auto edge = c.withMultipliedBrightness (0.60f * power).withMultipliedAlpha (on);
                juce::ColourGradient cg (edge, seg.getX(), 0.0f, edge, seg.getRight(), 0.0f, false);
                cg.addColour (0.5, core);
                g.setGradientFill (cg);
                g.fillRect (seg);
            }
            g.setColour (rgb (0, 0, 0, 190));      // the slot's lip: shadow above, light below
            g.drawRoundedRectangle (slot, 2.5f, 1.0f);
            g.setColour (rgb (255, 255, 255, 26));
            g.drawLine (slot.getX() + 2.0f, slot.getBottom() + 1.0f, slot.getRight() - 2.0f, slot.getBottom() + 1.0f, 0.8f);
            g.setColour (rgb (255, 255, 255, 12));   // glass
            g.fillRect (juce::Rectangle<float> (slot.getX() + 1.5f, slot.getY() + 2.0f, 3.0f, slot.getHeight() - 4.0f));
            silk (g, label, Theme::legendEm (7.5f), x, levelBot + 13.0f, 'm', 1.0f, Theme::ink);
        };
        bar (inBarX, shownIn, rgb (150, 186, 176), "IN");
        bar (outBarX, shownOut, rgb (236, 52, 34), "OUT");
        // the TARGET line across both bars, from the arrow
        const float ty = levelY ((float) target.slider.shownValue());
        g.setColour (Theme::yellow);
        g.drawLine (inBarX - 6.0f, ty, outBarX + 8.0f, ty, 1.0f);
        silk (g, "TARGET", Theme::legendEm (9.0f), 382.0f, levelBot + 30.0f, 'm', 2.4f, Theme::ink);
        valueBox (g, target.box, valueText (target), target.slider.isMouseButtonDown() || target.typeIn.isBeingEdited(), 11.0f);
    }

    // ---------------- GAIN, SPEED, OUTPUT ----------------
    bracket (g, 492.0f, kW - margin, 134.0f, "GAIN");
    {
        softShadow (g, vfd, 2.5f, 0.6f, { 1.5f, 2.5f }, 6.0f, false);
        g.setColour (rgb (8, 10, 9));
        g.fillRoundedRectangle (vfd.expanded (3.0f), 6.0f);
        g.setColour (Theme::redWindow);
        g.fillRoundedRectangle (vfd, 4.0f);

        const bool on = inToggle.getToggleState();
        const float v = juce::jlimit (-99.9f, 99.9f, shownGain);
        const juce::String state = ! on ? juce::String ("IN OFF  " + kDot + "  BYPASSED")
                                 : shownHold ? juce::String ("HOLDING")
                                 : v < -0.05f ? juce::String (juce::CharPointer_UTF8 ("\xe2\x96\xbc  RIDING DOWN"))
                                 : v > 0.05f ? juce::String (juce::CharPointer_UTF8 ("\xe2\x96\xb2  RIDING UP"))
                                 : juce::String ("ON TARGET");
        const auto lit = on ? Theme::ledRed : Theme::ledRed.withAlpha (0.5f);
        // Red 7-segment figures, the unlit segments showing dark behind them (as TABAN 1.x; owner 22 Dec 2026).
        const int tenths = juce::jlimit (0, 999, juce::roundToInt (std::abs (v) * 10.0f));
        const float dh = 46.0f, dy = vfd.getY() + 11.0f, step = dh * 0.75f, dx = vfd.getCentreX() - 53.0f;
        segmentSign (g, dx - 18.0f, dy + dh * 0.5f, dh, tenths == 0 ? 0 : v < 0.0f ? -1 : 1, lit);
        const char digits[3] { tenths >= 100 ? (char) ('0' + tenths / 100) : ' ', (char) ('0' + (tenths / 10) % 10), (char) ('0' + tenths % 10) };
        for (int d = 0; d < 3; ++d)
            sevenSegment (g, dx + (float) d * step, dy, dh, digits[d], lit);
        g.setColour (lit);
        g.fillEllipse (dx + 2.0f * step - 9.5f, dy + dh - 5.5f, 5.5f, 5.5f);
        silk (g, "dB", Theme::legendEm (11.0f), dx + 3.0f * step + 1.0f, dy + dh - 5.0f, 'l', 1.0f, lit);
        silk (g, state, Theme::monoEm (9.5f), vfd.getCentreX(), vfd.getY() + 74.0f, 'm', 0.6f, lit);

        const bool lifting = on && shownGain > 0.05f, cutting = on && shownGain < -0.05f;
        const std::tuple<const char*, bool, juce::Colour, juce::Colour> lamps[] {
            { "LIFT", lifting, Theme::yellow, rgb (45, 40, 20) },
            { "CUT", cutting, Theme::ledRed, rgb (60, 18, 14) },
            { "HOLD", shownHold, Theme::teal, rgb (14, 40, 36) } };
        float lx = 517.0f;
        for (const auto& [label, lampOn, col, off] : lamps)
        {
            drawLamp (g, lx, lampY, 3.5f, lampOn, col, off);
            silk (g, label, Theme::legendEm (7.5f), lx + 10.0f, lampY, 'l', 1.4f, lampOn ? Theme::ink : Theme::muted);
            lx += 73.0f;
        }

        struct K { Control* c; const char* label; juce::String lo, hi; };
        const K ks[] { { &speed, "SPEED", "20", "2s" }, { &output, "OUTPUT", kMinus + "12", "+12" } };
        for (const auto& k : ks)
        {
            const auto b = k.c->slider.getBounds().toFloat();
            const float cx = b.getCentreX(), cy = b.getCentreY();
            silk (g, k.label, Theme::legendEm (9.5f), cx, cy - knobR - 16.0f, 'm', 2.4f, Theme::ink);
            for (int i = 0; i <= 4; ++i)
            {
                const float a = -135.0f + 67.5f * (float) i;
                g.setColour (Theme::ink.withAlpha (i % 2 == 0 ? 0.9f : 0.5f));
                g.drawLine ({ polar (cx, cy, knobR * 1.10f, a), polar (cx, cy, knobR * (i % 2 == 0 ? 1.30f : 1.20f), a) }, 1.0f);
            }
            const auto pl = polar (cx, cy, knobR * 1.62f, -135.0f), pr = polar (cx, cy, knobR * 1.62f, 135.0f);
            silk (g, k.lo, Theme::legendEm (7.5f), pl.x, pl.y, 'm', 0.0f, Theme::ink);
            silk (g, k.hi, Theme::legendEm (7.5f), pr.x, pr.y, 'm', 0.0f, Theme::ink);
            valueBox (g, k.c->box, valueText (*k.c), k.c->slider.isMouseButtonDown() || k.c->typeIn.isBeingEdited(), 11.0f);
        }
    }

    // Foot: the hover summary (UI signature 5), else the latency note; the SubverseLab icon right.
    groove (g, 456.0f, margin, kW - margin);
    const auto hover = hoverText();
    if (hover.isNotEmpty())
    {
        float em = 8.5f;
        while (em > 6.5f && textWidth (hover, Theme::fineEm (em), 0.6f) > kW - 72.0f - 110.0f) em -= 0.25f;
        silk (g, hover, Theme::fineEm (em), margin, footY, 'l', 0.6f, Theme::ink);
    }
    else
        silk (g, "LATENCY 0 SAMPLES  " + kDot + "  ALL SAMPLE RATES", Theme::fineEm (7.0f), margin, footY, 'l', 1.5f, Theme::muted);
    // Icon only (owner 14 Nov 2026: no wordmark), right-aligned; markLink lies over it.
    if (! mark.isNull())
    {
        g.setOpacity (1.0f);
        g.drawImage (mark, markArea(), juce::RectanglePlacement::stretchToFit);
    }
}
