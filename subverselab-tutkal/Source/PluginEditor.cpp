#include "PluginEditor.h"
#include "BinaryData.h"
#include "ParamText.h"

namespace
{
using Pt = juce::Point<float>;
constexpr float kPi = juce::MathConstants<float>::pi;
constexpr int kEar = 36;
constexpr float kKnobY = 326.0f, kNameY = 383.0f, kValueY = 399.0f, kFootY = 424.0f;
constexpr float kKnobX[8] { 113, 231, 349, 503, 621, 775, 893, 1011 };      // tools/panel_assets.py KNOBS_TO
constexpr float kKeyX[3] { 100, 190, 280 }, kSwitchX[4] { 826, 894, 962, 1030 }, kHelpX = 1020.0f;
constexpr float kStart = kPi * 1.25f, kEnd = kPi * 2.75f;

juce::Colour rgb (int r, int g, int b, int a = 255) { return juce::Colour ((juce::uint8) r, (juce::uint8) g, (juce::uint8) b, (juce::uint8) a); }
Pt polar (Pt c, float r, float a) { return { c.x + std::sin (a) * r, c.y - std::cos (a) * r }; }

/** Silkscreen text; track in units a letter. */
void silk (juce::Graphics& g, const juce::String& s, juce::Font f, juce::Rectangle<float> r, juce::Justification j, float track, juce::Colour c)
{
    g.setColour (c);
    g.setFont (f.withExtraKerningFactor (track / f.getHeight()));
    g.drawText (s, r, j, false);
}
juce::Rectangle<float> around (float cx, float cy, float w, float h) { return { cx - w * 0.5f, cy - h * 0.5f, w, h }; }

void glow (juce::Graphics& g, Pt c, float radius, juce::Colour col, float alpha)
{
    g.setGradientFill (juce::ColourGradient (col.withAlpha (alpha), c.x, c.y, col.withAlpha (0.0f), c.x + radius, c.y, true));
    g.fillEllipse (c.x - radius, c.y - radius, radius * 2.0f, radius * 2.0f);
}

/** The product name in the family's squared, extended stroke letters: T, U, K, A, L. Returns the width.
    The strokes are turned into an outline and filled (not stroked by the renderer), so every renderer draws the same corners. */
float drawProductName (juce::Graphics& g, const juce::String& name, float x, float y, float h, juce::Colour ink)
{
    const float w = 1.34f * h, t = 0.19f * h, r = 0.30f * h, gap = 0.30f * h, in = t * 0.5f;
    juce::Path all;
    float cx = x;
    for (auto ch : name)
    {
        juce::Path p;
        const float L = cx + in, R = cx + w - in, T = y + in, B = y + h - in, M = y + h * 0.5f;
        switch (ch)
        {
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
            default: break;
        }
        all.addPath (p);
        cx += w + gap;
    }
    juce::Path outline;
    juce::PathStrokeType (t, juce::PathStrokeType::mitered, juce::PathStrokeType::butt).createStrokedPath (outline, all);
    g.setColour (juce::Colours::black.withAlpha (0.35f));
    g.fillPath (outline, juce::AffineTransform::translation (0.0f, 1.2f));
    g.setColour (ink);
    g.fillPath (outline);
    return cx - gap - x;
}


struct KnobSpec { int slot, layout; const char *id, *name, *what; };
const KnobSpec kKnobs[] {
    { 0, 0, "threshold",     "THRESHOLD",  "The level where the hold begins. Lower holds more of the sound." },
    { 0, 1, "peakReduction", "REDUCTION",  "How hard the voice is levelled. One knob does the work of threshold and ratio." },
    { 0, 2, "threshold",     "THRESHOLD",  "How loud the key must be to press the duck." },
    { 1, 0, "ratio",         "RATIO",      "How firmly everything above the threshold is held." },
    { 1, 1, "ratio",         "RATIO",      "LA has its own: 3:1, or 12:1 with LIMIT on." },
    { 1, 2, "depth",         "DEPTH",      "How far the sound steps back on every beat." },
    { 2, -1, "scHpf",        "SC LOW CUT", "Keeps the lows from driving the compression. The sound itself is untouched." },
    { 3, 0, "attack",        "ATTACK",     "Slow lets the front of each hit through, fast catches it." },
    { 3, 1, "attack",        "ATTACK",     "LA sets its own: faster the harder it is pushed." },
    { 3, 2, "pumpNote",      "NOTE",       "How long the sound takes to come back, as a note of the song." },
    { 4, 0, "release",       "RELEASE",    "How soon it lets go. Short is punch, long is glue." },
    { 4, 1, "release",       "RELEASE",    "LA sets its own: the longer it works, the slower it lets go." },
    { 4, 2, "pumpShape",     "SHAPE",      "The curve of the way back." },
    { 5, -1, "drive",        "DRIVE",      "Output transformer. Thickens, the lows first." },
    { 6, -1, "makeup",       "MAKEUP",     "Level after the compression. With AUTO GAIN on it is a trim on top." },
    { 7, -1, "mix",          "MIX",        "The untouched sound alone at 0 %, the compressed one alone at 100 %." },
};
const char* const kKeyNames[3] { "GLUE", "LA", "PUMP" };
const char* const kKeyLines[4] { "Drum bus and mix bus. Holds the hits together and stays put between them.",
                                 "Vocals and bass. Levels slowly, and remembers how long it has worked.",
                                 "Steps back with the kick and returns on a note of the song.",
                                 "CORE: the plain engine, set by a saved project or by the host." };

/** The values printed round a knob, where they really are on its travel. */
std::vector<std::pair<float, const char*>> scaleOf (const juce::String& id)
{
    if (id == "threshold")     return { { -40, "-40" }, { -30, "-30" }, { -20, "-20" }, { -10, "-10" }, { 0, "0" } };
    if (id == "ratio")         return { { 1.5f, "1.5" }, { 2, "2" }, { 4, "4" }, { 10, "10" }, { 20, "20" } };
    if (id == "attack")        return { { 0.1f, "0.1" }, { 1, "1" }, { 3, "3" }, { 10, "10" }, { 30, "30" } };
    if (id == "release")       return { { 100, ".1" }, { 300, ".3" }, { 600, ".6" }, { 1200, "1.2" } };
    if (id == "peakReduction") return { { 0, "0" }, { 0.5f, "5" }, { 1, "10" } };
    if (id == "depth")         return { { 0, "0" }, { 12, "12" }, { 24, "24" } };
    if (id == "makeup")        return { { 0, "0" }, { 10, "10" }, { 20, "20" } };
    if (id == "scHpf")         return { { 0, "OFF" }, { 60, "60" }, { 150, "150" }, { 300, "300" } };
    if (id == "pumpNote")      return { { 0, "1/16" }, { 1, "1/8" }, { 2, "1/4" }, { 3, "1/2" } };
    if (id == "pumpShape")     return { { 0, "EXP" }, { 1, "LIN" }, { 2, "SWELL" } };
    return { { 0, "0" }, { 50, "50" }, { 100, "100" } };
}
} // namespace

