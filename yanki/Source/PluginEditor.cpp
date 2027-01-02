#include "PluginEditor.h"
#include "Theme.h"
#include "BinaryData.h"
#include "SvlMarkLink.h"

using namespace kit;

namespace
{
const juce::StringArray kSyncLabels { "1/16", "1/8", "1/8.", "1/4", "1/4.", "1/2", "FREE" };
const std::vector<float> kSyncAngles { -130.0f, -87.0f, -43.0f, 0.0f, 43.0f, 87.0f, 130.0f };
constexpr float kKnobY = 745.0f;
constexpr float kSwellCx = 1401.0f;
constexpr float kMarkRight = 1530.0f, kMarkY = 871.0f, kMarkH = 30.0f;   // the mark, bottom right (1.1.0: ref 1212,684 at 0.8)
constexpr float kHelpX = 1488.0f, kHelpY = 61.0f, kHelpR = 15.0f;          // "?" (1.1.0: ref 1190,49)
const Colour kPhos = rgb (157, 247, 221), kTeal = rgb (99, 242, 216), kAmber = rgb (236, 184, 96), kRust = rgb (196, 98, 58),
             kDimText = rgb (92, 168, 152), kGuide = rgb (30, 90, 80);

double nowSeconds() { return juce::Time::getMillisecondCounterHiRes() * 0.001; }

float raw (YankiProcessor& p, const char* id) { return p.apvts.getRawParameterValue (id)->load(); }

ringmodel::Params modelParamsFor (YankiProcessor& p)
{
    ringmodel::Params m;
    m.mood = juce::jlimit (0, 6, juce::roundToInt (raw (p, yankiIds::mood)));
    m.heads = juce::jlimit (0, 3, juce::roundToInt (raw (p, yankiIds::heads)));
    m.bpm = p.uiBpm.load();
    m.timeS = p.resolvedMs (m.bpm) * 0.001;
    m.mix = YankiProcessor::mixToEngine (raw (p, yankiIds::mix));
    m.fbKnob = raw (p, yankiIds::feedback);
    m.tone = raw (p, yankiIds::tone);
    m.wear = raw (p, yankiIds::wear);
    m.spread = raw (p, yankiIds::spread);
    m.capOn = raw (p, yankiIds::capOn) > 0.5f;
    m.capDb = raw (p, yankiIds::capDb);
    m.lockBars = (int) YankiProcessor::kLockBars[juce::jlimit (0, 3, juce::roundToInt (raw (p, yankiIds::lockBars)))];
    m.riseMax = YankiProcessor::kRiseMax[juce::jlimit (0, 2, juce::roundToInt (raw (p, yankiIds::riseCurve)))];
    return m;
}

/** Draws the static print once per pixel scale into an image and blits it. */
void paintCached (juce::Graphics& g, juce::Image& cache, float& cacheScale, int w, int h, const std::function<void (juce::Image&, float)>& build)
{
    const float s = juce::jlimit (0.25f, 4.0f, g.getInternalContext().getPhysicalPixelScaleFactor());
    if (cache.isNull() || std::abs (s - cacheScale) > 0.05f)
    {
        cache = juce::Image (juce::Image::RGB, juce::jmax (1, juce::roundToInt ((float) w * s)), juce::jmax (1, juce::roundToInt ((float) h * s)), false);
        build (cache, s);
        cacheScale = s;
    }
    g.setImageResamplingQuality (juce::Graphics::highResamplingQuality);
    g.drawImageTransformed (cache, juce::AffineTransform::scale ((float) w / (float) cache.getWidth(), (float) h / (float) cache.getHeight()));
}

void drawLogo (juce::Graphics& g, const juce::Image& img, float x, float y, float h, bool rightAnchor, float& widthOut)
{
    if (img.isNull())
    {
        widthOut = 0.0f;
        return;
    }
    const float w = (float) img.getWidth() * h / (float) img.getHeight();
    widthOut = w;
    g.setOpacity (1.0f);
    g.drawImage (img, { rightAnchor ? x - w : x, y - h * 0.5f, w, h }, juce::RectanglePlacement::stretchToFit);
}

void chip (juce::Graphics& g, float x, float y, const juce::String& t, float size, Colour col)
{
    const float w = tlen (t, Face::mono, size, 0.5f);
    rrect (g, { x - 4, y - size * 0.8f, x + w + 4, y + size * 0.8f }, 3, rgb (1, 14, 12, 225));
    text (g, x, y, t, Face::mono, size, col, "lm", 0.5f);
}

/** 1.1.0 section title: the name between two lines that fade out towards the ends (no end ticks). */
void header (juce::Graphics& g, float x0, float x1, float y, const juce::String& title, float size = 13.5f)
{
    const float cx = (x0 + x1) / 2.0f, tw = tlen (title, Face::fine, size, 3.6f), gap = 14.0f;
    auto fadeLine = [&] (float a, float b)   // a = the end next to the title (bright), b = the outer end (clear)
    {
        juce::ColourGradient cg (kPhos.withAlpha (0.55f), a, y, kPhos.withAlpha (0.0f), b, y, false);
        g.setGradientFill (cg);
        g.fillRect (juce::Rectangle<float> (juce::jmin (a, b), y - 0.7f, std::abs (b - a), 1.4f));
    };
    fadeLine (cx - tw / 2 - gap, x0);
    fadeLine (cx + tw / 2 + gap, x1);
    lt (g, cx, y, title, size, 3.6f, Face::fine);
}

/** 1.1.0 key: the silver key picture (Assets/silver_keys.png: up, down, lamp off, lamp on), stretched in three parts so the
    end grooves keep their width. A lit key is the pressed picture, a little lower, with its lamp on. */
void silverKey (juce::Graphics& g, const juce::Image& sheet, Box b, const juce::String& label, bool lit, float size, float track,
                float textDx = 0.0f, float lampInset = 11.0f)
{
    if (sheet.isNull()) { button (g, b, label, lit, KeyStyle::cream, size, track); return; }
    // Button design 2 Jan 2027 (docs/ui_buttons_design/TASARIM.md): the box is the metal itself.
    // Up key: metal (10,8)-(154,85) in the picture window x 4-162, y 0-98, scale h / 77.
    // Pressed: metal (174,20)-(318,92) in the window x 168-326, y 12-98, drawn from y0 + 3 to y1 + 2, scale (h - 1) / 72.
    const float h = b.y1 - b.y0, drop = lit ? 2.5f : 0.0f;
    const int wx0 = lit ? 168 : 4, wx1 = lit ? 326 : 162, wy0 = lit ? 12 : 0, wy1 = 98;
    const int mx0 = lit ? 174 : 10, mx1 = lit ? 318 : 154, my0 = lit ? 20 : 8;
    const float sc = lit ? (h - 1.0f) / 72.0f : h / 77.0f;
    const float metalTop = lit ? b.y0 + 3.0f : b.y0;
    const float dy = metalTop - (float) (my0 - wy0) * sc, dh = (float) (wy1 - wy0) * sc;
    const float dxL = b.x0 - (float) (mx0 - wx0) * sc, dxR = b.x1 + (float) (wx1 - mx1) * sc;
    const int capL = (mx0 - wx0) + 14, capR = (wx1 - mx1) + 14;   // 14 picture pixels of metal at each end keep their scale
    const float cL = (float) capL * sc, cR = (float) capR * sc;
    g.setImageResamplingQuality (juce::Graphics::highResamplingQuality);
    g.setOpacity (1.0f);   // drawImage takes the current colour's alpha
    auto draw = [&] (juce::Rectangle<int> s, juce::Rectangle<float> d)
    {
        g.drawImage (sheet.getClippedImage (s), d, juce::RectanglePlacement::stretchToFit, false);
    };
    // the middle runs half a unit under both caps, so no seam shows where they meet
    draw ({ wx0 + capL, wy0, (wx1 - wx0) - capL - capR, wy1 - wy0 }, { dxL + cL - 0.5f, dy, (dxR - dxL) - cL - cR + 1.0f, dh });
    draw ({ wx0, wy0, capL, wy1 - wy0 }, { dxL, dy, cL, dh });
    draw ({ wx1 - capR, wy0, capR, wy1 - wy0 }, { dxR - cR, dy, cR, dh });
    const float lr = 6.0f, lx = b.x1 - lampInset, ly = b.y0 + 0.34f * h + drop;
    draw (lit ? juce::Rectangle<int> { 359, 3, 22, 22 } : juce::Rectangle<int> { 331, 3, 22, 22 }, { lx - lr, ly - lr, 2 * lr, 2 * lr });
    text (g, b.rect().getCentreX() + textDx, b.y0 + 0.48f * h + drop, label, Face::legend, size, rgb (40, 42, 41), "mm", track);
}

// ---- the static print of the front ------------------------------------------------------------
void frontStatic (juce::Graphics& g, const juce::Image& mark, const juce::Image& wmark)
{
    // 1.1.0: no frame line round the panel (owner 28 Dec 2026), the screws stay
    for (auto [x, y] : { std::pair<float, float> { 24, 24 }, { 1576, 24 }, { 24, 876 }, { 1576, 876 } })
        screw (g, x, y, 8.5f);
    wordmark (g, "YANKI", 72, 34, 46, CREAM);

    // BPM window, host lamp, bypass legend
    text (g, 1220, 54, "BPM", Face::legend, 8, CREAM, "lm", 1.8f);
    rrect (g, { 1252, 36, 1352, 82 }, 4, rgb (8, 10, 10));
    rrect (g, { 1254, 38, 1350, 80 }, 3, rgb (3, 18, 16));
    text (g, 1230, 74.5f, "HOST", Face::legend, 7, CREAM, "lm", 1.2f);
    text (g, 1405, 106, "BYPASS", Face::fine, 9.5f, CREAM, "mm", 2.0f);   // 1.1.0: larger, lighter

    // the echo field's glass frame (the screen itself is live)
    {
        const auto b = EchoField::kBox;
        soft (g, b.expanded (8.0f), 5.0f, juce::Colours::black, 0.65f, { 1.0f, 5.0f }, false, 14.0f);
        grad (g, b.expanded (9.0f), rgb (36, 40, 39), rgb (4, 5, 5), 90.0f, false, 12.0f);
    }

    // WET, the hero
    header (g, 72, 330, 152, "WET");
    knobScale (g, 200, 340, 76, { "DRY", "", "WET" }, true);
    lt (g, 200, 340 + 76 * 1.62f + 14, "WET", 19.5f, 5.7f);   // 1.1.0 measured: 15 % larger

    // SWELL
    header (g, 1272, 1530, 152, "SWELL");
    knobScale (g, kSwellCx - 50, 280, 30, { "SLOW", "", "FAST" }, true, {}, 9.5f);
    lt (g, kSwellCx - 50, 339, "RISE", 11.4f, 2.4f, Face::fine);
    knobScale (g, kSwellCx + 50, 280, 30, {}, true);
    knobMarks (g, kSwellCx + 50, 280, 30, { { -135.0f, "OFF" }, { CapKnob::angleForDb (0), "0" }, { 135.0f, "+12" } }, 8.0f);
    lt (g, kSwellCx + 50, 339, "CAP", 11.4f, 2.4f, Face::fine);
    lt (g, kSwellCx, 402, "END", 10.2f, 2.0f, Face::fine);
    header (g, 1272, 1530, 472, "TEMPO LOCK");
    lt (g, kSwellCx, 536, "BARS", 10.2f, 2.0f, Face::fine);
    knobScale (g, kSwellCx - 50, 592, 24, { "0", "", "10" }, true);
    lt (g, kSwellCx - 50, 592 + 24 * 1.98f + 4, "DARKEN", 10.8f, 2.2f, Face::fine);
    knobScale (g, kSwellCx + 50, 592, 24, { U ("−10"), "0", "+10" }, true);
    lt (g, kSwellCx + 50, 592 + 24 * 1.98f + 4, "FINE", 10.8f, 2.2f, Face::fine);

    groove (g, 668);

    // HEADS (under the WET hero, left of the TIME ring)
    header (g, 72, 330, 724, "HEADS");

    // TIME: the SYNC ring around the FREE-ms cap
    {
        const float cx = 432, cy = kKnobY, R = 46;
        pointerScale (g, cx, cy, R, kSyncLabels, kSyncAngles, 9.0f, 1.58f);
        lt (g, cx, cy + 68.0f, "TIME", 12.0f, 2.2f, Face::fine);
    }
    // FEEDBACK (0 .. HOLD at 12 o'clock .. MAX; the arc past HOLD is the swell)
    {
        const float cx = 600, cy = kKnobY, r = 33;
        juce::Path arc;
        for (int i = 0; i < 40; ++i)
        {
            const auto pt = polar (cx, cy, r * 1.50f, 2.0f + 133.0f * (float) i / 39.0f);
            if (i == 0) arc.startNewSubPath (pt); else arc.lineTo (pt);
        }
        g.setColour (GOLD_L);   // 1.1.0: the arc is gold; SwellArc fills it while the loop grows
        g.strokePath (arc, juce::PathStrokeType (3.0f));
        knobScale (g, cx, cy, r, {}, true);
        knobMarks (g, cx, cy, r, { { -135.0f, "0" }, { 135.0f, "MAX" } }, 8.0f);
        line (g, polar (cx, cy, r * 1.18f, 0), polar (cx, cy, r * 1.62f, 0), 2.0f, CREAM);
        lt (g, cx, kKnobY + 62, "FEEDBACK", 12.0f, 2.2f, Face::fine);
    }
    knobScale (g, 750, kKnobY, 33, { "1k", "", "8k" }, true);
    lt (g, 750, kKnobY + 62, "TONE", 12.0f, 2.2f, Face::fine);
    knobScale (g, 890, kKnobY, 33, { "0", "5", "10" }, true);
    lt (g, 890, kKnobY + 62, "WEAR", 12.0f, 2.2f, Face::fine);
    knobScale (g, 1030, kKnobY, 33, { "MONO", "", "WIDE" }, true);
    lt (g, 1030, kKnobY + 62, "SPREAD", 12.0f, 2.2f, Face::fine);
    knobScale (g, 1170, kKnobY, 33, { U ("−12"), "0", "+12" }, true);
    lt (g, 1170, kKnobY + 62, "OUTPUT", 12.0f, 2.2f, Face::fine);

    // 1.1.0 footer: the bare mark bottom right (svl::markRect), no plate, no wordmark, no fine print
    juce::ignoreUnused (wmark);
    g.setOpacity (1.0f);
    g.drawImage (mark, svl::markRect (mark, kMarkRight, kMarkY, kMarkH), juce::RectanglePlacement::stretchToFit);
}
} // namespace

