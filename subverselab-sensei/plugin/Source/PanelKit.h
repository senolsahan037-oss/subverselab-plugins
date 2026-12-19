// SENSEI panel kit (P1c-2): colours, the embedded faces, text helpers (with the probe the checks use), and the small widgets
// (key, knob) every part of the panel is built from. Look and behaviour follow proto2/index.html + app.js.
#pragma once
#include <JuceHeader.h>
#include <functional>
#include <vector>

namespace panel
{
// brand colours (proto2 :root)
inline const juce::Colour cream (0xffF2EFE7), ink (0xff033733), ground (0xff032825), gold (0xffC5A059), goldDeep (0xffA9853F), rule (0xffCECAC0),
                          shade (0xffE6E1D4), soft (0xff496C68), vfdLine (0xff0e4742), vfdEdge (0xff3f6e69), vfdLabel (0xff8FA8A4), vfdFrom (0xff8FD1C9);

enum class Face { Hero, HeroBold, Mono };

inline juce::Typeface::Ptr typeface (Face f)
{
    static auto r = juce::Typeface::createSystemTypefaceFor (BinaryData::texgyreherosregular_otf, (size_t) BinaryData::texgyreherosregular_otfSize);
    static auto b = juce::Typeface::createSystemTypefaceFor (BinaryData::texgyreherosbold_otf, (size_t) BinaryData::texgyreherosbold_otfSize);
    static auto m = juce::Typeface::createSystemTypefaceFor (BinaryData::DejaVuSansMonoBold_ttf, (size_t) BinaryData::DejaVuSansMonoBold_ttfSize);
    return f == Face::Hero ? r : f == Face::HeroBold ? b : m;
}

/** `px` is the CSS font-size of the prototype, `tracking` its letter-spacing in em. */
inline juce::Font font (Face f, float px, float tracking = 0.0f)
{
    juce::Font o (juce::FontOptions (typeface (f)).withPointHeight (px));
    // JUCE's kerning factor counts in 1.5 x the font size (measured against the prototype's letter-spacing in em)
    return tracking != 0.0f ? o.withExtraKerningFactor (tracking / 1.5f) : o;
}

inline float textWidth (const juce::Font& f, const juce::String& s)
{
    juce::GlyphArrangement ga;
    ga.addLineOfText (f, s, 0.0f, 0.0f);
    return ga.getBoundingBox (0, -1, true).getWidth();
}

/** The checks switch this on: every text drawn through drawT is recorded with its box, so clipping and sizes can be measured. */
struct Probe { juce::String text; juce::Rectangle<float> box; float px = 0; float width = 0; bool fromLine = false; juce::String where; };
inline std::vector<Probe>*& probeSink() { static std::vector<Probe>* p = nullptr; return p; }
inline juce::String& probeWhere() { static juce::String s; return s; }

/** Draws `s` in `box`. `fromLine` = the 7 px "from <PACK>" line (the one text below 9 px, as in the prototype). */
inline void drawT (juce::Graphics& g, const juce::String& s, juce::Rectangle<float> box, juce::Justification j, Face face, float px, juce::Colour c,
                   float tracking = 0.0f, bool fromLine = false)
{
    if (s.isEmpty()) return;
    const auto f = font (face, px, tracking);
    if (auto* sink = probeSink()) sink->push_back ({ s, box, px, textWidth (f, s), fromLine, probeWhere() });
    g.setColour (c);
    g.setFont (f);
    g.drawText (s, box, j, false);
}

/** The VFD's lit text: a soft halo (text-shadow of the prototype) under the glyphs. */
inline void drawGlow (juce::Graphics& g, const juce::String& s, juce::Rectangle<float> box, juce::Justification j, float px, juce::Colour c, float tracking = 0.0f)
{
    if (s.isEmpty()) return;
    const auto f = font (Face::Mono, px, tracking);
    if (auto* sink = probeSink()) sink->push_back ({ s, box, px, textWidth (f, s), false, probeWhere() });
    g.setFont (f);
    g.setColour (c.withAlpha (0.10f));
    for (auto d : { juce::Point<float> (-1.2f, 0), { 1.2f, 0 }, { 0, -1.2f }, { 0, 1.2f }, { -0.8f, -0.8f }, { 0.8f, 0.8f }, { -0.8f, 0.8f }, { 0.8f, -0.8f } })
        g.drawText (s, box.translated (d.x, d.y), j, false);
    g.setColour (c);
    g.drawText (s, box, j, false);
}

inline juce::Path lockPath (juce::Rectangle<float> r)   // the prototype's 24 x 24 lock icon: body + shackle
{
    juce::Path p;
    const float s = r.getWidth() / 24.0f;
    p.addRoundedRectangle (r.getX() + 5 * s, r.getY() + 11 * s, 14 * s, 9 * s, 2 * s);
    p.startNewSubPath (r.getX() + 8 * s, r.getY() + 11 * s);
    p.lineTo (r.getX() + 8 * s, r.getY() + 8 * s);
    p.addArc (r.getX() + 8 * s, r.getY() + 4 * s, 8 * s, 8 * s, -juce::MathConstants<float>::halfPi, juce::MathConstants<float>::halfPi, false);
    p.lineTo (r.getX() + 16 * s, r.getY() + 11 * s);
    return p;
}
inline juce::Path wavePath (juce::Rectangle<float> r)   // sound-lock icon
{
    juce::Path p;
    const float s = r.getWidth() / 24.0f;
    const float pts[][2] = { { 2, 12 }, { 5, 12 }, { 7, 6 }, { 10, 18 }, { 13, 9 }, { 15, 14 }, { 17, 12 }, { 22, 12 } };
    for (int i = 0; i < 8; ++i)
        i == 0 ? p.startNewSubPath (r.getX() + pts[i][0] * s, r.getY() + pts[i][1] * s) : p.lineTo (r.getX() + pts[i][0] * s, r.getY() + pts[i][1] * s);
    return p;
}
inline juce::Path trianglePath (juce::Rectangle<float> r, bool right)
{
    juce::Path p;
    const float cx = r.getCentreX(), cy = r.getCentreY(), w = r.getWidth() * 0.5f, h = r.getHeight() * 0.5f;
    if (right) p.addTriangle (cx - w * 0.6f, cy - h, cx - w * 0.6f, cy + h, cx + w * 0.8f, cy);
    else p.addTriangle (cx + w * 0.6f, cy - h, cx + w * 0.6f, cy + h, cx - w * 0.8f, cy);
    return p;
}

/** The window's link to the panel: hover line, the knob hold, the processor. Implemented by the editor. */
struct Hub
{
    virtual ~Hub() = default;
    virtual void hover (const juce::String&) = 0;
};

/** Base of every control: a hover line (shown bottom left while the pointer rests on it) and a name the checks find it by. */
class Ctl : public juce::Component
{
public:
    Ctl (Hub& h, const juce::String& name) : hub (h) { setName (name); }
    juce::String hoverStatic;
    virtual juce::String hoverText() const { return hoverStatic; }
    juce::String helpText;      // the "?" popover for this control (shown by the editor from its own list)
    void mouseEnter (const juce::MouseEvent&) override { entered = true; hub.hover (hoverText()); }
    void mouseExit (const juce::MouseEvent&) override { entered = false; hub.hover ({}); }
    void refreshHover() { if (entered) hub.hover (hoverText()); }
    bool isControl = true;
    Hub& hub;
protected:
    bool entered = false;
};

// ------------------------------------------------------------------------------------------------ keys
class KeyBtn : public Ctl
{
public:
    enum class Style { Key, KeySm, Flat, Gb };
    enum class Icon { None, Lock, Wave, Left, Right, Cross };
    KeyBtn (Hub& h, const juce::String& name, const juce::String& label, Style st = Style::Key, Icon ic = Icon::None, bool hasLamp = true)
        : Ctl (h, name), text (label), style (st), icon (ic), lamp (hasLamp) { setRepaintsOnMouseActivity (true); }