//==============================================================================
TutkalLookAndFeel::TutkalLookAndFeel()
{
    setDefaultSansSerifTypeface (faces->regular);       // nothing on the panel asks the system for a font
    setColour (juce::PopupMenu::backgroundColourId, Theme::panelDeep);
    setColour (juce::PopupMenu::textColourId, Theme::ink);
}

//==============================================================================
Knob::Knob (TutkalAudioProcessor& p, int s, int l, const char* paramId, const char* n, const char* w, float x)
    : slot (s), layout (l), id (paramId), name (n), what (w), cx (x), stepped (id == "pumpNote" || id == "pumpShape"), proc (p)
{
    setSliderStyle (RotaryVerticalDrag);
    setTextBoxStyle (NoTextBox, false, 0, 0);
    setRotaryParameters (kStart, kEnd, true);
    setTitle (name);
    attachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (proc.apvts, id, *this);
    setDoubleClickReturnValue (false, 0.0);             // ours goes through a gesture, so it can be undone
    settle();
}

float Knob::angleOf (double p) const { return kStart + (kEnd - kStart) * (float) p; }
juce::String Knob::valueText() const { return tutkal::ptext::format (id, proc.apvts.getRawParameterValue (id)->load()); }

void Knob::resetToDefault()
{
    auto* q = proc.apvts.getParameter (id);
    if (isEnabled()) svl::setParamAsGesture (q, q->convertFrom0to1 (q->getDefaultValue()));
}

void Knob::mouseDown (const juce::MouseEvent& e)
{
    swallow = ! e.mods.isPopupMenu() && (e.mods.isAltDown() || e.mods.isCommandDown());
    if (swallow) { resetToDefault(); return; }
    setMouseDragSensitivity (e.mods.isShiftDown() ? 1250 : 250);
    juce::Slider::mouseDown (e);
}
void Knob::mouseDrag (const juce::MouseEvent& e) { if (! swallow) juce::Slider::mouseDrag (e); }
void Knob::mouseUp (const juce::MouseEvent& e)   { if (swallow) swallow = false; else juce::Slider::mouseUp (e); }

void Knob::settle() { shown = valueToProportionOfLength (getValue()); repaint(); }

void Knob::glide()
{
    const double to = valueToProportionOfLength (getValue());
    if (juce::exactlyEqual (shown, to)) return;
    if (isMouseButtonDown() || ! isShowing()) shown = to;
    else
    {
        const double step = juce::jmax (0.004, std::abs (to - shown) * 0.3);
        shown = std::abs (to - shown) <= step ? to : shown + (to > shown ? step : -step);
    }
    repaint();
}

void Knob::paint (juce::Graphics& g)
{
    const auto c = getLocalBounds().toFloat().getCentre();
    const float a = angleOf (shown), alpha = isEnabled() ? 1.0f : 0.3f;
    // Gold index, engraved into the cap and run onto the skirt.
    g.setColour (juce::Colours::black.withAlpha (0.55f * alpha));
    g.drawLine ({ polar (c, 8.0f, a).translated (0.0f, 0.8f), polar (c, 33.5f, a).translated (0.0f, 0.8f) }, 4.2f);
    g.setGradientFill (juce::ColourGradient (Theme::goldLight.withMultipliedAlpha (alpha), polar (c, 33.0f, a), Theme::gold.withMultipliedAlpha (alpha), polar (c, 8.0f, a), false));
    g.drawLine ({ polar (c, 8.0f, a), polar (c, 33.5f, a) }, 2.6f);
}

//==============================================================================
void ValueBox::paint (juce::Graphics& g)
{
    if (isEditing()) return;
    if (isMouseOver()) { g.setColour (juce::Colours::black.withAlpha (0.25f)); g.fillRoundedRectangle (getLocalBounds().toFloat(), 3.0f); }
    silk (g, knob.valueText(), Theme::legendEm (9.4f), getLocalBounds().toFloat(), juce::Justification::centred, 0.4f, Theme::goldLight.withAlpha (knob.isEnabled() ? 1.0f : 0.35f));
}

void ValueBox::beginEdit()
{
    if (isEditing() || ! knob.isEnabled()) return;
    if (field == nullptr)
    {
        field = std::make_unique<juce::TextEditor>();
        field->setJustification (juce::Justification::centred);
        field->setInputRestrictions (18);
        field->setBorder ({}); field->setIndents (0, 1);
        for (auto [id, c] : { std::pair (juce::TextEditor::backgroundColourId, Theme::screen), std::pair (juce::TextEditor::textColourId, Theme::lamp), std::pair (juce::TextEditor::highlightColourId, Theme::goldDark),
                              std::pair (juce::TextEditor::highlightedTextColourId, Theme::label), std::pair (juce::TextEditor::outlineColourId, Theme::goldDark), std::pair (juce::TextEditor::focusedOutlineColourId, Theme::gold) })
            field->setColour (id, c);
        field->setColour (juce::CaretComponent::caretColourId, Theme::lamp);
        field->setFont (Theme::legendEm (9.4f));
        field->onReturnKey = [this] { endEdit (true); };
        field->onEscapeKey = [this] { endEdit (false); };
        field->onFocusLost = [this] { endEdit (false); };
        addChildComponent (*field);
    }
    field->setText (knob.valueText(), false);
    field->setBounds (getLocalBounds());
    field->setVisible (true);
    field->grabKeyboardFocus();
    field->selectAll();
}

bool ValueBox::commitText (const juce::String& typed)
{
    auto* p = proc.apvts.getParameter (knob.id);
    float plain = 0.0f; int index = 0;
    if (knob.stepped) { if (! tutkal::ptext::parseChoice (knob.id, typed, index)) return false; plain = (float) index; }
    else if (! tutkal::ptext::parse (knob.id, typed, plain)) return false;
    const auto r = p->getNormalisableRange();
    svl::setParamAsGesture (p, juce::jlimit (r.start, r.end, plain));
    return true;
}

void ValueBox::endEdit (bool commit)
{
    if (! isEditing() || closing) return;
    closing = true;
    const auto typed = field->getText();
    field->setVisible (false);                          // hidden, not deleted: this runs inside the field's own callback
    if (commit) commitText (typed);
    closing = false;
    repaint();
    if (auto* ed = findParentComponentOfClass<TutkalEditor>()) ed->grabKeyboardFocus();
}