//==============================================================================
KnobBase::KnobBase (juce::Point<float> centre, float radius, float hitRadius, float margin)
    : c (centre), r (radius), hitR (hitRadius)
{
    const float half = radius + margin;
    setBounds (juce::Rectangle<float> (centre.x - half, centre.y - half, half * 2.0f, half * 2.0f).getSmallestIntegerContainer());
    setMouseCursor (juce::MouseCursor::UpDownResizeCursor);
}

bool KnobBase::hitTest (int x, int y)
{
    const float d = juce::Point<float> ((float) (x + getX()), (float) (y + getY())).getDistanceFrom (c);
    return d <= hitR && d >= hole;
}

void KnobBase::mouseDown (const juce::MouseEvent& e)
{
    startU = getU();
    startY = e.position.y;
    begin();
}

void KnobBase::mouseDrag (const juce::MouseEvent& e)
{
    const float px = e.mods.isShiftDown() ? dragPixels() * 5.0f : dragPixels();
    setU (juce::jlimit (0.0f, 1.0f, startU + (startY - e.position.y) / px));
    refresh();
}

void KnobBase::mouseUp (const juce::MouseEvent&) { end(); }

void KnobBase::mouseDoubleClick (const juce::MouseEvent&)
{
    resetToDefault();
    refresh();
}

void KnobBase::mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails& w)
{
    begin();
    setU (juce::jlimit (0.0f, 1.0f, getU() + (w.isReversed ? -w.deltaY : w.deltaY) * 0.06f));
    end();
    refresh();
}