    std::function<void()> onClick;
    std::function<void()> onDoubleClick;
    void click() { if (onClick) onClick(); }
    void dblclick() { if (onDoubleClick) onDoubleClick(); }
    float px = 11.0f, tracking = 0.14f;
    bool useMono = false;
    juce::String text;
    bool disabledLook = false;

    /** Sets the bounds from the face rectangle (the key without its lamp above and its shadow below). */
    void setFace (juce::Rectangle<int> face)
    {
        faceW = face.getWidth(); faceH = face.getHeight();
        topPad = lamp ? (style == Style::KeySm ? 5 : 6) : 0;
        setBounds (face.getX(), face.getY() - topPad, faceW, faceH + topPad + shadowDepth());
    }
    int shadowDepth() const { return style == Style::Key ? 3 : style == Style::KeySm ? 2 : style == Style::Gb ? 1 : 0; }
    juce::Rectangle<int> faceInParent() const { return { getX(), getY() + topPad, faceW, faceH }; }

    void setOn (bool v) { if (on != v) { on = v; repaint(); } }
    bool isOn() const { return on; }
    void setText (const juce::String& t) { if (text != t) { text = t; repaint(); } }
    void setDisabled (bool d) { if (disabledLook != d) { disabledLook = d; repaint(); } }

    void paint (juce::Graphics& g) override
    {
        using namespace panel;
        const bool pressed = (on || down) && (style == Style::Key || style == Style::KeySm);
        const float dy = pressed ? 2.0f : 0.0f;
        auto face = juce::Rectangle<float> (0.0f, (float) topPad + dy, (float) faceW, (float) faceH).reduced (0.75f);
        const float rad = style == Style::Flat ? 5.0f : 6.0f;
        if (style == Style::Flat)
        {
            g.setColour (entered ? gold : vfdEdge);
            g.drawRoundedRectangle (face, rad, 1.5f);
        }
        else
        {
            const float sd = pressed ? (style == Style::Key ? 1.0f : 0.0f) : (float) shadowDepth();
            g.setColour (ink);
            g.fillRoundedRectangle (face.translated (0.0f, sd), rad);
            g.setGradientFill (juce::ColourGradient (juce::Colour (0xffFBF9F3), 0.0f, face.getY(), juce::Colour (style == Style::Gb ? 0xffE4DECF : 0xffE9E4D6), 0.0f, face.getBottom(), false));
            g.fillRoundedRectangle (face, rad);
            g.setColour (ink);
            g.drawRoundedRectangle (face, rad, 1.5f);
            if (entered && style == Style::Gb) { g.setColour (juce::Colours::white.withAlpha (0.5f)); g.fillRoundedRectangle (face.reduced (1.5f), rad); }
        }
        const auto col = style == Style::Flat ? gold : ink;
        auto c = face.reduced (1.5f);
        if (icon != Icon::None)
        {
            const float isz = style == Style::KeySm ? (faceW <= 22 ? 11.0f : 11.0f) : style == Style::Flat ? 10.0f : 13.0f;
            auto ir = juce::Rectangle<float> (isz, isz).withCentre (c.getCentre());
            g.setColour (disabledLook ? col.withAlpha (0.4f) : col);
            if (icon == Icon::Lock) { g.strokePath (lockPath (ir), juce::PathStrokeType (isz / 24.0f * 2.2f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded)); }
            else if (icon == Icon::Wave) g.strokePath (wavePath (ir), juce::PathStrokeType (isz / 24.0f * 2.4f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            else if (icon == Icon::Cross)
            {
                juce::Path p; p.startNewSubPath (ir.getX() + 1, ir.getY() + 1); p.lineTo (ir.getRight() - 1, ir.getBottom() - 1);
                p.startNewSubPath (ir.getRight() - 1, ir.getY() + 1); p.lineTo (ir.getX() + 1, ir.getBottom() - 1);
                g.strokePath (p, juce::PathStrokeType (1.6f));
            }
            else g.fillPath (trianglePath (juce::Rectangle<float> (isz * 0.62f, isz * 0.74f).withCentre (c.getCentre()), icon == Icon::Right));
        }
        else
            drawT (g, text, c, juce::Justification::centred, useMono ? Face::Mono : Face::HeroBold, px, disabledLook ? col.withAlpha (0.4f) : col, tracking);
        if (lamp && (style == Style::Key || style == Style::KeySm))
        {
            const float d = style == Style::KeySm ? 5.0f : 6.0f;
            auto lr = juce::Rectangle<float> (d, d).withCentre ({ (float) faceW * 0.5f, (float) topPad + dy - (style == Style::KeySm ? 2.0f : 3.0f) + 0.0f });
            if (on)
            {
                g.setColour (gold.withAlpha (0.35f)); g.fillEllipse (lr.expanded (3.0f));
                g.setColour (gold.withAlpha (0.55f)); g.fillEllipse (lr.expanded (1.5f));
                g.setColour (gold); g.fillEllipse (lr);
            }
            else { g.setColour (juce::Colour (0xffC9C4B4)); g.fillEllipse (lr); }
            g.setColour (ink); g.drawEllipse (lr, 1.0f);
        }
    }

    void mouseDown (const juce::MouseEvent&) override { down = true; repaint(); }
    void mouseUp (const juce::MouseEvent& e) override
    {
        const bool was = down;
        down = false; repaint();
        if (was && onClick && e.mouseWasClicked() && getLocalBounds().contains (e.getPosition())) onClick();
    }
    void mouseDoubleClick (const juce::MouseEvent&) override { if (onDoubleClick) onDoubleClick(); }
    int faceWidth() const { return faceW; }
    int faceHeight() const { return faceH; }

private:
    Style style;
    Icon icon;
    bool lamp, on = false, down = false;
    int faceW = 30, faceH = 30, topPad = 0;
};

// ------------------------------------------------------------------------------------------------ knob
/** Cream skirted knob with silkscreen ticks and a gold pointer (big), or the small dark-skirted one of a row (mini).
    The parameter changes at once; only the drawing glides (30 % of the remaining distance per 30 Hz tick, at least one grid step; a held knob does not glide). */
class Knob : public Ctl
{
public:
    struct Model
    {
        juce::String name, unit, help;
        double lo = 0, hi = 100, grid = 1;
        std::function<double()> get;                   // the parameter now, in display units
        std::function<void (double)> set;              // by hand: display units -> parameter
        std::function<double()> def;                   // what double-click returns to: asked at click time
        std::function<void (bool)> gesture;            // begin / end of a hand move
        std::function<juce::String (double)> fmt;      // value box text
    };
    /** `columnLabel` set: the component is a column (value box above, knob, label below) as in the generator strip; else just the knob. */
    Knob (Hub& h, const juce::String& name, bool miniKnob, Model m, const juce::String& columnLabel = {}) : Ctl (h, name), mini (miniKnob), md (std::move (m)), label (columnLabel)
    {
        shown = target = md.get();
    }
    /** The knob's own rectangle inside the component (the column also holds the value box and the label). */
    juce::Rectangle<float> knobRect() const { return label.isEmpty() ? getLocalBounds().toFloat() : juce::Rectangle<float> ((float) getWidth() * 0.5f - 35.0f, 30.0f, 70.0f, 70.0f); }
    bool hitTest (int x, int y) override { return knobRect().expanded (2.0f).contains ((float) x, (float) y); }
    double labelTracking = 0.06; float labelPx = 10.0f;

    double shownValue() const { return shown; }
    double targetValue() const { return target; }
    bool isHeld() const { return held; }
    const Model& model() const { return md; }
    double norm (double v) const { return juce::jlimit (0.0, 1.0, (v - md.lo) / (md.hi - md.lo)); }

    /** 30 Hz: follow the parameter; a change the product made glides, a hand move does not. */
    void tick()
    {
        const double t = md.get();
        target = t;
        if (held || ! isShowing() || handMove) { handMove = false; if (shown != t) { shown = t; repaint(); } return; }
        if (shown == t) return;
        const double d = t - shown, step = std::max (std::abs (d) * 0.3, md.grid);
        shown = std::abs (d) <= step ? t : shown + (d > 0 ? step : -step);
        repaint();
    }
    /** For the check: the same tick when the component is not on screen. */
    void tickForced() { const bool vis = isShowing(); (void) vis; const double t = md.get(); target = t; if (held || handMove) { shown = t; handMove = false; return; }
        if (shown == t) return; const double d = t - shown, step = std::max (std::abs (d) * 0.3, md.grid); shown = std::abs (d) <= step ? t : shown + (d > 0 ? step : -step); }

    juce::String hoverText() const override
    {
        return md.name + " " + md.fmt (shown) + md.unit + " - " + md.help + ". Double-click: " + md.fmt (md.def()) + md.unit;
    }

    void paint (juce::Graphics& g) override
    {
        using namespace panel;
        const double n = norm (shown);
        const float ang = juce::degreesToRadians ((float) (-135.0 + n * 270.0));
        const auto kr = knobRect();
        if (label.isNotEmpty())
        {
            auto box = juce::Rectangle<float> (44.0f, 22.0f).withCentre ({ (float) getWidth() * 0.5f, 11.0f });
            g.setColour (ink); g.fillRoundedRectangle (box, 4.0f);
            g.setColour (ground); g.fillRoundedRectangle (box.reduced (2.0f), 3.0f);
            drawGlow (g, md.fmt (shown), box, juce::Justification::centred, 14.0f, cream);
            drawT (g, label, juce::Rectangle<float> (0.0f, 106.0f, (float) getWidth(), 16.0f), juce::Justification::centred, Face::HeroBold, labelPx, ink, (float) labelTracking);
        }
        g.saveState();
        g.addTransform (juce::AffineTransform::translation (kr.getX(), kr.getY()));
        struct Restore { juce::Graphics& g; ~Restore() { g.restoreState(); } } restore { g };
        if (! mini)
        {
            const float s = kr.getWidth() / 72.0f;
            auto P = [s] (float x, float y) { return juce::Point<float> ((x + 4.0f) * s, (y + 4.0f) * s); };   // viewBox -4 -4 72 72
            for (int i = 0; i <= 20; ++i)
            {
                const float a = juce::degreesToRadians (-135.0f + (float) i * 13.5f), r2 = i % 5 == 0 ? 34.0f : 32.0f;
                g.setColour (ink);
                g.drawLine (juce::Line<float> (P (32 + std::sin (a) * 29, 32 - std::cos (a) * 29), P (32 + std::sin (a) * r2, 32 - std::cos (a) * r2)), (i % 5 == 0 ? 1.6f : 1.0f) * s);
            }
            const auto c = P (32, 32);
            g.setColour (ink.withAlpha (0.18f)); g.fillEllipse (P (32, 35).x - 25 * s, P (32, 35).y - 25 * s, 50 * s, 50 * s);
            g.setColour (juce::Colour (0xffE3DDCC)); g.fillEllipse (c.x - 25 * s, c.y - 25 * s, 50 * s, 50 * s);
            g.setColour (ink); g.drawEllipse (c.x - 25 * s, c.y - 25 * s, 50 * s, 50 * s, 1.6f * s);
            juce::ColourGradient grad (juce::Colour (0xffFFFEFA), c.x - 22 * s * 0.24f, c.y - 22 * s * 0.4f, juce::Colour (0xffCFC9B8), c.x + 22 * s * 0.5f, c.y + 22 * s * 0.6f, true);
            grad.addColour (0.6, juce::Colour (0xffEDE8DB));
            g.setGradientFill (grad);
            g.fillEllipse (c.x - 22 * s, c.y - 22 * s, 44 * s, 44 * s);
            g.setColour (ink); g.drawEllipse (c.x - 22 * s, c.y - 22 * s, 44 * s, 44 * s, 1.6f * s);
            juce::Path pt; pt.startNewSubPath (0, -19.0f * s); pt.lineTo (0, -9.0f * s);
            g.setColour (gold);
            g.strokePath (pt, juce::PathStrokeType (3.4f * s, juce::PathStrokeType::curved, juce::PathStrokeType::rounded), juce::AffineTransform::rotation (ang).translated (c.x, c.y));
        }
        else
        {
            const float s = kr.getWidth() / 64.0f;
            const juce::Point<float> c (32 * s, 32 * s);
            g.setColour (vfdLine); g.fillEllipse (c.x - 30 * s, c.y - 30 * s, 60 * s, 60 * s);
            g.setColour (ink); g.drawEllipse (c.x - 30 * s, c.y - 30 * s, 60 * s, 60 * s, 1.6f * s);
            juce::ColourGradient grad (juce::Colour (0xffFFFEFA), c.x - 25 * s * 0.24f, c.y - 25 * s * 0.4f, juce::Colour (0xffCFC9B8), c.x + 25 * s * 0.5f, c.y + 25 * s * 0.6f, true);
            grad.addColour (0.6, juce::Colour (0xffEDE8DB));
            g.setGradientFill (grad);
            g.fillEllipse (c.x - 25 * s, c.y - 25 * s, 50 * s, 50 * s);
            g.setColour (ink); g.drawEllipse (c.x - 25 * s, c.y - 25 * s, 50 * s, 50 * s, 1.6f * s);
            juce::Path pt; pt.startNewSubPath (0, -20.0f * s); pt.lineTo (0, -8.0f * s);
            g.setColour (goldDeep);
            g.strokePath (pt, juce::PathStrokeType (4.0f * s, juce::PathStrokeType::curved, juce::PathStrokeType::rounded), juce::AffineTransform::rotation (ang).translated (c.x, c.y));
        }
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        held = true; moved = false; v0 = shown; y0 = e.position.y;
        if (md.gesture) md.gesture (true);
    }
    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (! held) return;
        moved = true;
        const double v = juce::jlimit (md.lo, md.hi, v0 + (y0 - e.position.y) / 160.0 * (md.hi - md.lo));
        const double q = std::floor (v / md.grid + 0.5) * md.grid;
        shown = target = q;
        md.set (q);
        refreshHover();
        repaint();
    }
    void mouseUp (const juce::MouseEvent&) override
    {
        if (! held) return;
        held = false;
        if (md.gesture) md.gesture (false);
    }
    void mouseDoubleClick (const juce::MouseEvent&) override { resetToDefault(); }
    /** Double-click: the default of what is loaded now, asked at click time. */
    void resetToDefault()
    {
        const double d = md.def();
        shown = target = d; handMove = true;
        md.set (d);
        refreshHover(); repaint();
    }
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails& w) override
    {
        if (w.deltaY == 0.0f) return;
        const double step = std::max (md.grid, (md.hi - md.lo) / 50.0);
        const double v = juce::jlimit (md.lo, md.hi, shown + (w.deltaY > 0 ? step : -step));
        shown = target = v; handMove = true;
        md.set (v);
        refreshHover(); repaint();
    }

private:
    bool mini, held = false, moved = false, handMove = false;
    Model md;
    juce::String label;
    double shown = 0, target = 0, v0 = 0;
    float y0 = 0;
};
} // namespace panel