//==============================================================================
namespace
{
constexpr float kMaxGr = 20.0f, kSpan = 0.9076f;        // 52 degrees either side
constexpr float kFallS = 1.2f, kSettleS = 0.30f, kHoldMs = 1500.0f, kPetalScale = 1.45f;
float grShare (float db) { return db <= 0.0f ? 0.0f : std::pow (db / kMaxGr, 0.7f); }      // where a gain reduction stands on the dial and the screen: 2 dB a fifth, 10 dB three fifths
float dialAngle (float db) { return -kSpan + 2.0f * kSpan * juce::jmin (1.03f, grShare (db)); }
constexpr float kMarks[] { 0, 2, 4, 6, 8, 10, 15, 20 };

struct Petal { juce::Path body, shade, vein, stem, bead, hi; };
/** The tulip petal; centre at 0,0, tip outwards, one gold bead towards the pivot. */
const Petal& petal()
{
    static const Petal p = []
    {
        Petal c;
        auto& b = c.body;
        b.startNewSubPath (0, -6.4f); b.cubicTo (3.0f, -4.5f, 4.3f, -0.6f, 3.0f, 2.5f); b.cubicTo (2.2f, 4.3f, 0.9f, 5.1f, 0, 5.3f);
        b.cubicTo (-0.9f, 5.1f, -2.2f, 4.3f, -3.0f, 2.5f); b.cubicTo (-4.3f, -0.6f, -3.0f, -4.5f, 0, -6.4f); b.closeSubPath();
        c.vein.startNewSubPath (0, 4.6f); c.vein.lineTo (0, -3.4f);
        c.vein.startNewSubPath (-0.3f, 4.0f); c.vein.quadraticTo (-1.9f, 1.0f, -1.9f, -1.6f);
        c.vein.startNewSubPath (0.3f, 4.0f);  c.vein.quadraticTo (1.9f, 1.0f, 1.9f, -1.6f);
        c.shade.startNewSubPath (0, 4.5f); c.shade.cubicTo (2.2f, 3.8f, 2.9f, 1.6f, 2.0f, -0.4f); c.shade.cubicTo (1.2f, 0.8f, -1.2f, 0.8f, -2.0f, -0.4f);
        c.shade.cubicTo (-2.9f, 1.6f, -2.2f, 3.8f, 0, 4.5f); c.shade.closeSubPath();
        c.stem.startNewSubPath (0, 4.6f); c.stem.lineTo (0, 7.1f);
        c.bead.addEllipse (-1.45f, 5.65f, 2.9f, 2.9f); c.hi.addEllipse (-1.25f, 5.78f, 0.9f, 0.9f);
        return c;
    }();
    return p;
}
}

/** Hold at the peak for 1.5 s, then float down to the live needle; one small bounce on landing. A function of the clock, not of the ticks. */
void GrDial::movePetal (float gr, double now)
{
    const float dt = lastNowMs < 0.0 ? 0.0f : (float) juce::jlimit (0.0, 200.0, now - lastNowMs);
    lastNowMs = now;
    pose.sway = pose.bob = pose.rock = 0.0f; pose.alpha = pose.width = 1.0f;
    if (gr >= peak) { peak = gr; state = 0; holdUntilMs = now + kHoldMs; }
    else if (state == 0 && now >= holdUntilMs)
    {
        if (peak > 0.05f) { state = 1; fallStartMs = now; fallFrom = peak; } else peak = 0.0f;
    }
    const float to = juce::jmax (0.0f, juce::jmin (needle, fallFrom));
    if (state == 1)
    {
        const float s = (float) ((now - fallStartMs) * 0.001), t = s / kFallS;
        if (t >= 1.0f)
        {
            if (to < 0.05f) { peak = 0.0f; state = 0; holdUntilMs = now; } else { peak = to; state = 2; settleStartMs = now; }
        }
        else
        {
            peak = fallFrom + (to - fallFrom) * (1.0f - (1.0f - t) * (1.0f - t));
            const float env = std::sin (kPi * t), w = 2.0f * kPi * 1.6f * s, cs = std::cos (2.0f * kPi * t);
            pose.sway = 3.0f * std::sin (w) * env; pose.rock = 0.21f * std::sin (w + 1.2f) * env; pose.bob = std::sin (2.0f * w + 0.5f) * env;
            pose.width = (cs < 0.0f ? -1.0f : 1.0f) * juce::jmax (0.3f, std::abs (cs));
            pose.alpha = 1.0f - juce::jlimit (0.0f, 1.0f, (t - 0.75f) * 4.0f) * juce::jlimit (0.0f, 1.0f, 1.0f - to / 0.3f);
        }
    }
    if (state == 2)
    {
        const float u = (float) ((now - settleStartMs) / (1000.0 * kSettleS));
        if (u >= 1.0f) { peak = to; state = 0; holdUntilMs = now + kHoldMs; }
        else { const float h = std::sin (kPi * u) * (1.0f - u); peak = to + 0.45f * h; pose.bob = 2.2f * h; }
    }
    const float rest = state != 1 || (now - fallStartMs) * 0.001 > kFallS - 0.2 ? 1.0f : 0.0f;
    pose.nudge += juce::jlimit (-dt / 150.0f, dt / 150.0f, rest - pose.nudge);
}

void GrDial::tick()
{
    const float gr = juce::jlimit (0.0f, 40.0f, proc.getGainReductionDb());
    needle += (gr - needle) * 0.40f;                    // 99 % in 300 ms
    if (needle < 0.005f) needle = 0.0f;
    held += (juce::jmin (proc.heldDb(), 40.0f) - held) * 0.15f;
    if (held < 0.02f) held = 0.0f;
    movePetal (gr, snapshotClockMs >= 0.0 ? snapshotClockMs : juce::Time::getMillisecondCounterHiRes());
    if (std::abs (needle - drawnNeedle) > 0.02f || std::abs (held - drawnHeld) > 0.03f || std::abs (peak - drawnPeak) > 0.02f || state != 0 || pose.nudge < 0.999f) { drawnNeedle = needle; drawnHeld = held; drawnPeak = peak; repaint(); }
}

void Layer::draw (juce::Graphics& g, juce::Rectangle<float> where)
{
    const float scale = juce::jlimit (0.5f, 4.0f, g.getInternalContext().getPhysicalPixelScaleFactor());
    const int w = juce::roundToInt (where.getWidth() * scale), h = juce::roundToInt (where.getHeight() * scale);
    if (fitted.getWidth() != w || fitted.getHeight() != h) fitted = source.getWidth() == w && source.getHeight() == h ? source : source.rescaled (w, h, juce::Graphics::highResamplingQuality);
    g.setOpacity (1.0f);
    g.drawImageTransformed (fitted, juce::AffineTransform::scale (where.getWidth() / (float) w, where.getHeight() / (float) h).translated (where.getPosition()));
}

GrDial::GrDial (TutkalAudioProcessor& p) : proc (p)
{
    setInterceptsMouseClicks (false, false);
    card.source = juce::ImageCache::getFromMemory (BinaryData::meter_jpg, BinaryData::meter_jpgSize);
    front.source = juce::ImageCache::getFromMemory (BinaryData::meter_over_png, BinaryData::meter_over_pngSize);
}