void KnobBase::refresh()
{
    const float u = getU();
    if (std::abs (u - lastU) > 1.0e-7f)
    {
        lastU = u;
        repaint();
    }
}

//==============================================================================
ParamKnob::ParamKnob (juce::RangedAudioParameter& p, juce::Point<float> centre, float radius, bool isPointer, std::vector<float> a)
    : KnobBase (centre, radius, radius * 1.08f, radius * 0.5f), param (p), pointer (isPointer), angles (std::move (a))
{
}

void ParamKnob::resetToDefault()
{
    const auto* withId = dynamic_cast<juce::AudioProcessorParameterWithID*> (&param);
    if (resetProc == nullptr || withId == nullptr)
    {
        KnobBase::resetToDefault();
        return;
    }
    const float plain = resetProc->resetValueFor (withId->paramID);
    param.beginChangeGesture();
    param.setValueNotifyingHost (param.convertTo0to1 (plain));
    param.endChangeGesture();
}

void ParamKnob::paintPanel (juce::Graphics& g)
{
    if (pointer)
    {
        const int idx = juce::jlimit (0, (int) angles.size() - 1, juce::roundToInt (param.convertFrom0to1 (param.getValue())));
        pointerBody (g, c.x, c.y, r, angles[(size_t) idx]);
    }
    else
        knobBody (g, c.x, c.y, r, param.getValue());
}

//==============================================================================
CapKnob::CapKnob (juce::RangedAudioParameter& onParam, juce::RangedAudioParameter& dbParam, juce::Point<float> centre, float radius)
    : KnobBase (centre, radius, radius * 1.08f, radius * 0.5f), on (onParam), db (dbParam)
{
}

void CapKnob::resetToDefault()
{
    if (resetProc == nullptr)
    {
        KnobBase::resetToDefault();
        return;
    }
    const bool capOn = resetProc->resetValueFor (yankiIds::capOn) > 0.5f;
    const float capDb = resetProc->resetValueFor (yankiIds::capDb);
    begin();
    db.setValueNotifyingHost (db.convertTo0to1 (capDb));   // also with CAP off: the hidden dB goes back too
    on.setValueNotifyingHost (capOn ? 1.0f : 0.0f);
    end();
}

float CapKnob::getU() const
{
    if (on.getValue() < 0.5f)
        return 0.0f;
    return (angleForDb (db.convertFrom0to1 (db.getValue())) + 135.0f) / 270.0f;
}

void CapKnob::setU (float u)
{
    const float angle = -135.0f + 270.0f * juce::jlimit (0.0f, 1.0f, u);
    if (angle < (-135.0f + angleForDb (-12.0f)) * 0.5f)
    {
        on.setValueNotifyingHost (0.0f);
        return;
    }
    const float d = juce::jlimit (-12.0f, 12.0f, -12.0f + 24.0f * (angle + 100.0f) / 235.0f);
    on.setValueNotifyingHost (1.0f);
    db.setValueNotifyingHost (db.convertTo0to1 (d));
}

void CapKnob::paintPanel (juce::Graphics& g) { knobBody (g, c.x, c.y, r, getU()); }

//==============================================================================
Key::Key (Box b, juce::String l, KeyStyle s, float sz, float tr)
    : box (b), label (std::move (l)), style (s), size (sz), track (tr)
{
    setBounds (b.expanded (26.0f).rect().getSmallestIntegerContainer());
    setMouseCursor (juce::MouseCursor::PointingHandCursor);
}

bool Key::hitTest (int x, int y)
{
    return box.expanded (2.0f).rect().contains ((float) (x + getX()), (float) (y + getY()));
}

void Key::paintPanel (juce::Graphics& g)
{
    const bool lit = isLit ? isLit() : false;
    juce::ignoreUnused (style);
    static const juce::Image sheet = juce::ImageCache::getFromMemory (BinaryData::silver_keys_png, BinaryData::silver_keys_pngSize);
    silverKey (g, sheet, box, label, lit || down, size, track, textDx, lampInset);
}

void Key::mouseDown (const juce::MouseEvent&)
{
    down = true;
    if (onPress) onPress();
    repaint();
}

void Key::mouseUp (const juce::MouseEvent&)
{
    down = false;
    if (onRelease) onRelease();
    repaint();
}

void Key::refresh()
{
    const bool lit = isLit ? isLit() : false;
    if (lit != lastLit)
    {
        lastLit = lit;
        repaint();
    }
}

//==============================================================================
BypassToggle::BypassToggle (juce::RangedAudioParameter& p, float x, float y, float scale) : param (p), cx (x), cy (y), s (scale)
{
    setBounds (juce::Rectangle<float> (cx - 40 * s, cy - 50 * s, 80 * s, 100 * s).getSmallestIntegerContainer());
    setMouseCursor (juce::MouseCursor::PointingHandCursor);
}

void BypassToggle::paintPanel (juce::Graphics& g) { toggle (g, cx, cy, param.getValue() < 0.5f, s, 9.0f); }   // 1.1.0: larger ON / OFF

void BypassToggle::mouseDown (const juce::MouseEvent&)
{
    param.beginChangeGesture();
    param.setValueNotifyingHost (param.getValue() < 0.5f ? 1.0f : 0.0f);
    param.endChangeGesture();
    refresh();
}

void BypassToggle::refresh()
{
    const bool b = param.getValue() >= 0.5f;
    if (b != last)
    {
        last = b;
        repaint();
    }
}

//==============================================================================
ValueLabel::ValueLabel (float x, float y, float width, std::function<juce::String()> f, float sz, juce::Colour col)
    : cx (x), cy (y), size (sz), colour (col), getText (std::move (f))
{
    setBounds (juce::Rectangle<float> (cx - width / 2, cy - 10, width, 20).getSmallestIntegerContainer());
    setInterceptsMouseClicks (false, false);
}

void ValueLabel::paintPanel (juce::Graphics& g) { text (g, cx, cy, getText(), Face::fine, size * 1.2f, colour, "mm", 1.0f); }   // 1.1.0: values in the legend face

void ValueLabel::refresh()
{
    const auto t = getText();
    if (t != shown)
    {
        shown = t;
        repaint();
    }
}

//==============================================================================
PresetBar::PresetBar (YankiProcessor& p) : proc (p)
{
    setBounds (juce::Rectangle<float> (kX0 - 6, kY - 6, kX1 - kX0 + 12, 70).getSmallestIntegerContainer());
    setMouseCursor (juce::MouseCursor::PointingHandCursor);
}

bool PresetBar::hitTest (int x, int y)
{
    const float fx = (float) (x + getX()), fy = (float) (y + getY());
    return fx >= kX0 && fx <= kX1 && fy >= kY && fy <= kY + 56;
}

void PresetBar::paintPanel (juce::Graphics& g)
{
    // 1.1.0: a dark glass strip, thin gold chevrons, the group left, the place in the list right, the name in the middle
    const float x0 = kX0, x1 = kX1, y = kY;
    soft (g, { x0 - 4, y - 4, x1 + 4, y + 60 }, 4.0f, juce::Colours::black, 0.55f, { 1.0f, 3.0f }, false, 12.0f);
    grad (g, { x0 - 5, y - 5, x1 + 5, y + 61 }, rgb (36, 40, 39), rgb (4, 5, 5), 90.0f, false, 10.0f);
    grad (g, { x0, y, x1, y + 56 }, rgb (3, 24, 21), rgb (1, 10, 9), 90.0f, false, 7.0f);
    auto chevron = [&] (float cx, bool left)
    {
        const float d = left ? 1.0f : -1.0f;
        juce::Path p;
        p.startNewSubPath (cx + 5 * d, y + 18);
        p.lineTo (cx - 5 * d, y + 28);
        p.lineTo (cx + 5 * d, y + 38);
        g.setColour (GOLD_L);
        g.strokePath (p, juce::PathStrokeType (2.2f, juce::PathStrokeType::mitered, juce::PathStrokeType::rounded));
    };
    chevron (x0 + 36, true);
    chevron (x1 - 36, false);
    const int idx = proc.currentPreset();
    const bool edited = proc.presetEdited();
    const juce::String name = (idx >= 0 ? juce::String (YankiProcessor::kPresets[idx].name).toUpperCase() : juce::String ("ECHO")) + (edited ? juce::String (U (" •")) : juce::String());
    const juce::String group = idx >= 0 ? juce::String (YankiProcessor::kPresets[idx].group) : juce::String ("INIT");
    text (g, x0 + 70, y + 28, group, Face::legend, 8.5f, kDimText, "lm", 1.6f);
    soft (g, { (x0 + x1) / 2 - 90, y + 16, (x0 + x1) / 2 + 90, y + 42 }, 10.0f, GOLD, 0.08f, {}, false, 10.0f);
    text (g, (x0 + x1) / 2, y + 29.5f, name, Face::fine, 21.0f, GOLD.withAlpha (0.35f), "mm", 2.6f);
    text (g, (x0 + x1) / 2, y + 29, name, Face::fine, 20.0f, GOLD_L, "mm", 2.6f);
    text (g, x1 - 70, y + 28, idx >= 0 ? juce::String (idx + 1) + " - " + juce::String (YankiProcessor::kNumPresets) : juce::String ("1 - ") + juce::String (YankiProcessor::kNumPresets),
          Face::legend, 8.5f, kDimText, "rm", 1.6f);
}

