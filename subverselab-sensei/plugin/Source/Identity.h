// SENSEI identity B, "THE CIRCLE" (SPEC D45): the ensō mark, the brush ring round GENERATE, the ink wash behind the lamps and the dry-brush rules.
// Geometry is a port of design/tools/build_identity.py (enso_path, brush_rule, mark_inner / disc_inner for 'b'); drawing only, no state.
#pragma once
#include <JuceHeader.h>
#include <cmath>

namespace sensei_identity
{
inline const juce::Colour kGold (0xffC5A059);

/** A brush-stroked ring, thick at the start and thin at the open end (build_identity.py enso_path). Angles in degrees as the SVG (0 = 3 o'clock, clockwise on screen). */
inline juce::Path ensoPath (float cx, float cy, float r, float wmax, float a0 = 15.0f, float a1 = 330.0f, float seed = 1.0f, int n = 140, float rough = 0.0f)
{
    std::vector<juce::Point<float>> out, inn;
    for (int i = 0; i <= n; ++i)
    {
        const float t = (float) i / (float) n, th = juce::degreesToRadians (a0 + (a1 - a0) * t);
        float w = wmax * (1.0f - 0.82f * std::pow (t, 1.6f)) * std::min (1.0f, 0.4f + t * 14.0f);
        float rr = r * (1.0f + 0.010f * std::sin (7.0f * th + seed) + 0.006f * std::sin (13.0f * th + 2.0f * seed));
        rr += rough * (std::sin (23.0f * th + 3.0f * seed) * 0.6f + std::sin (41.0f * th + seed) * 0.4f);   // the wet edge of the brush
        w *= 1.0f + rough * 0.05f * std::sin (31.0f * th + seed);
        out.push_back ({ cx + (rr + w / 2) * std::cos (th), cy + (rr + w / 2) * std::sin (th) });
        inn.push_back ({ cx + (rr - w / 2) * std::cos (th), cy + (rr - w / 2) * std::sin (th) });
    }
    juce::Path p;
    p.startNewSubPath (out.front());
    for (size_t i = 1; i < out.size(); ++i) p.lineTo (out[i]);
    for (size_t i = inn.size(); i-- > 0;) p.lineTo (inn[i]);
    p.closeSubPath();
    return p;
}

/** A tapered dry-brush stroke, thick on the left, thin on the right (brush_rule). */
inline juce::Path brushRule (float x, float y, float w, float h = 5.0f)
{
    const int n = 40;
    juce::Path p;
    for (int i = 0; i <= n; ++i)
    {
        const float f = (float) i / n;
        const float px = x + w * f, py = y + h / 2 - (h / 2) * (1 - std::pow (f, 1.3f)) * (0.85f + 0.15f * std::sin (i * 1.7f));
        if (i == 0) p.startNewSubPath (px, py); else p.lineTo (px, py);
    }
    for (int i = n; i >= 0; --i)
    {
        const float f = (float) i / n;
        p.lineTo (x + w * f, y + h / 2 + (h / 2) * (1 - std::pow (f, 1.3f)) * (0.85f + 0.15f * std::cos (i * 2.1f)));
    }
    p.closeSubPath();
    return p;
}

/** The open circle of mark.svg / disc.svg: an arc of radius r about (12,12) from svg point (x0,y0) the long way round (counter-clockwise) to (x1,y1). 24-unit grid. */
inline juce::Path openCircle (float r, float x0, float y0, float x1, float y1)
{
    auto j = [] (float dx, float dy) { return std::atan2 (dx, -dy); };   // juce angle: clockwise from 12 o'clock
    const float js = j (x0 - 12.0f, y0 - 12.0f);
    float je = j (x1 - 12.0f, y1 - 12.0f);
    if (je < js) je += juce::MathConstants<float>::twoPi;
    juce::Path p;
    p.addCentredArc (12.0f, 12.0f, r, r, 0.0f, je - juce::MathConstants<float>::twoPi, js, true);
    return p;
}

/** The brand mark (mark.svg): ensō open at the right, a gold strike in the gap. `box` is the square the 24 grid is mapped to. Readable at 16 px. */
inline void drawMark (juce::Graphics& g, juce::Rectangle<float> box, juce::Colour ink)
{
    const float s = box.getWidth() / 24.0f;
    static const juce::Path ring = openCircle (8.5f, 18.96f, 7.12f, 20.37f, 13.48f);
    g.setColour (ink);
    g.strokePath (ring, juce::PathStrokeType (1.6f * s, juce::PathStrokeType::curved, juce::PathStrokeType::rounded),
                  juce::AffineTransform::scale (s).translated (box.getX(), box.getY()));
    g.setColour (kGold);
    g.fillEllipse (box.getX() + (21.0f - 2.3f) * s, box.getY() + (10.3f - 2.3f) * s, 4.6f * s, 4.6f * s);
}

/** The GENERATE icon (disc.svg): a brush circle, the strike in the middle. */
inline void drawDiscIcon (juce::Graphics& g, juce::Rectangle<float> box, juce::Colour ink)
{
    const float s = box.getWidth() / 24.0f;
    static const juce::Path ring = openCircle (8.0f, 18.2f, 6.6f, 19.8f, 13.2f);
    g.setColour (ink);
    g.strokePath (ring, juce::PathStrokeType (1.6f * s, juce::PathStrokeType::curved, juce::PathStrokeType::rounded),
                  juce::AffineTransform::scale (s).translated (box.getX(), box.getY()));
    g.setColour (kGold);
    g.fillEllipse (box.getX() + (12.0f - 2.3f) * s, box.getY() + (12.0f - 2.3f) * s, 4.6f * s, 4.6f * s);
}

/** The brush ring round the GENERATE disc, centred on (cx, cy), radius 89 as the mock, with the gold strike in the gap. */
inline void drawDiscRing (juce::Graphics& g, float cx, float cy, juce::Colour ink)
{
    g.setColour (ink);
    g.fillPath (ensoPath (cx, cy, 89.0f, 11.0f, 15.0f, 330.0f, 3.0f, 160, 0.6f));
    const float a = juce::degreesToRadians (-7.0f);
    g.setColour (kGold);
    g.fillEllipse (cx + 89.0f * std::cos (a) - 5.0f, cy + 89.0f * std::sin (a) - 5.0f, 10.0f, 10.0f);
}

/** The ink wash behind the lamps (pattern_svg 'b'): a faint large ensō and two soft pools. `win` = the window's face; clipped by the caller. */
inline void drawInkWash (juce::Graphics& g, juce::Rectangle<float> win)
{
    const float W = 878.0f, H = 346.0f;
    const float sx = win.getWidth() / W, sy = win.getHeight() / H;
    auto at = [&] (float x, float y) { return juce::Point<float> (win.getX() + x * sx, win.getY() + y * sy); };
    g.setColour (juce::Colour (0xff06352f).withAlpha (0.7f));
    g.fillEllipse (juce::Rectangle<float> (380.0f * sx, 120.0f * sy).withCentre (at (W * 0.2f, H * 0.8f)));
    g.fillEllipse (juce::Rectangle<float> (300.0f * sx, 100.0f * sy).withCentre (at (W * 0.85f, H * 0.18f)));
    g.setColour (juce::Colour (0xff0c423d));
    g.fillPath (ensoPath (W * 0.56f, H * 0.5f, 150.0f, 34.0f, 15.0f, 330.0f, 2.0f, 180, 1.4f),
                juce::AffineTransform::scale (sx, sy).translated (win.getX(), win.getY()));
}
}