void GrDial::paint (juce::Graphics& g)
{
    const auto b = getLocalBounds().toFloat();
    juce::Path hole; hole.addRoundedRectangle (b, 20.0f);
    juce::Graphics::ScopedSaveState keep (g);
    g.reduceClipRegion (hole);
    card.draw (g, b);

    // Printed on the card.
    const float R = 162.0f;                             // the pivot sits behind the shield
    const Pt c (b.getCentreX(), b.getY() + 211.0f);
    const auto inkc = rgb (38, 31, 24, 235), red = rgb (178, 44, 30);
    auto ring = [&] (float r, float from, float to, float w, juce::Colour col)
    {
        juce::Path p; p.addCentredArc (c.x, c.y, r, r, 0, dialAngle (from), dialAngle (to), true);
        g.setColour (col); g.strokePath (p, juce::PathStrokeType (w));
    };
    ring (R, 0, 10, 1.5f, inkc);
    ring (R + 1.6f, 10, kMaxGr, 4.6f, red.withAlpha (0.9f));
    for (int d = 0; d <= 20; ++d)
    {
        const bool major = std::find (std::begin (kMarks), std::end (kMarks), (float) d) != std::end (kMarks);
        const float a = dialAngle ((float) d);
        const auto col = d > 10 ? red : inkc;
        g.setColour (col);
        g.drawLine ({ polar (c, R, a), polar (c, R + (major ? 10.0f : 6.0f), a) }, major ? 1.7f : 0.9f);
        const auto t = polar (c, R + 19.0f, a);
        if (major) silk (g, juce::String (d), Theme::legendEm (11.0f), around (t.x, t.y, 30, 14), juce::Justification::centred, 0, col);
    }
    silk (g, "GAIN REDUCTION", Theme::legendEm (9.0f), around (c.x + 1.0f, b.getY() + 94, 220, 14), juce::Justification::centred, 2.0f, inkc);
    silk (g, "dB", Theme::legendEm (13.0f), around (c.x, b.getY() + 111, 60, 18), juce::Justification::centred, 0.4f, inkc);
    // No explanation on the face: a real meter carries only its scale and unit; what the brass hand means is in "?" (THE DIAL).

    if (peak > 0.05f)
    {
        // On the number ring; at rest it steps into the gap between two numbers, never over one.
        const float rc = R + 19.0f, p = juce::jmin (peak, kMaxGr), pa = dialAngle (p);
        float at = pa;
        for (const float m : kMarks) if (const float d = pa - dialAngle (m), clear = ((m < 10.0f ? 6.5f : 10.0f) + 3.7f * kPetalScale) / rc; std::abs (d) < clear) at = dialAngle (m) + (m <= 0.0f || (d >= 0.0f && m < kMaxGr) ? clear : -clear);
        const float a = pa + (at - pa) * pose.nudge;
        auto q = polar (c, rc, a);
        q.x += std::cos (a) * pose.sway + std::sin (a) * pose.bob; q.y += std::sin (a) * pose.sway - std::cos (a) * pose.bob;
        const auto& f = petal();
        const auto leaf = juce::AffineTransform::scale (pose.width * kPetalScale, kPetalScale).rotated (a + pose.rock).translated (q), bead = juce::AffineTransform::scale (kPetalScale).rotated (a + pose.rock).translated (q);
        g.setColour (juce::Colours::black.withAlpha (0.2f * pose.alpha)); g.fillPath (f.body, leaf.translated (0.5f, 0.9f)); g.fillPath (f.bead, bead.translated (0.5f, 0.9f));
        g.setColour (red.withAlpha (pose.alpha)); g.fillPath (f.body, leaf);
        g.setColour (red.darker (0.4f).withAlpha (0.75f * pose.alpha)); g.fillPath (f.shade, leaf);
        g.setColour (Theme::goldLight.withAlpha (0.9f * pose.alpha)); g.strokePath (f.vein, juce::PathStrokeType (0.4f), leaf);
        g.setColour (Theme::gold.withAlpha (pose.alpha)); g.strokePath (f.body, juce::PathStrokeType (0.65f), leaf); g.strokePath (f.stem, juce::PathStrokeType (0.6f), bead); g.fillPath (f.bead, bead);
        g.setColour (juce::Colours::white.withAlpha (0.85f * pose.alpha)); g.fillPath (f.hi, bead);
    }
    // Two hands, each at its own height over the card: the higher one throws the wider, softer shadow.
    auto hand = [&] (float db, float reach, float root, float tip, float lift, juce::Colour dark, juce::Colour light)
    {
        const float a = dialAngle (db);
        auto blade = [&] (Pt o, float grow)
        {
            const Pt side (std::cos (a), std::sin (a)), end = polar (o, reach, a);
            juce::Path p; p.startNewSubPath (o - side * (root + grow)); p.lineTo (end - side * (tip + grow)); p.lineTo (end + side * (tip + grow)); p.lineTo (o + side * (root + grow)); p.closeSubPath();
            return p;
        };
        for (int i = 0; i < 6; ++i) { g.setColour (rgb (30, 16, 4).withAlpha (0.075f)); g.fillPath (blade (c.translated (lift, lift * 1.5f), (float) i * lift * 0.14f)); }
        const Pt side (std::cos (a), std::sin (a)), mid = polar (c, reach * 0.7f, a);
        g.setGradientFill (juce::ColourGradient (light, mid - side * root, dark, mid + side * root, false));
        g.fillPath (blade (c, 0.0f));
    };
    hand (held, R - 6.0f, 1.9f, 0.9f, 1.6f, rgb (120, 80, 22), rgb (226, 180, 92));
    hand (needle, R + 8.0f, 1.8f, 0.45f, 3.4f, rgb (10, 10, 10), rgb (74, 72, 68));
    front.draw (g, b);
}

//==============================================================================
void History::tick()
{
    const auto n = proc.historyCount.load (std::memory_order_acquire);
    digits += (juce::jlimit (0.0f, 60.0f, proc.getGainReductionDb()) - digits) * 0.25f;
    if (digits < 0.02f) digits = 0.0f;
    juce::String key; key << proc.apvts.getRawParameterValue ("threshold")->load() << ' ' << proc.apvts.getRawParameterValue ("voicing")->load() << ' ' << juce::roundToInt (digits * 10.0f) << ' ' << scheme.restKey();
    if (scheme.open()) { lastKey = {}; repaint(); }
    else if (n != seen || key != lastKey) { seen = n; lastKey = key; repaint(); }
}

History::History (TutkalAudioProcessor& p, Scheme& s) : proc (p), scheme (s)
{
    setInterceptsMouseClicks (false, false);
    front.source = juce::ImageCache::getFromMemory (BinaryData::screen_over_png, BinaryData::screen_over_pngSize);
}