void PresetBar::step (int delta)
{
    const int n = YankiProcessor::kNumPresets;
    const int i = proc.currentPreset();
    proc.applyPreset (i < 0 ? (delta > 0 ? 0 : n - 1) : (i + delta + n) % n);
    repaint();
}

void PresetBar::mouseDown (const juce::MouseEvent& e)
{
    const float fx = e.position.x + (float) getX();
    if (fx < kX0 + 60)
    {
        step (-1);
        return;
    }
    if (fx > kX1 - 60)
    {
        step (+1);
        return;
    }
    juce::PopupMenu menu;
    juce::String lastGroup;
    for (int i = 0; i < YankiProcessor::kNumPresets; ++i)
    {
        const auto& q = YankiProcessor::kPresets[i];
        if (lastGroup != q.group)
        {
            if (lastGroup.isNotEmpty()) menu.addSeparator();
            menu.addSectionHeader (q.group);
            lastGroup = q.group;
        }
        menu.addItem (i + 1, q.name, true, i == proc.currentPreset());
    }
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this), [this] (int r)
    {
        if (r > 0)
            proc.applyPreset (r - 1);
        repaint();
    });
}

void PresetBar::refresh()
{
    const int i = proc.currentPreset();
    const bool ed = proc.presetEdited();
    if (i != lastIndex || ed != lastEdited)
    {
        lastIndex = i;
        lastEdited = ed;
        repaint();
    }
}

//==============================================================================
const Box EchoField::kBox { 360.0f, 128.0f, 1240.0f, 640.0f };

EchoField::EchoField (YankiProcessor& p) : proc (p)
{
    setBounds (kBox.rect().getSmallestIntegerContainer());
}

ringmodel::Params EchoField::modelParams() const { return modelParamsFor (proc); }

EchoField::Geo EchoField::geo() const
{
    const float cx = (kBox.x1 - kBox.x0) / 2, cy = (kBox.y1 - kBox.y0) / 2 + 8;
    return { kBox.x0 + cx, kBox.y0 + cy, juce::jmin (cx - 20, cy - 26) };
}

juce::Point<float> EchoField::handlePos (Handle h) const
{
    const auto G = geo();
    if (h == handleTime)
    {
        const auto m = ringmodel::compute (modelParamsFor (proc));
        const float r1 = G.R * (float) (modelParamsFor (proc).timeS / m.viewSeconds);
        return polar (G.ox, G.oy, juce::jlimit (30.0f, G.R * 0.92f, r1), -40.0f);
    }
    if (h == handleFeedback)
        return polar (G.ox, G.oy, G.R * 0.88f, 118.0f);
    return polar (G.ox, G.oy, G.R * 0.50f, 200.0f);
}

EchoField::Handle EchoField::handleAt (juce::Point<float> p) const
{
    for (Handle h : { handleTime, handleFeedback, handleSpread })
        if (handlePos (h).getDistanceFrom (p) <= 11.0f)
            return h;
    return none;
}

juce::Point<float> EchoField::toFace (const juce::MouseEvent& e) const
{
    return { e.position.x + (float) getX(), e.position.y + (float) getY() };
}

bool EchoField::hitTest (int x, int y) { return handleAt ({ (float) (x + getX()), (float) (y + getY()) }) != none || active != none; }

void EchoField::mouseMove (const juce::MouseEvent&) {}

void EchoField::mouseDown (const juce::MouseEvent& e)
{
    const auto p = toFace (e);
    active = handleAt (p);
    if (active == none)
        return;
    startX = p.x;
    startY = p.y;
    dragView = (float) ringmodel::compute (modelParamsFor (proc)).viewSeconds;
    if (active == handleTime)
    {
        proc.apvts.getParameter (yankiIds::timeSync)->beginChangeGesture();
        proc.apvts.getParameter (yankiIds::timeMs)->beginChangeGesture();
    }
    else
    {
        auto* prm = proc.apvts.getParameter (active == handleFeedback ? yankiIds::feedback : yankiIds::spread);
        startU = prm->getValue();
        prm->beginChangeGesture();
    }
}

void EchoField::setSyncNearest (double ms)
{
    const double quarter = 60000.0 / std::max (20.0, (double) proc.uiBpm.load());
    int best = 0;
    double bestErr = 1.0e9;
    for (int i = 0; i < 6; ++i)
    {
        const double err = std::abs (std::log (std::max (1.0, ms) / (quarter * YankiProcessor::kSyncQuarters[i])));
        if (err < bestErr) { bestErr = err; best = i; }
    }
    auto* prm = proc.apvts.getParameter (yankiIds::timeSync);
    if (juce::roundToInt (prm->convertFrom0to1 (prm->getValue())) != best)
        prm->setValueNotifyingHost (prm->convertTo0to1 ((float) best));
}

void EchoField::mouseDrag (const juce::MouseEvent& e)
{
    if (active == none)
        return;
    const auto p = toFace (e);
    const auto G = geo();
    if (active == handleTime)
    {
        // ring 1 follows the cursor: its radius is the time of one repeat on the view's scale
        const double ms = (double) p.getDistanceFrom ({ G.ox, G.oy }) / (double) G.R * (double) dragView * 1000.0;
        if (juce::roundToInt (raw (proc, yankiIds::timeSync)) == YankiProcessor::kSyncFree)
        {
            auto* prm = proc.apvts.getParameter (yankiIds::timeMs);
            const float plain = juce::jlimit (50.0f, 700.0f, (float) ms - raw (proc, yankiIds::fineMs));
            prm->setValueNotifyingHost (prm->convertTo0to1 (plain));
        }
        else
            setSyncNearest (ms);
    }
    else if (active == handleFeedback)
        proc.apvts.getParameter (yankiIds::feedback)->setValueNotifyingHost (juce::jlimit (0.0f, 1.0f, startU + (startY - p.y) / 220.0f));
    else
        proc.apvts.getParameter (yankiIds::spread)->setValueNotifyingHost (juce::jlimit (0.0f, 1.0f, startU + (p.x - startX) / 260.0f));
    repaint();
}

void EchoField::mouseUp (const juce::MouseEvent&)
{
    if (active == handleTime)
    {
        proc.apvts.getParameter (yankiIds::timeSync)->endChangeGesture();
        proc.apvts.getParameter (yankiIds::timeMs)->endChangeGesture();
    }
    else if (active != none)
        proc.apvts.getParameter (active == handleFeedback ? yankiIds::feedback : yankiIds::spread)->endChangeGesture();
    active = none;
}

void EchoField::mouseDoubleClick (const juce::MouseEvent& e)
{
    const auto h = handleAt (toFace (e));
    if (h == none)
        return;
    // TIME handle: it drags TIME (Free) while the outer ring is on FREE, else TIME SYNC; the double-click resets the one it drags.
    const bool freeTime = h == handleTime && juce::roundToInt (raw (proc, yankiIds::timeSync)) == YankiProcessor::kSyncFree;
    const char* id = h == handleTime ? (freeTime ? yankiIds::timeMs : yankiIds::timeSync)
                                     : h == handleFeedback ? yankiIds::feedback : yankiIds::spread;
    auto* prm = proc.apvts.getParameter (id);
    prm->beginChangeGesture();
    prm->setValueNotifyingHost (prm->convertTo0to1 (proc.resetValueFor (id)));
    prm->endChangeGesture();
}