/** The window on the circuit, and beside it the name and the value of what is being turned. */
void History::paintPart (juce::Graphics& g, juce::Rectangle<float> b)
{
    const juce::Rectangle<float> view (b.getX() + 11.0f, b.getY() + 12.0f, Scheme::kW, Scheme::kH);
    scheme.plain = juce::Component::getApproximateScaleFactorForComponent (this) < Scheme::kPlainBelow;
    {
        const juce::Graphics::ScopedSaveState keep (g);
        g.reduceClipRegion (view.getSmallestIntegerContainer());
        g.addTransform (juce::AffineTransform::translation (view.getPosition() - scheme.eye()));
        scheme.paintWires (g);
        for (int c = 0; c < Scheme::numCells; ++c)
        {
            const auto o = Scheme::at (c);
            if (! juce::Rectangle<float> (scheme.eye().x, scheme.eye().y, Scheme::kW, Scheme::kH).intersects (juce::Rectangle<float> (o.x, o.y, Scheme::kW, Scheme::kH))) continue;
            const juce::Graphics::ScopedSaveState one (g); g.addTransform (juce::AffineTransform::translation (o)); scheme.paintCell (g, c);
        }
    }
    const float x = b.getRight() - 48.5f; const auto value = scheme.focusValue();
    Scheme::word (g, scheme.nameOf (scheme.focusId()), 8.0f, x, b.getY() + 21.0f, 0.75f);
    for (float a : { 0.18f, 1.0f }) Scheme::word (g, value, value.length() > 7 ? 12.0f : 14.0f, x + (a < 1.0f ? 0.6f : 0.0f), b.getY() + 39.0f, a);
}

void History::paint (juce::Graphics& g)
{
    const auto b = getLocalBounds().toFloat();
    juce::Path hole; hole.addRoundedRectangle (b, 5.0f);
    juce::Graphics::ScopedSaveState keep (g);
    g.reduceClipRegion (hole);
    g.setGradientFill (juce::ColourGradient (juce::Colour (0xff083B33), b.getX() + 90.0f, b.getCentreY(), Theme::screen, b.getX() - 30.0f, b.getY() - 30.0f, true));
    g.fillRect (b);

    if (scheme.open())
    {
        paintPart (g, b);
        g.setColour (juce::Colours::black.withAlpha (0.13f));
        for (float y = b.getY(); y < b.getBottom(); y += 3.0f) g.fillRect (b.getX(), y, b.getWidth(), 1.0f);
        front.draw (g, b);
        return;
    }
    scheme.plain = juce::Component::getApproximateScaleFactorForComponent (this) < Scheme::kPlainBelow;
    scheme.paintRest (g, { b.getX() + 13.0f, b.getY() + 9.0f, 226.0f, 52.0f });
    g.setColour (juce::Colours::black.withAlpha (0.13f));
    for (float y = b.getY(); y < b.getBottom(); y += 3.0f) g.fillRect (b.getX(), y, b.getWidth(), 1.0f);

    // Three lit figures, the unlit segments just visible behind them.
    static const uint8_t seg[10] = { 0x3f, 0x06, 0x5b, 0x4f, 0x66, 0x6d, 0x7d, 0x07, 0x7f, 0x6f };                 // gfedcba, as KUBBE's
    const float cw = 13.0f, hh = 11.5f, t = 2.9f, slant = 0.12f; const auto on = juce::Colour (0xff6FF5DC);
    const int value = juce::jlimit (0, 999, juce::roundToInt (digits * 10.0f)); const int figure[3] { value / 100, value / 10 % 10, value % 10 };
    for (int i = 0; i < 3; ++i)
    {
        const float cx = b.getX() + 174.0f + (float) i * 21.0f, cy = b.getY() + (scheme.plain ? 15.0f : 9.5f);
        const uint8_t lit = i == 0 && figure[0] == 0 ? 0 : seg[figure[i]];
        const Pt ends[7][2] { { { 0, 0 }, { cw, 0 } }, { { cw, 0 }, { cw, hh } }, { { cw, hh }, { cw, 2 * hh } }, { { 0, 2 * hh }, { cw, 2 * hh } }, { { 0, hh }, { 0, 2 * hh } }, { { 0, 0 }, { 0, hh } }, { { 0, hh }, { cw, hh } } };
        for (int s = 0; s < 7; ++s)
        {
            auto map = [&] (Pt p) { return Pt (cx + p.x + (2.0f * hh - p.y) * slant, cy + p.y); };
            const auto from = map (ends[s][0]), to = map (ends[s][1]); const auto dir = (to - from) / from.getDistanceFrom (to); const Pt side (-dir.y * t * 0.5f, dir.x * t * 0.5f);
            const auto f = from + dir * (t * 0.9f), e = to - dir * (t * 0.9f);
            juce::Path p; p.startNewSubPath (f - dir * (t * 0.5f)); p.lineTo (f + side); p.lineTo (e + side); p.lineTo (e + dir * (t * 0.5f)); p.lineTo (e - side); p.lineTo (f - side); p.closeSubPath();
            const bool glows = (lit >> s) & 1;
            if (glows) { g.setColour (on.withAlpha (0.08f)); g.strokePath (p, juce::PathStrokeType (6.0f)); g.setColour (on.withAlpha (0.18f)); g.strokePath (p, juce::PathStrokeType (2.6f)); }
            g.setColour (glows ? on : on.withAlpha (0.07f)); g.fillPath (p);
        }
        g.setColour (i == 1 ? on : on.withAlpha (0.07f)); g.fillEllipse (cx + cw + 2.6f, cy + 2.0f * hh - 1.8f, 3.4f, 3.4f);
    }
    if (scheme.plain) silk (g, "dB DOWN", Theme::monoEm (11.0f), { b.getX() + 166.0f, b.getY() + 46.0f, 74.0f, 13.0f }, juce::Justification::centred, 0, on.withAlpha (0.9f));
    else silk (g, "dB DOWN", Theme::monoEm (8.0f), { b.getX() + 170.0f, b.getY() + 37.5f, 66.0f, 10.0f }, juce::Justification::centred, 0, on.withAlpha (0.8f));
    front.draw (g, b);
}

//==============================================================================
CircuitTube::CircuitTube (Scheme& s) : scheme (s)
{
    setMouseCursor (juce::MouseCursor::PointingHandCursor);
    front.source = juce::ImageCache::getFromMemory (BinaryData::tube_over_png, BinaryData::tube_over_pngSize);
}

void CircuitTube::paint (juce::Graphics& g)
{
    const auto b = getLocalBounds().toFloat(), hole = b.reduced (13.0f);
    scheme.plain = juce::Component::getApproximateScaleFactorForComponent (this) < Scheme::kPlainBelow;
    {
        const juce::Graphics::ScopedSaveState keep (g);
        juce::Path h; h.addRoundedRectangle (hole, 19.0f); g.reduceClipRegion (h);
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xff083B33), b.getCentreX(), b.getCentreY(), Theme::screen, b.getX(), b.getY() - 60.0f, true)); g.fillRect (b);
        const float s = 1.04f;
        const juce::Graphics::ScopedSaveState k2 (g);
        g.addTransform (juce::AffineTransform::scale (s).translated (b.getCentreX() - s * Scheme::kSheetW * 0.5f, b.getCentreY() - s * (Scheme::kSheetH - 12.0f) * 0.5f));
        scheme.paintSheet (g);
    }
    front.draw (g, b);
}

void Panel::circuitChanged() { dial.setVisible (! circuit.isVisible()); history.setVisible (! circuit.isVisible()); }

//==============================================================================
Panel::Panel (TutkalAudioProcessor& p) : proc (p), scheme (p), dial (p), history (p, scheme), circuit (scheme)
{
    off = juce::ImageCache::getFromMemory (BinaryData::panel_jpg, BinaryData::panel_jpgSize);
    on = juce::ImageCache::getFromMemory (BinaryData::panel_on_jpg, BinaryData::panel_on_jpgSize);
    mark = juce::ImageCache::getFromMemory (BinaryData::mark_cream_png, BinaryData::mark_cream_pngSize);
    setOpaque (true);
    addAndMakeVisible (dial);
    addAndMakeVisible (history);
    for (int i = 0; i < 3; ++i)
    {
        keys.push_back (std::make_unique<Spot> (kKeyNames[i], kKeyLines[i]));
        keys.back()->onClick = [this, i] { svl::setParamAsGesture (proc.apvts.getParameter ("voicing"), (float) i); };   // one click = one undo step
        addAndMakeVisible (*keys.back());
    }
    for (int i = 0; i < 4; ++i)
    {
        switches.push_back (std::make_unique<Spot> ("", ""));
        switches.back()->onClick = [this, i] { const auto id = switchParam (i); svl::setParamAsGesture (proc.apvts.getParameter (id), param (id) > 0.5f ? 0.0f : 1.0f); };
        addAndMakeVisible (*switches.back());
    }
    for (auto& k : kKnobs)
    {
        knobs.push_back (std::make_unique<Knob> (proc, k.slot, k.layout, k.id, k.name, k.what, kKnobX[k.slot]));
        boxes.push_back (std::make_unique<ValueBox> (proc, *knobs.back()));
        addChildComponent (*knobs.back());
        addChildComponent (*boxes.back());
    }
    helpSpot.onClick = [this] { setHelp (! help); };
    addAndMakeVisible (helpSpot);
    screenSpot.onClick = [this] { showCircuit (true); };
    addAndMakeVisible (screenSpot);
    addChildComponent (circuit);
    circuit.onChange = [this] { circuitChanged(); };
    addAndMakeVisible (markLink);
    notice.setStyle ({ Theme::legendEm (8.0f), Theme::ink, Theme::gold, Theme::panelDeep, Theme::gold.withAlpha (0.4f), 1.0f, 300.0f });
    addChildComponent (notice);
    setSize (kW, kH);
    tick();
}

int Panel::voicing() const { return juce::jlimit (0, 3, juce::roundToInt (param ("voicing"))); }

juce::String Panel::switchParam (int i) const
{
    const char* first[3] { "autoRelease", "limit", "pumpClock" };
    const char* rest[3] { "autoGain", "ext", "in" };
    return i == 0 ? first[layoutNow()] : rest[i - 1];
}

bool Panel::switchWorks (int i) const { return ! (i == 2 && layoutNow() == 2 && param ("pumpClock") > 0.5f); }
bool Panel::keyLive() const { return proc.isSidechainConnected() && (param ("ext") > 0.5f || proc.isKeyHeard()); }

Knob* Panel::findKnob (const juce::String& id) const { for (auto& k : knobs) if (k->id == id && k->isVisible()) return k.get(); return nullptr; }
ValueBox* Panel::findBox (const juce::String& id) const { for (auto& b : boxes) if (b->owner().id == id && b->isVisible()) return b.get(); return nullptr; }

void Panel::showLayout()
{
    layout = layoutNow();
    for (size_t i = 0; i < knobs.size(); ++i)
    {
        const bool here = knobs[i]->layout < 0 || knobs[i]->layout == layout;
        if (! here && boxes[i]->isEditing()) boxes[i]->endEdit (false);
        if (here && ! knobs[i]->isVisible())
            knobs[i]->settle();
        knobs[i]->setVisible (here); boxes[i]->setVisible (here);
    }
    const char* n[3] { "AUTO RELEASE", "LIMIT", "CLOCK" };
    const char* w[3] { "Lets go fast after one hit, slowly after a long squeeze.", "Harder: 12:1 instead of 3:1.", "The host's beat is the kick. No sidechain needed, works while the song plays." };
    switches[0]->setName (n[layout]); switches[0]->what = w[layout];
    switches[1]->setName ("AUTO GAIN"); switches[1]->what = "Brings the compressed sound back to the loudness it came in with.";
    switches[2]->setName ("KEY"); switches[2]->what = "Up: listens to the sidechain only. Down: does so by itself once one plays.";
    switches[3]->setName ("IN"); switches[3]->what = "Down: the sound passes untouched.";
    repaint();
}

void Panel::hover (juce::Component* c)
{
    if (auto* b = dynamic_cast<ValueBox*> (c)) c = &b->owner();
    if (dynamic_cast<Knob*> (c) == nullptr && dynamic_cast<Spot*> (c) == nullptr) c = nullptr;
    if (c != hovered) { hovered = c; repaint (kEar, (int) kFootY - 10, kW - 2 * kEar, 20); }
}

void Panel::paintScale (juce::Graphics& g, const Knob& k) const
{
    const Pt c (k.cx, kKnobY);
    const float r = 35.0f;
    const auto col = Theme::ink.withAlpha (k.isEnabled() ? 0.9f : 0.3f);
    g.setColour (col);
    if (! k.stepped)
        for (int i = 0; i <= 10; ++i) { const float a = k.angleOf (i / 10.0); g.drawLine ({ polar (c, r + 3, a), polar (c, r + 6, a) }, 0.9f); }
    for (auto& [value, text] : scaleOf (k.id))
    {
        const float a = k.angleOf (const_cast<Knob&> (k).valueToProportionOfLength (value));
        const bool at = k.stepped && juce::roundToInt (k.getValue()) == juce::roundToInt (value);
        g.setColour (at ? Theme::goldLight : col);
        g.drawLine ({ polar (c, r + 3, a), polar (c, r + 8.5f, a) }, 1.6f);
        const auto t = polar (c, r + 15.0f + 2.2f * (float) (std::strlen (text) - 1) * std::abs (std::sin (a)), a);   // a wide label steps aside, not up
        silk (g, text, Theme::legendEm (7.6f), around (t.x, t.y, 44, 12), juce::Justification::centred, 0, at ? Theme::goldLight : col);
    }
}