void EchoField::paintPanel (juce::Graphics& g)
{
    const auto G = geo();
    const auto& b = kBox;
    // glass
    grad (g, b, rgb (4, 30, 26), rgb (1, 12, 10), 90.0f, false, 6.0f);
    rrect (g, { b.x0 + 1, b.y0 + 1, b.x1 - 1, b.y1 - 1 }, 6, {}, rgb (60, 120, 108, 60), 1.0f);

    const auto P = modelParamsFor (proc);
    const auto M = ringmodel::compute (P);
    const double bar = 240.0 / std::max (20.0, P.bpm);
    const float view = (float) M.viewSeconds;
    const bool swell = M.swell;

    // 1.1.0: no table, guides or handles drawn; the name glows top left, the time to silence bottom right
    juce::ignoreUnused (bar, view);
    {
        const int idx = proc.currentPreset();
        const juce::String name = idx >= 0 ? juce::String (YankiProcessor::kPresets[idx].name).toUpperCase() : juce::String ("ECHO");
        text (g, b.x0 + 26, b.y0 + 35.5f, name, Face::fine, 21.8f, kPhos.withAlpha (0.25f), "lm", 6.0f);
        text (g, b.x0 + 26, b.y0 + 34.5f, name, Face::fine, 20.8f, kPhos.withAlpha (0.78f), "lm", 6.0f);
        const juce::String big = swell ? juce::String ("PAST HOLD") : juce::String (M.decayBars, 1) + " BARS";
        const juce::String small = swell ? (P.capOn ? juce::String ("LOOP HELD AT CAP") : juce::String ("LOOP GROWS")) : juce::String ("TO SILENCE");
        text (g, b.x1 - 26, b.y1 - 51, big, Face::fine, 20.0f, kPhos.withAlpha (0.25f), "rm", 1.5f);
        text (g, b.x1 - 26, b.y1 - 52, big, Face::fine, 19.0f, kPhos.withAlpha (0.78f), "rm", 1.5f);
        text (g, b.x1 - 26, b.y1 - 29, small, Face::legend, 8.0f, kPhos.withAlpha (0.65f), "rm", 2.6f);
    }
    g.setColour (kGuide.withAlpha ((juce::uint8) 110));
    g.drawEllipse (G.ox - G.R, G.oy - G.R, 2 * G.R, 2 * G.R, 1.0f);

    // the repeats
    const float toneN = (float) ((P.tone - 1000.0) / 7000.0);
    const float spacing = G.R * (float) P.timeS / view;
    const float loopDb = proc.uiLoopDb.load();
    const float pulse = loopDb > -90.0f ? 0.88f + 0.12f * juce::jlimit (0.0f, 1.0f, (loopDb + 50.0f) / 40.0f) : 0.88f;
    for (const auto& rg : M.rings)
    {
        const float r = G.R * (float) rg.seconds / view;
        if (r > G.R + 1.0f) break;
        const float a = std::pow (juce::jlimit (0.0f, 1.0f, (float) ((rg.levelDb + 60.0) / 66.0)), 1.5f);
        const float w = juce::jmin (0.9f + 5.2f * a, juce::jmax (1.0f, 0.42f * spacing));
        float heat = (float) rg.k * 0.075f * (1.15f - toneN) + (float) P.wear * 0.18f;
        Colour col = (toneN > 0.4f ? kTeal : kPhos).interpolatedWith (kAmber, juce::jlimit (0.0f, 1.0f, heat));
        col = col.interpolatedWith (kRust, juce::jlimit (0.0f, 1.0f, (heat - 0.55f) * 1.3f));
        if (swell)
            col = col.interpolatedWith (SWELL_RED, 0.12f * juce::jmin (1.0f, (float) rg.k / 12.0f));
        const float off = M.stereo ? (float) P.spread * G.R * 0.16f * ((rg.k % 2) ? -1.0f : 1.0f) : -0.8f * (float) P.spread * G.R * 0.16f;
        const float cx = G.ox + off;
        const float alpha = juce::jlimit (0.0f, 1.0f, (70.0f + 185.0f * a) / 255.0f) * pulse;
        const float glow = swell ? 0.45f : 1.0f;
        g.setColour (col.withAlpha (juce::jlimit (0.0f, 1.0f, 0.10f * a * glow + 0.02f)));
        g.drawEllipse (cx - r, G.oy - r, 2 * r, 2 * r, w + 7.0f);
        g.setColour (col.withAlpha (juce::jlimit (0.0f, 1.0f, 0.22f * a * glow + 0.03f)));
        g.drawEllipse (cx - r, G.oy - r, 2 * r, 2 * r, w + 3.0f);
        g.setColour (col.withAlpha (alpha));
        g.drawEllipse (cx - r, G.oy - r, 2 * r, 2 * r, w);
    }
    // the dry core, brighter with the input
    {
        const float dryDb = proc.uiDryDb.load();
        const float k = dryDb > -90.0f ? juce::jlimit (0.0f, 1.0f, (dryDb + 50.0f) / 40.0f) : 0.0f;
        const auto core = rgb (255, 250, 232);
        soft (g, { G.ox - 14, G.oy - 14, G.ox + 14, G.oy + 14 }, 7.0f, core, 0.35f + 0.4f * k);
        ellipse (g, { G.ox - 6.5f, G.oy - 6.5f, G.ox + 6.5f, G.oy + 6.5f }, core);
    }
}

//==============================================================================
FrontPanel::FrontPanel()
{
    mark = juce::ImageCache::getFromMemory (BinaryData::mark_cream_png, BinaryData::mark_cream_pngSize);
    wordmark = juce::ImageCache::getFromMemory (BinaryData::wordmark_cream_png, BinaryData::wordmark_cream_pngSize);
    setOpaque (true);
}

void FrontPanel::paint (juce::Graphics& g)
{
    paintCached (g, cache, cacheScale, YankiEditor::kW, YankiEditor::kH, [this] (juce::Image& img, float s)
    {
        plate (img, s, rgb (26, 70, 66), rgb (9, 42, 39), 9.0f, 3.2f, 77);
        juce::Graphics gg (img);
        gg.addTransform (juce::AffineTransform::scale (s));
        frontStatic (gg, mark, wordmark);
    });
}

namespace
{
/** The tempo window: host BPM in 7-segment and the HOST lamp. */
class BpmWindow : public PanelPart
{
public:
    explicit BpmWindow (YankiProcessor& p) : proc (p)
    {
        setBounds (juce::Rectangle<float> (1214, 30, 150, 60).getSmallestIntegerContainer());
        setInterceptsMouseClicks (false, false);
    }
    void paintPanel (juce::Graphics& g) override
    {
        // 1.1.0: the tempo in the legend face, VFD cyan with a glow (no 7-segment cells)
        const auto t = juce::String (juce::jlimit (0, 999, juce::roundToInt (proc.uiBpm.load())));
        soft (g, { 1266, 46, 1338, 72 }, 8.0f, Theme::vfd, 0.10f, {}, false, 6.0f);
        text (g, 1302, 60.5f, t, Face::fine, 31.0f, Theme::vfd.withAlpha (0.30f), "mm", 1.6f);
        text (g, 1302, 60.0f, t, Face::fine, 30.0f, Theme::vfd.brighter (0.15f), "mm", 1.6f);
        redLed (g, 1220, 74, 3.2f, proc.uiHostTempo.load());
    }
    void refresh() override
    {
        const int b = juce::roundToInt (proc.uiBpm.load());
        const bool h = proc.uiHostTempo.load();
        if (b != lastBpm || h != lastHost)
        {
            lastBpm = b;
            lastHost = h;
            repaint();
        }
    }

private:
    YankiProcessor& proc;
    int lastBpm = -1;
    bool lastHost = false;
};
} // namespace

//==============================================================================
HoverLine::HoverLine()
{
    setBounds (60, 856, 760, 30);
    setInterceptsMouseClicks (false, false);
}