void Panel::paint (juce::Graphics& g)
{
    // The pictures are brought to the size of this screen once and copied from then on.
    const float scale = juce::jlimit (0.5f, 4.0f, g.getInternalContext().getPhysicalPixelScaleFactor());
    if (! juce::exactlyEqual (scale, scaledFor))
    {
        scaledFor = scale;
        const int w = juce::roundToInt ((float) kW * scale), h = juce::roundToInt ((float) kH * scale);
        auto fit = [&] (const juce::Image& i) { return i.getWidth() == w ? i : i.rescaled (w, h, juce::Graphics::highResamplingQuality); };
        scaledOff = fit (off); scaledOn = fit (on);
    }
    const auto toPanel = juce::AffineTransform::scale ((float) kW / (float) scaledOff.getWidth(), (float) kH / (float) scaledOff.getHeight());
    g.drawImageTransformed (scaledOff, toPanel);
    auto lit = [&] (juce::Rectangle<int> r) { const juce::Graphics::ScopedSaveState keep (g); if (g.reduceClipRegion (r)) { g.setOpacity (1.0f); g.drawImageTransformed (scaledOn, toPanel); } };

    const int v = voicing();
    if (v < 3) { glow (g, { kKeyX[v], 150 }, 66, Theme::lamp, 0.20f); lit ({ (int) kKeyX[v] - 41, 116, 82, 68 }); }
    drawProductName (g, "TUTKAL", 60, 38, 26, Theme::ink);

    auto bracket = [&] (float x1, float x2, float y, const juce::String& text)
    {
        const auto f = Theme::legendEm (7.8f);
        const float tw = juce::GlyphArrangement::getStringWidth (f, text) + 2.2f * (float) text.length() + 12.0f, m = (x1 + x2) * 0.5f;
        g.setColour (Theme::ink.withAlpha (0.6f));
        g.drawLine (x1, y, m - tw * 0.5f, y); g.drawLine (m + tw * 0.5f, y, x2, y); g.drawLine (x1, y, x1, y + 5); g.drawLine (x2, y, x2, y + 5);
        silk (g, text, f, around (m + 1.1f, y, tw + 8, 14), juce::Justification::centred, 2.2f, Theme::ink);
    };
    bracket (60, 320, 101, "VOICING");
    for (int i = 0; i < 3; ++i) silk (g, kKeyNames[i], Theme::legendEm (11.0f), around (kKeyX[i], 150, 72, 16), juce::Justification::centred, 1.4f, Theme::panelDeep.withAlpha (i == v ? 1.0f : 0.85f));
    g.setColour (Theme::ink.withAlpha (0.85f)); g.setFont (Theme::fineEm (9.6f));
    g.drawFittedText (kKeyLines[v], 60, 193, 262, 32, juce::Justification::topLeft, 2, 1.0f);

    bracket (62, 400, 266, layout == 2 ? "PUMP" : layout == 1 ? "LEVELLER" : "DETECTOR");
    bracket (452, 672, 266, layout == 2 ? "THE WAY BACK" : "TIMING");
    bracket (724, 1062, 266, "OUTPUT");
    for (auto& k : knobs)
        if (k->isVisible())
        {
            paintScale (g, *k);
            silk (g, k->name, Theme::legendEm (8.7f), around (k->cx + 0.8f, kNameY, 112, 14), juce::Justification::centred, 1.6f, Theme::ink.withAlpha (k->isEnabled() ? 1.0f : 0.35f));
        }

    for (int i = 0; i < 4; ++i)
    {
        const bool up = param (switchParam (i)) > 0.5f, works = switchWorks (i), lamp = works && (i == 2 ? keyLive() : up);
        const int x = (int) kSwitchX[i];
        if (up) lit ({ x - 24, 145, 48, 74 });
        if (lamp) { lit ({ x - 12, 124, 24, 21 }); glow (g, { kSwitchX[i], 136 }, 19, Theme::lamp, 0.45f); }
        const float a = works ? 1.0f : 0.35f;
        silk (g, switches[(size_t) i]->getName(), Theme::legendEm (6.9f), around (kSwitchX[i] + 0.2f, 226, 70, 12), juce::Justification::centred, 0.4f, Theme::ink.withAlpha (a));
        silk (g, "ON", Theme::legendEm (6.4f), { kSwitchX[i] + 15, 151, 22, 10 }, juce::Justification::left, 0, Theme::ink.withAlpha (0.75f * a));
        silk (g, i == 2 ? "AUTO" : "OFF", Theme::legendEm (6.4f), { kSwitchX[i] + 11, 198, 26, 10 }, juce::Justification::left, 0, Theme::ink.withAlpha (0.75f * a));
    }

    // Bottom left: what the pointer rests on.
    juce::String head, text;
    if (auto* k = dynamic_cast<Knob*> (hovered)) { head = k->name + "  " + k->valueText(); text = k->what; }
    else if (auto* b = dynamic_cast<Spot*> (hovered)) { head = b->getName(); text = b->what; }
    if (head.isNotEmpty())
    {
        const auto f = Theme::legendEm (8.6f);
        const float w = juce::GlyphArrangement::getStringWidth (f, head) + 0.5f * (float) head.length() + 12.0f;
        silk (g, head, f, { 60, kFootY - 7, w, 14 }, juce::Justification::centredLeft, 0.5f, Theme::goldLight);
        silk (g, text, Theme::fineEm (9.0f), { 60 + w, kFootY - 7, 600 - w, 14 }, juce::Justification::centredLeft, 0, Theme::ink);
    }
    g.setColour (help ? Theme::goldLight : Theme::ink.withAlpha (0.8f));
    g.drawEllipse (around (kHelpX, 422, 16, 16), 1.1f);
    silk (g, "?", Theme::legendEm (9.0f), around (kHelpX + 0.3f, 422.3f, 16, 16), juce::Justification::centred, 0, help ? Theme::goldLight : Theme::ink.withAlpha (0.8f));
    g.setOpacity (0.8f);
    g.drawImage (mark, markArea(), juce::RectanglePlacement::centred);
    g.setOpacity (1.0f);
}