void HoverLine::paintPanel (juce::Graphics& g)
{
    if (this->text.isNotEmpty())
        kit::text (g, 72, 871, this->text, Face::legend, 9.5f, kDimText.brighter (0.25f), "lm", 1.2f);
}

HelpKey::HelpKey()
{
    setBounds (juce::Rectangle<float> (kHelpX - kHelpR - 8, kHelpY - kHelpR - 8, 2 * kHelpR + 16, 2 * kHelpR + 16).getSmallestIntegerContainer());
    setMouseCursor (juce::MouseCursor::PointingHandCursor);
}

bool HelpKey::hitTest (int x, int y)
{
    return juce::Point<float> ((float) (x + getX()), (float) (y + getY())).getDistanceFrom ({ kHelpX, kHelpY }) <= kHelpR + 2.0f;
}

void HelpKey::paintPanel (juce::Graphics& g)
{
    // 1.1.0: a round black key with a soft top light and a cream "?"
    const float x = kHelpX, y = kHelpY, r = kHelpR;
    soft (g, { x - r, y - r, x + r, y + r }, 2.5f, juce::Colours::black, 0.6f, { 1.0f, 3.0f });
    grad (g, { x - r, y - r, x + r, y + r }, rgb (52, 56, 55), rgb (6, 7, 7), 90.0f);
    grad (g, { x - r + 2.5f, y - r + 2.5f, x + r - 2.5f, y + r - 2.5f }, rgb (30, 33, 32), rgb (10, 11, 11), 90.0f);
    text (g, x, y + 0.5f, "?", Face::legend, 15.0f, CREAM, "mm");
}

void HelpNotes::paint (juce::Graphics& g)
{
    g.addTransform (juce::AffineTransform::scale ((float) getWidth() / (float) YankiEditor::kW, (float) getHeight() / (float) YankiEditor::kH));
    g.setColour (rgb (1, 14, 12, 228));
    g.fillRect (juce::Rectangle<float> (0, 0, (float) YankiEditor::kW, (float) YankiEditor::kH));
    struct Note { Box at; const char* title; const char* body; };
    const Note notes[] {
        { { 470, 110, 1130, 180 }, "PRESETS", "Ten starting points. The arrows step through them; click the name for the list. A dot after the name means you have changed it since." },
        { { 1180, 110, 1540, 190 }, "BPM, BYPASS", "The tempo the echo follows: the host's (lamp lit) or 120. The lever takes YANKI out of the path; the tape keeps running." },
        { { 64, 180, 340, 330 }, "WET", "How much echo is added. The dry sound stays, all the way up. The line under the knob says the MIX and how loud the first repeat is. ECHO ONLY takes the dry sound out, for a send track." },
        { { 400, 230, 1100, 330 }, "ECHO FIELD", "The sound itself: it leaves the middle and lights each ring as that repeat is heard, left ear left, right ear right. Its colour is the setting: TIME runs from green (short) to blue (long), low FEEDBACK lets it fade to grey, SPREAD parts it between the ears. Top right is how loud the echo is." },
        { { 1180, 220, 1540, 420 }, "SWELL", "Past HOLD the loop grows instead of fading. RISE is how fast, CAP where it stops; the gold arc over FEEDBACK fills on the way. END decides what happens next: HOLD keeps it, CUT stops it, DUMP plays it back once. Hold FREEZE to keep the loop going on its own; a long press latches it." },
        { { 1180, 470, 1540, 580 }, "TEMPO LOCK", "The loop reaches CAP exactly 1, 2 or 4 bars after you start, on the downbeat. DARKEN takes more top off each pass, FINE nudges the time by up to 10 ms." },
        { { 64, 640, 340, 760 }, "HEADS", "How many playback heads read the tape: one, two (left and right) or three. A preset sets its own." },
        { { 400, 470, 1100, 560 }, "KNOBS", "Drag up or down (Shift for fine), or use the wheel. Double-click returns a knob to the preset's value. Cmd+Z undoes, Shift+Cmd+Z brings it back. Click anywhere to close these notes." } };
    for (const auto& n : notes)
    {
        lt (g, n.at.x0, n.at.y0 + 8, n.title, 10.5f, 2.6f, Face::legend, "lm", GOLD_L);
        g.setColour (CREAM.withAlpha (0.88f));
        g.setFont (kit::font (Face::legend, 10.5f));
        g.drawFittedText (n.body, juce::Rectangle<float> (n.at.x0, n.at.y0 + 20, n.at.x1 - n.at.x0, n.at.y1 - n.at.y0 - 20).toNearestInt(),
                          juce::Justification::topLeft, 8, 1.0f);
    }
}

//==============================================================================
YankiEditor::YankiEditor (YankiProcessor& p)
    : AudioProcessorEditor (&p), proc (p)
#if SVL_LICENSING
    , licenseOverlay (p.license)
#endif
{
    setLookAndFeel (&lnf);
    setWantsKeyboardFocus (true);
    addMouseListener (this, true);
    auto& ap = proc.apvts;
    auto param = [&ap] (const char* id) -> juce::RangedAudioParameter& { return *ap.getParameter (id); };

    stage.setSize (kW, kH);
    front.setBounds (0, 0, kW, kH);
    stage.addAndMakeVisible (front);
    addAndMakeVisible (stage);

    auto add = [this] (std::unique_ptr<PanelPart> part) -> PanelPart*
    {
        front.addAndMakeVisible (*part);
        if (auto* knob = dynamic_cast<KnobBase*> (part.get()))
            knob->setResetSource (&proc);
        parts.push_back (std::move (part));
        return parts.back().get();
    };
    auto value = [&] (float cx, float cy, std::function<juce::String()> f, float width = 120.0f, float size = 9.0f, juce::Colour col = kPhos)
    {
        add (std::make_unique<ValueLabel> (cx, cy, width, std::move (f), size, col));
    };

    presetBar = static_cast<PresetBar*> (add (std::make_unique<PresetBar> (proc)));
    add (std::make_unique<BpmWindow> (proc));
    add (std::make_unique<BypassToggle> (param (yankiIds::bypass), 1405.0f, 64.0f, 0.6f));
    add (std::make_unique<EchoField> (proc));

    // WET, the hero (the MIX parameter; the first 3 % is a small ramp in the engine feed)
    add (std::make_unique<ParamKnob> (param (yankiIds::mix), juce::Point<float> (200.0f, 340.0f), 76.0f));
    value (200.0f, 340.0f + 76.0f * 1.62f + 36.0f, [this]
    {
        const auto P = modelParamsFor (proc);
        const auto M = ringmodel::compute (P);
        return U ("MIX ") + juce::String (juce::roundToInt (raw (proc, yankiIds::mix) * 100.0f)) + U (" %  ·  FIRST REPEAT ")
               + (M.firstDb >= 0 ? "+" : "") + juce::String (juce::roundToInt (M.firstDb)) + " dB";
    }, 280.0f, 9.5f);

    // ECHO ONLY (1.1.0): takes the dry sound out, for a send track
    {
        auto key = std::make_unique<Key> (Box { 80, 548, 320, 592 }, "ECHO ONLY", KeyStyle::cream, 15.0f, 2.4f);
        key->isLit = [this] { return raw (proc, yankiIds::echoOnly) > 0.5f; };
        key->onPress = [this] { setParam (yankiIds::echoOnly, raw (proc, yankiIds::echoOnly) > 0.5f ? 0.0f : 1.0f); };
        add (std::move (key));
    }

    // SWELL
    {
        auto key = std::make_unique<Key> (Box { 1281, 168, 1521, 210 }, "SWELL", KeyStyle::cream, 16.0f, 3.0f);
        key->isLit = [this] { return ringmodel::compute (modelParamsFor (proc)).swell; };
        key->onPress = [this]
        {
            const float k = raw (proc, yankiIds::feedback);
            if (ringmodel::compute (modelParamsFor (proc)).swell)
            {
                if (k >= 0.7f) setParam (yankiIds::feedback, 0.62f);          // back under HOLD: the repeats decay
                if (juce::roundToInt (raw (proc, yankiIds::lockBars)) > 0) setParam (yankiIds::lockBars, 0.0f);
            }
            else
                setParam (yankiIds::feedback, juce::jmax (k, 0.78f));         // just past HOLD: the loop builds
        };
        add (std::move (key));
    }
    value (kSwellCx, 222.0f, [this]
    {
        return ringmodel::compute (modelParamsFor (proc)).swell ? juce::String ("LOOP GROWS") : juce::String ("REPEATS FADE");   // 1.1.0 words
    }, 220.0f, 7.4f, kPhos);
    add (std::make_unique<ParamKnob> (param (yankiIds::riseCurve), juce::Point<float> (kSwellCx - 50, 280.0f), 30.0f));
    add (std::make_unique<CapKnob> (param (yankiIds::capOn), param (yankiIds::capDb), juce::Point<float> (kSwellCx + 50, 280.0f), 30.0f));
    for (int i = 0; i < 3; ++i)
    {
        const float x0 = 1281.0f + (float) i * 82.0f;
        auto key = std::make_unique<Key> (Box { x0, 354, x0 + 76, 390 }, juce::StringArray { "HOLD", "CUT", "DUMP" }[i], KeyStyle::cream, 12.5f, 1.0f);
        key->textDx = -4.0f;
        key->isLit = [this, i]
        {
            return juce::roundToInt (raw (proc, yankiIds::endMode)) == i;   // the key shows the MODE; the loop state is the line below
        };
        if (i == 0)
            key->onPress = [this] { setParam (yankiIds::endMode, 0.0f); };
        else
        {
            key->onPress = [this, i]
            {
                setParam (yankiIds::endMode, (float) i);
                if (auto* t = proc.apvts.getParameter (yankiIds::endTrigger))
                {
                    t->beginChangeGesture();
                    t->setValueNotifyingHost (1.0f);
                }
            };
            key->onRelease = [this]
            {
                if (auto* t = proc.apvts.getParameter (yankiIds::endTrigger))
                {
                    t->setValueNotifyingHost (0.0f);
                    t->endChangeGesture();
                }
            };
        }
        add (std::move (key));
    }
    // END: CUT and DUMP are triggers, so the keys show the chosen mode only; this line says where the loop stands.
    value (kSwellCx + 60.0f, 402.0f, [this]
    {
        const int mode = juce::roundToInt (raw (proc, yankiIds::endMode));
        if (mode == 0) return juce::String ("LOOP OPEN");
        return proc.uiEndLatched.load() ? (mode == 1 ? juce::String ("CUT") : juce::String ("DUMPED")) : juce::String ("ARMED");
    }, 100.0f, 7.4f, kPhos);
    {
        auto key = std::make_unique<Key> (Box { 1281, 413, 1521, 451 }, "FREEZE", KeyStyle::dark, 15.0f, 2.4f);
        key->isLit = [this] { return raw (proc, yankiIds::freeze) > 0.5f; };
        key->onPress = [this]
        {
            freezeWasOn = raw (proc, yankiIds::freeze) > 0.5f;
            freezePressedAt = nowSeconds();
            setParam (yankiIds::freeze, 1.0f);
        };
        key->onRelease = [this]
        {
            if (freezeWasOn || nowSeconds() - freezePressedAt >= 0.35)
                setParam (yankiIds::freeze, 0.0f);
        };
        add (std::move (key));
    }
    for (int i = 0; i < 4; ++i)
    {
        const float x0 = 1281.0f + (float) i * 61.5f;
        auto key = std::make_unique<Key> (Box { x0, 487, x0 + 55.5f, 526 }, juce::StringArray { "OFF", "1", "2", "4" }[i], KeyStyle::cream,
                                          i == 0 ? 12.0f : 15.0f, i == 0 ? 0.6f : 0.8f);
        key->textDx = i == 0 ? -6.0f : -4.0f;
        key->lampInset = 9.0f;
        key->isLit = [this, i] { return juce::roundToInt (raw (proc, yankiIds::lockBars)) == i; };
        key->onPress = [this, i] { setParam (yankiIds::lockBars, (float) i); };
        add (std::move (key));
    }
    add (std::make_unique<ParamKnob> (param (yankiIds::darken), juce::Point<float> (kSwellCx - 50, 592.0f), 24.0f));
    add (std::make_unique<ParamKnob> (param (yankiIds::fineMs), juce::Point<float> (kSwellCx + 50, 592.0f), 24.0f));

    // HEADS 1 / 2 / 3: how many heads play (the rings split into two groups from 2). A MOOD or a preset sets it back to its own.
    for (int i = 0; i < 3; ++i)
    {
        const float x0 = 80.0f + (float) i * 82.0f;
        auto key = std::make_unique<Key> (Box { x0, 743, x0 + 76, 789 }, juce::StringArray { "1", "2", "3" }[i], KeyStyle::cream, 17.0f, 0.8f);
        key->textDx = -4.0f;
        key->isLit = [this, i]
        {
            return YankiProcessor::effectiveHeads (juce::roundToInt (raw (proc, yankiIds::mood)), juce::roundToInt (raw (proc, yankiIds::heads))) == i + 1;
        };
        key->onPress = [this, i] { setParam (yankiIds::heads, (float) (i + 1)); };
        add (std::move (key));
    }
    value (200.0f, 806.0f, [this]
    {
        const int n = YankiProcessor::effectiveHeads (juce::roundToInt (raw (proc, yankiIds::mood)), juce::roundToInt (raw (proc, yankiIds::heads)));
        return n == 1 ? juce::String ("ONE HEAD") : n == 2 ? juce::String (U ("TWO HEADS · LEFT / RIGHT")) : juce::String (U ("THREE HEADS · L / R / L"));
    }, 240.0f, 8.0f);

    // the six knobs under the display
    {
        auto ring = std::make_unique<ParamKnob> (param (yankiIds::timeSync), juce::Point<float> (432.0f, kKnobY), 46.0f, true, kSyncAngles);
        ring->setHitHole (18.0f * 1.12f);
        add (std::move (ring));
        add (std::make_unique<ParamKnob> (param (yankiIds::timeMs), juce::Point<float> (432.0f, kKnobY), 18.0f));
    }
    add (std::make_unique<ParamKnob> (param (yankiIds::feedback), juce::Point<float> (600.0f, kKnobY), 33.0f));
    add (std::make_unique<ParamKnob> (param (yankiIds::tone), juce::Point<float> (750.0f, kKnobY), 33.0f));
    add (std::make_unique<ParamKnob> (param (yankiIds::wear), juce::Point<float> (890.0f, kKnobY), 33.0f));
    add (std::make_unique<ParamKnob> (param (yankiIds::spread), juce::Point<float> (1030.0f, kKnobY), 33.0f));
    add (std::make_unique<ParamKnob> (param (yankiIds::output), juce::Point<float> (1170.0f, kKnobY), 33.0f));

    value (432.0f, kKnobY + 86.0f, [this]
    {
        const auto P = modelParamsFor (proc);
        const double ms = P.timeS * 1000.0;
        return kSyncLabels[juce::jlimit (0, 6, juce::roundToInt (raw (proc, yankiIds::timeSync)))] + U (" · ")
               + (ms >= 999.5 ? juce::String (ms / 1000.0, 2) + " S" : juce::String (juce::roundToInt (ms)) + " MS");
    }, 160.0f);
    value (600.0f, kKnobY + 77.0f, [this]
    {
        const auto M = ringmodel::compute (modelParamsFor (proc));
        return M.swell ? juce::String ("PAST HOLD") : juce::String (M.decayBars, 1) + " BARS";
    });
    value (750.0f, kKnobY + 77.0f, [this] { return juce::String (raw (proc, yankiIds::tone) / 1000.0f, 1) + " kHz"; });
    value (890.0f, kKnobY + 77.0f, [this] { return juce::String (raw (proc, yankiIds::wear) * 10.0f, 1); });
    value (1030.0f, kKnobY + 77.0f, [this] { return juce::String (juce::roundToInt (raw (proc, yankiIds::spread) * 100.0f)) + " %"; });
    value (1170.0f, kKnobY + 77.0f, [this] { return juce::String (raw (proc, yankiIds::output), 1) + " dB"; });

    // 1.1.0: the "?" and its notes, the hover line, the manual link on the mark
    {
        auto help = std::make_unique<HelpKey>();
        help->onClick = [this] { helpNotes.setVisible (! helpNotes.isVisible()); helpNotes.toFront (false); };
        help->hover = [] { return juce::String ("?   what everything here does"); };
        add (std::move (help));
        front.addAndMakeVisible (hoverLine);
        helpNotes.setBounds (0, 0, kW, kH);
        front.addChildComponent (helpNotes);
        const auto markImg = juce::ImageCache::getFromMemory (BinaryData::mark_cream_png, BinaryData::mark_cream_pngSize);
        markLink.setBounds (svl::markRect (markImg, kMarkRight, kMarkY, kMarkH).getSmallestIntegerContainer());
        front.addAndMakeVisible (markLink);
    }
    {
        auto valueOf = [this] (const char* id) { auto* q = proc.apvts.getParameter (id); return q != nullptr ? q->getCurrentValueAsText() : juce::String(); };
        auto tipFor = [&] (PanelPart* part, const char* name, const char* what, const char* id)
        {
            const juce::String nm (name), wh (what), pid (id != nullptr ? id : "");
            part->hover = [nm, wh, pid, valueOf] { return nm + "   " + wh + (pid.isNotEmpty() ? "   " + valueOf (pid.toRawUTF8()) : juce::String()); };
        };
        for (auto& part : parts)
        {
            auto* k = dynamic_cast<KnobBase*> (part.get());
            if (k == nullptr || part->hover) continue;
            const auto id = k->paramIdForHover();
            struct T { const char* id; const char* name; const char* what; };
            static const T tips[] {
                { yankiIds::mix, "WET", "how much echo is added; the dry sound stays" },
                { yankiIds::riseCurve, "RISE", "how fast the loop grows past HOLD" },
                { yankiIds::capDb, "CAP", "where a growing loop stops, against the dry phrase" },
                { yankiIds::capOn, "CAP", "where a growing loop stops, against the dry phrase" },
                { yankiIds::darken, "DARKEN", "takes more top off every pass" },
                { yankiIds::fineMs, "FINE", "nudges the time by up to 10 ms" },
                { yankiIds::timeSync, "TIME", "the distance between repeats, in notes of the tempo" },
                { yankiIds::timeMs, "TIME", "the distance in milliseconds, when TIME is on FREE" },
                { yankiIds::feedback, "FEEDBACK", "how long the repeats last; past HOLD they grow" },
                { yankiIds::tone, "TONE", "the top of every repeat" },
                { yankiIds::wear, "WEAR", "how much the old tape sways" },
                { yankiIds::spread, "SPREAD", "how far the heads sit left and right" },
                { yankiIds::output, "OUTPUT", "" } };
            for (const auto& t : tips)
                if (id == t.id)
                    tipFor (part.get(), t.name, t.what, t.id);
        }
        for (auto& part : parts)
        {
            if (part->hover) continue;
            if (auto* key = dynamic_cast<Key*> (part.get()))
            {
                const auto l = key->labelForHover();
                const auto y = key->getBounds().getCentreY();
                const char* what = l == "ECHO ONLY" ? "takes the dry sound out, for a send track"
                                 : l == "SWELL" ? "the loop grows past HOLD instead of fading"
                                 : l == "HOLD" ? "the loop keeps going at CAP"
                                 : l == "CUT" ? "press: the loop stops"
                                 : l == "DUMP" ? "press: the loop plays back once, then stops"
                                 : l == "FREEZE" ? "hold: the loop goes on by itself; a long press latches"
                                 : l == "OFF" ? "the loop reaches CAP in its own time"
                                 : y > 700 ? (l == "1" ? "one head" : l == "2" ? "two heads, left and right" : "three heads, left, right, left")
                                 : (l == "1" ? "the loop reaches CAP 1 bar after you start" : l == "2" ? "the loop reaches CAP 2 bars after you start" : "the loop reaches CAP 4 bars after you start");
                const juce::String nm = y > 700 ? juce::String ("HEADS ") + l : (l == "OFF" || l == "1" || l == "2" || l == "4") ? juce::String ("TEMPO LOCK ") + l : l;
                const juce::String wh (what);
                key->hover = [nm, wh] { return nm + "   " + wh; };
            }
        }
        if (presetBar != nullptr)
            presetBar->hover = [] { return juce::String ("PRESETS   a starting point; arrows step, the name opens the list"); };
    }

    // SvlConnect (CONNECT.md): the crash report / update line, bottom centre over the footer plate (it covers the plate only
    // while it has something to say), in the plate's own face and colours; nothing clickable is under it.
    {
        svl::connect::NoticeLine::Style st;
        st.font = Theme::legendEm (9.5f);
        st.tracking = 2.6f;
        st.text = Theme::text;
        st.action = Theme::goldLight;
        st.back = Theme::panelDeep;
        st.edge = Theme::gold;
        st.minWidth = tlen (U ("YANKI · MODEL YK-74 · ECHO"), Face::legend, 9.5f, 2.6f) + 36.0f;   // the footer plate's width
        notice.setStyle (st);
        notice.setBounds (440, 856, 720, 28);
        front.addChildComponent (notice);
    }

    setResizable (false, false);   // one size (panel rule 8): no corner handle, the window never grows or shrinks
    setSize (1280, 720);

#if SVL_LICENSING
    licenseButton.setColour (juce::TextButton::buttonColourId, juce::Colours::transparentBlack);
    licenseButton.setColour (juce::TextButton::textColourOffId, Theme::ink.withAlpha (0.6f));
    licenseButton.onClick = [this] { licenseOverlay.refresh(); licenseOverlay.setVisible (true); licenseOverlay.toFront (true); };
    addAndMakeVisible (licenseButton);
    addChildComponent (licenseOverlay);
    licenseOverlay.setVisible (! proc.license.isLicensed());
#endif

    lastTick = nowSeconds();
    snapshotRefresh();
    startTimerHz (30);
}