void Panel::paintOverChildren (juce::Graphics& g)
{
    if (! help) return;
    g.fillAll (juce::Colours::black.withAlpha (0.5f));
    auto note = [&g] (float x, float y, float w, const juce::String& head, const juce::String& text)
    {
        juce::AttributedString a;
        a.append (head + "\n", Theme::legendEm (9.8f), Theme::goldLight);
        a.append (text, Theme::fineEm (9.8f), Theme::ink);
        juce::TextLayout t; t.createLayout (a, w - 24.0f);
        const juce::Rectangle<float> box (x, y, w, t.getHeight() + 18.0f);
        g.setColour (Theme::panelDeep); g.fillRoundedRectangle (box, 5.0f);
        g.setColour (Theme::gold); g.drawRoundedRectangle (box, 5.0f, 1.0f);
        t.draw (g, box.reduced (12.0f, 9.0f));
    };
    note (56, 112, 268, "VOICING", "Three compressors in one. The knobs below follow the one that is lit; what it does not use stands dim.");
    note (400, 84, 310, "THE DIAL", "The black hand is the gain reduction now. The brass hand is the part that stays down between the hits: that is the glue. The petal keeps the highest reading for a moment.");
    note (786, 30, 284, "THE SCREEN", "Turn a knob and its part of the circuit is drawn here, live. At rest: the last five seconds and the compression. Click it for the whole circuit.");
    note (786, 124, 284, "THE SWITCHES", "AUTO GAIN keeps the loudness, so you judge the sound and not the level. KEY is for a sidechain. IN down is bypass.");
    const char* first[3] { "THRESHOLD says where. RATIO how firmly: more of it always holds more. SC LOW CUT keeps the kick from pulling everything down.",
                           "REDUCTION is all it needs. SC LOW CUT keeps the lows from pulling everything down.",
                           "DEPTH is how far it steps back. THRESHOLD is for a key; with CLOCK on it is not needed." };
    const char* second[3] { "Slow ATTACK keeps the punch. RELEASE is yours when AUTO RELEASE is off.", "LA sets its own timing.", "NOTE is how long it takes, SHAPE how it moves." };
    note (62, 288, 338, layout == 2 ? "PUMP" : layout == 1 ? "LEVELLER" : "DETECTOR", first[layout]);
    note (412, 288, 296, layout == 2 ? "THE WAY BACK" : "TIMING", second[layout]);
    note (720, 288, 346, "OUTPUT", "DRIVE thickens, MAKEUP lifts, MIX blends the untouched sound back in. Double-click a knob for its default, a value to type one.");
}

juce::Rectangle<float> Panel::markArea()
{
    const float right = (float) kW - (float) kEar - 20.0f;
    return { right - 26.0f, (float) kH - 28.0f, 26.0f, 20.0f };
}

void Panel::resized()
{
    markLink.setBounds (markArea().toNearestInt());
    notice.setBounds (672, kH - 27, 330, 20);           // right of the hover line, clear of "?" and the icon
    for (int i = 0; i < 3; ++i) keys[(size_t) i]->setBounds ((int) kKeyX[i] - 41, 116, 82, 68);
    for (int i = 0; i < 4; ++i) switches[(size_t) i]->setBounds ((int) kSwitchX[i] - 33, 124, 66, 110);
    dial.setBounds (354, 36, 402, 186);
    history.setBounds (801, 33, 254, 70);
    screenSpot.setBounds (history.getBounds());
    circuit.setBounds (44, 14, 1032, 228);
    helpSpot.setBounds ((int) kHelpX - 11, 411, 22, 22);
    for (size_t i = 0; i < knobs.size(); ++i)
    {
        knobs[i]->setBounds (juce::Rectangle<int> (76, 76).withCentre ({ (int) knobs[i]->cx, (int) kKnobY }));
        boxes[i]->setBounds (juce::Rectangle<int> (72, 15).withCentre ({ (int) knobs[i]->cx, (int) kValueY }));
    }
}

void Panel::settle() { tick(); for (auto& k : knobs) k->settle(); repaint(); }

void Panel::tick()
{
    if (layoutNow() != layout) showLayout();
    const bool clock = layout == 2 && param ("pumpClock") > 0.5f;
    for (auto& k : knobs)
    {
        bool works = true;
        if (k->slot == 0 || k->slot == 2) works = ! clock;
        else if (layout == 1 && (k->slot == 1 || k->slot == 3 || k->slot == 4)) works = false;
        else if (layout == 0 && k->slot == 4) works = param ("autoRelease") < 0.5f;
        k->setEnabled (works);
        k->glide();
    }
    juce::String held;
    for (auto& k : knobs) if (k->isVisible() && k->isEnabled() && k->isMouseButtonDown()) held = k->id;
    scheme.tick (held);
    dial.tick();
    history.tick();
    if (circuit.isVisible()) circuit.repaint();

    juce::String look, values;
    look << voicing() << (keyLive() ? 1 : 0) << (help ? 1 : 0);
    for (int i = 0; i < 4; ++i) look << (param (switchParam (i)) > 0.5f ? 1 : 0);
    for (auto& k : knobs) { look << (k->isEnabled() ? 1 : 0); if (k->stepped) look << k->getValue(); values << ' ' << k->valueText(); }
    if (look != lastLook) repaint();
    else if (values != lastValues) { for (auto& b : boxes) b->repaint(); if (hovered != nullptr) repaint (kEar, (int) kFootY - 10, 660, 20); }
    lastLook = look; lastValues = values;
}

//==============================================================================
TutkalEditor::TutkalEditor (TutkalAudioProcessor& p) : AudioProcessorEditor (&p), proc (p), panel (p)
{
    const int width = juce::jlimit (800, 2400, proc.editorWidth.load());   // read before resized() writes it back
    setLookAndFeel (&lnf);
    setWantsKeyboardFocus (true);
    addMouseListener (this, true);
    addAndMakeVisible (panel);
    setResizable (true, true);
    setResizeLimits (800, 314, 2400, 943);
    if (auto* c = getConstrainer()) c->setFixedAspectRatio ((double) Panel::kW / (double) Panel::kH);
    setSize (width, juce::roundToInt ((float) width * (float) Panel::kH / (float) Panel::kW));
    startTimerHz (30);
}

TutkalEditor::~TutkalEditor() { stopTimer(); setLookAndFeel (nullptr); }

bool TutkalEditor::keyPressed (const juce::KeyPress& key)
{
    if (panel.helpOpen() && key == juce::KeyPress::escapeKey) { panel.setHelp (false); return true; }
    if (panel.circuitOpen() && key == juce::KeyPress::escapeKey) { panel.showCircuit (false); return true; }
    return svl::handleUndoKey (proc.undo, key);
}

void TutkalEditor::mouseDown (const juce::MouseEvent& e)
{
    if (panel.helpOpen() && e.eventComponent != &panel.helpKey()) panel.setHelp (false);
    svl::takeFocusOnClick (*this, e);
}

void TutkalEditor::resized()
{
    panel.setTransform (juce::AffineTransform::scale ((float) getWidth() / (float) Panel::kW, (float) getHeight() / (float) Panel::kH));
    proc.editorWidth = getWidth();
}