YankiEditor::~YankiEditor() { stopTimer(); setLookAndFeel (nullptr); }

bool YankiEditor::keyPressed (const juce::KeyPress& key)
{
#if SVL_LICENSING
    if (licenseOverlay.isVisible())
        return false;
#endif
    return svl::handleUndoKey (proc.undo, key);
}

void YankiEditor::mouseDown (const juce::MouseEvent& e)
{
#if SVL_LICENSING
    if (licenseOverlay.isVisible())
        return;
#endif
    svl::takeFocusOnClick (*this, e);
}

void YankiEditor::paint (juce::Graphics& g) { g.fillAll (rgb (10, 12, 11)); }

void YankiEditor::mouseMove (const juce::MouseEvent& e)
{
    for (auto* c = e.eventComponent; c != nullptr && c != this; c = c->getParentComponent())
    {
        if (c == &markLink) { hoverLine.show ("SUBVERSELAB   opens the manual"); return; }
        if (auto* part = dynamic_cast<PanelPart*> (c); part != nullptr && part->hover) { hoverLine.show (part->hover()); return; }
    }
    hoverLine.show ({});
}

void YankiEditor::mouseExit (const juce::MouseEvent& e)
{
    if (e.eventComponent == this)
        hoverLine.show ({});
}

void YankiEditor::resized()
{
    stage.setTransform (juce::AffineTransform::scale ((float) getWidth() / (float) kW, (float) getHeight() / (float) kH));
#if SVL_LICENSING
    licenseOverlay.setBounds (getLocalBounds());
    licenseButton.setBounds (getWidth() / 2 + 200, getHeight() - 24, 70, 18);
#endif
}

void YankiEditor::setParam (const char* id, float value, bool gesture)
{
    if (auto* p = proc.apvts.getParameter (id))
    {
        if (gesture) p->beginChangeGesture();
        p->setValueNotifyingHost (p->convertTo0to1 (value));
        if (gesture) p->endChangeGesture();
    }
}

void YankiEditor::snapshotRefresh()
{
    for (auto& part : parts)
        part->refresh();
}

void YankiEditor::timerCallback()
{
#if SVL_LICENSING
    if (! proc.license.isLicensed() && ! licenseOverlay.isVisible())
    {
        licenseOverlay.refresh();
        licenseOverlay.setVisible (true);
    }
#endif
    snapshotRefresh();
}
