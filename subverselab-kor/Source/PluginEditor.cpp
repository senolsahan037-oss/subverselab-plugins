#include "PluginEditor.h"
#include "Theme.h"

namespace
{
constexpr float kPi = juce::MathConstants<float>::pi;
constexpr float kKnobA0 = -0.75f * kPi, kKnobA1 = 0.75f * kPi;     // knob travel: 7:30 to 4:30
constexpr float kVuA = 0.72f;                                        // VU needle swing, radians each side of 12 o'clock
constexpr float kFaderTop = 528.0f, kFaderBottom = 668.0f;          // LEVEL cap centre travel (logical y)
const char* const kBandName[3] { "LOW", "MID", "HIGH" };

juce::Image loadImage (const void* data, int size) { return juce::ImageCache::getFromMemory (data, size); }

/** VU scale position 0..1 of a level in VU (-20 .. +3), by voltage like a real meter. */
float vuPos (float vuDb) noexcept
{
    const float lo = std::pow (10.0f, -20.0f / 20.0f), hi = std::pow (10.0f, 3.0f / 20.0f);
    return juce::jlimit (0.0f, 1.0f, (std::pow (10.0f, juce::jlimit (-40.0f, 6.0f, vuDb) / 20.0f) - lo) / (hi - lo));
}

juce::Rectangle<float> vuRect (int b) { return juce::Rectangle<float> (196.0f, 121.0f).withCentre ({ KorEditor::bandCx (b), 122.0f }); }
/** The cream face inside the VU housing image (measured on Assets/Images/vu.png). */
juce::Rectangle<float> vuFace (int b)
{
    const auto r = vuRect (b);
    return { r.getX() + r.getWidth() * 0.065f, r.getY() + r.getHeight() * 0.10f, r.getWidth() * 0.87f, r.getHeight() * 0.80f };
}
juce::Point<float> vuPivot (int b) { const auto f = vuFace (b); return { f.getCentreX(), f.getBottom() + f.getHeight() * 0.42f }; }
}

KorEditor::KorEditor (KorAudioProcessor& p) : AudioProcessorEditor (&p), proc (p)
{
    imgKnobBody  = loadImage (BinaryData::knob_body_png, BinaryData::knob_body_pngSize);
    imgKnobLight = loadImage (BinaryData::knob_light_png, BinaryData::knob_light_pngSize);
    imgVu       = loadImage (BinaryData::vu_png, BinaryData::vu_pngSize);
    imgBtnLit   = loadImage (BinaryData::button_lit_png, BinaryData::button_lit_pngSize);
    imgBtnOff   = loadImage (BinaryData::button_off_png, BinaryData::button_off_pngSize);
    imgFader    = loadImage (BinaryData::fader_cap_png, BinaryData::fader_cap_pngSize);
    imgEmber    = loadImage (BinaryData::ember_glass_png, BinaryData::ember_glass_pngSize);
    imgRound    = loadImage (BinaryData::round_lit_png, BinaryData::round_lit_pngSize);
    imgScrew    = loadImage (BinaryData::screw_png, BinaryData::screw_pngSize);
    imgFace     = loadImage (BinaryData::strip_face_png, BinaryData::strip_face_pngSize);
    imgFaceWide = loadImage (BinaryData::strip_face_wide_png, BinaryData::strip_face_wide_pngSize);
    mark        = loadImage (BinaryData::mark_cream_png, BinaryData::mark_cream_pngSize);

    buildControls();
    settle();
    setSize (kW, kH);
    setResizable (false, false);
    setWantsKeyboardFocus (true);
    addAndMakeVisible (markLink);
    notice.setStyle ({ Theme::legendEm (11.0f), Theme::ink, Theme::gold, Theme::rail, Theme::gold.withAlpha (0.4f) });
    addChildComponent (notice);   // SvlConnect line: shows itself only when there is something to say
    resized();
    updateTimer();
}

KorEditor::~KorEditor() { stopTimer(); }

void KorEditor::resized()
{
    const auto r = svl::markRect (mark, (float) kW - 22.0f, kStripH + kRailH * 0.5f, 24.0f);
    markLink.setBounds (r.getSmallestIntegerContainer());
    notice.setBounds (juce::Rectangle<int> (520, 28).withCentre ({ kW / 2, juce::roundToInt (kStripH + kRailH * 0.5f) }));   // bottom centre of the foot rail
}

void KorEditor::updateTimer()
{
    if (isShowing()) { if (! isTimerRunning()) startTimerHz (30); }
    else stopTimer();
}

// ------------------------------------------------------------------------------------------------ controls

void KorEditor::addControl (const juce::String& id, const juce::String& paramId, Kind k, juce::Point<float> c, float size, int band, int choice)
{
    Control ct;
    ct.id = id; ct.paramId = paramId; ct.kind = k; ct.centre = c; ct.size = size; ct.band = band; ct.choiceIndex = choice;
    ct.param = proc.apvts.getParameter (paramId);
    jassert (ct.param != nullptr);
    switch (k)
    {
        case Kind::bigKnob:
        case Kind::smallKnob: ct.hit = juce::Rectangle<float> (size + 8.0f, size + 8.0f).withCentre (c); break;
        case Kind::fader:     ct.hit = juce::Rectangle<float> (40.0f, kFaderBottom - kFaderTop + 40.0f).withCentre ({ c.x, 0.5f * (kFaderTop + kFaderBottom) }); break;
        case Kind::toggle:    ct.hit = juce::Rectangle<float> (size + 6.0f, size + 6.0f).withCentre (c); break;
        case Kind::choice:    ct.hit = juce::Rectangle<float> (size, 22.0f).withCentre (c); break;
    }
    ctrls.push_back (ct);
}

void KorEditor::buildControls()
{
    using P = juce::Point<float>;
    // INPUT strip.
    addControl ("in", "in", Kind::smallKnob, P (125.0f, 206.0f), 62.0f);
    addControl ("xlo", "xlo", Kind::smallKnob, P (72.0f, 372.0f), 58.0f);
    addControl ("xhi", "xhi", Kind::smallKnob, P (178.0f, 372.0f), 58.0f);
    for (int i = 0; i < 3; ++i) addControl ("link:" + juce::String (i), "link", Kind::toggle, P (70.0f + 55.0f * (float) i, 520.0f), 34.0f, -1, i);
    // Band strips.
    for (int b = 0; b < 3; ++b)
    {
        const float cx = bandCx (b);
        addControl ("type:" + juce::String (b) + ":0", KorAudioProcessor::typeId (b), Kind::choice, P (cx - 44.0f, 206.0f), 84.0f, b, 0);
        addControl ("type:" + juce::String (b) + ":1", KorAudioProcessor::typeId (b), Kind::choice, P (cx + 44.0f, 206.0f), 84.0f, b, 1);
        addControl (KorAudioProcessor::kBand[b], KorAudioProcessor::kBand[b], Kind::bigKnob, P (cx, 318.0f), 112.0f, b);
        addControl (KorAudioProcessor::soloId (b), KorAudioProcessor::soloId (b), Kind::toggle, P (cx - 38.0f, 432.0f), 34.0f, b);
        addControl (KorAudioProcessor::bypId (b), KorAudioProcessor::bypId (b), Kind::toggle, P (cx + 38.0f, 432.0f), 34.0f, b);
        addControl (KorAudioProcessor::bmixId (b), KorAudioProcessor::bmixId (b), Kind::smallKnob, P (cx - 46.0f, 560.0f), 58.0f, b);
        addControl (KorAudioProcessor::lvlId (b), KorAudioProcessor::lvlId (b), Kind::fader, P (cx + 54.0f, 0.5f * (kFaderTop + kFaderBottom)), kFaderBottom - kFaderTop, b);
    }
    // MASTER strip.
    addControl ("mix", "mix", Kind::bigKnob, P (kMasterCx, 326.0f), 112.0f);
    addControl ("dyn", "dyn", Kind::smallKnob, P (kMasterCx - 72.0f, 488.0f), 58.0f);
    addControl ("out", "out", Kind::smallKnob, P (kMasterCx + 72.0f, 488.0f), 58.0f);
    // 2026-12-20: GLUE under DYNAMICS, AUTO GAIN moved beside it under OUTPUT (a 2 x 2 grid below MIX).
    addControl ("glue", "glue", Kind::smallKnob, P (kMasterCx - 72.0f, 620.0f), 58.0f);
    addControl ("auto", "auto", Kind::toggle, P (kMasterCx + 72.0f, 620.0f), 56.0f);
}

const KorEditor::Control* KorEditor::find (const juce::String& id) const noexcept
{
    for (auto& c : ctrls) if (c.id == id) return &c;
    return nullptr;
}

int KorEditor::controlIndexAt (juce::Point<float> p) const noexcept
{
    for (int i = 0; i < (int) ctrls.size(); ++i)
    {
        const auto& c = ctrls[(size_t) i];
        if (c.kind == Kind::bigKnob || c.kind == Kind::smallKnob)
        { if (p.getDistanceFrom (c.centre) <= c.size * 0.5f + 4.0f) return i; }
        else if (c.hit.contains (p)) return i;
    }
    return -1;
}

int KorEditor::linkMode() const noexcept
{
    return juce::roundToInt (proc.apvts.getRawParameterValue ("link")->load());
}

void KorEditor::settle()
{
    for (auto& c : ctrls) c.drawn = paramNorm (c);
    repaint();
}

void KorEditor::setNorm (Control& c, double v)
{
    v = juce::jlimit (0.0, 1.0, v);
    c.param->setValueNotifyingHost ((float) v);
    c.drawn = c.param->getValue();
}

void KorEditor::beginGesture (int index)
{
    active = index;
    moving.clear(); moveShare.clear(); dragValue.clear();
    auto& c = ctrls[(size_t) index];
    moving.push_back (index); moveShare.push_back (1.0f); dragValue.push_back (paramNorm (c));
    // LINK / GANG: the other DRIVE knobs follow (owner, 8 Oct).
    const int mode = linkMode();
    if (c.kind == Kind::bigKnob && c.band >= 0 && mode != 0)
        for (int i = 0; i < (int) ctrls.size(); ++i)
        {
            const auto& o = ctrls[(size_t) i];
            if (i == index || o.kind != Kind::bigKnob || o.band < 0) continue;
            moving.push_back (i);
            moveShare.push_back (mode == 2 ? 1.0f : linkShare (c.band, o.band));
            dragValue.push_back (paramNorm (o));
        }
    for (int i : moving) { ctrls[(size_t) i].held = true; ctrls[(size_t) i].param->beginChangeGesture(); }
}

void KorEditor::endGesture()
{
    for (int i : moving) { ctrls[(size_t) i].held = false; ctrls[(size_t) i].param->endChangeGesture(); }
    moving.clear(); moveShare.clear(); dragValue.clear();
    active = -1;
}

// ------------------------------------------------------------------------------------------------ mouse

void KorEditor::mouseDown (const juce::MouseEvent& e)
{
    const auto p = e.position;
    if (helpButton().expanded (4.0f).contains (p)) { helpOpen = ! helpOpen; repaint(); return; }
    if (helpOpen) { helpOpen = false; repaint(); return; }   // a click anywhere closes the help
    const int i = controlIndexAt (p);
    if (i < 0) return;
    auto& c = ctrls[(size_t) i];
    if (c.kind == Kind::toggle && c.choiceIndex < 0)
    {
        c.param->beginChangeGesture();
        setNorm (c, c.param->getValue() > 0.5f ? 0.0 : 1.0);
        c.param->endChangeGesture();
        repaint();
        return;
    }
    if (c.kind == Kind::toggle || c.kind == Kind::choice)
    {
        c.param->beginChangeGesture();
        setNorm (c, c.param->convertTo0to1 ((float) c.choiceIndex));
        c.param->endChangeGesture();
        for (auto& o : ctrls) if (o.paramId == c.paramId) o.drawn = o.param->getValue();
        repaint();
        return;
    }
    beginGesture (i);
    lastY = p.y;
    if (c.kind == Kind::fader)
    {
        // A click on the slot (not the cap) jumps the cap there, like a real fader you grab where it sits.
        const float capY = kFaderBottom - (float) paramNorm (c) * (kFaderBottom - kFaderTop);
        if (std::abs (p.y - capY) > 20.0f)
        {
            const double v = (kFaderBottom - juce::jlimit (kFaderTop, kFaderBottom, p.y)) / (kFaderBottom - kFaderTop);
            dragValue[0] = v; setNorm (c, v);
        }
    }
}

void KorEditor::mouseDrag (const juce::MouseEvent& e)
{
    if (active < 0) return;
    const auto& c = ctrls[(size_t) active];
    const float dy = lastY - e.position.y;
    lastY = e.position.y;
    const float range = c.kind == Kind::fader ? (kFaderBottom - kFaderTop) : c.kind == Kind::bigKnob ? 240.0f : 200.0f;
    const double delta = (double) dy / range * (e.mods.isShiftDown() ? 0.2 : 1.0);
    for (size_t k = 0; k < moving.size(); ++k)
    {
        dragValue[k] = juce::jlimit (0.0, 1.0, dragValue[k] + delta * moveShare[k]);
        setNorm (ctrls[(size_t) moving[k]], dragValue[k]);
    }
    hover = c.id;
    repaint();
}

void KorEditor::mouseUp (const juce::MouseEvent&)
{
    if (active >= 0) endGesture();
}

void KorEditor::mouseDoubleClick (const juce::MouseEvent& e)
{
    // UI signature 2: back to the default of what is loaded now. ALEV has no presets, so that is the parameter's default.
    const int i = controlIndexAt (e.position);
    if (i < 0) return;
    auto& c = ctrls[(size_t) i];
    if (c.kind == Kind::toggle || c.kind == Kind::choice) return;
    if (active >= 0) endGesture();
    c.param->beginChangeGesture();
    c.param->setValueNotifyingHost (c.param->getDefaultValue());
    c.param->endChangeGesture();
    repaint();
}

void KorEditor::mouseMove (const juce::MouseEvent& e)
{
    const int i = controlIndexAt (e.position);
    const juce::String h = helpButton().expanded (4.0f).contains (e.position) ? juce::String ("help") : i >= 0 ? ctrls[(size_t) i].id : juce::String();
    if (h != hover) { hover = h; repaint(); }
}

void KorEditor::mouseExit (const juce::MouseEvent&)
{
    if (active < 0 && hover.isNotEmpty()) { hover.clear(); repaint(); }
}

void KorEditor::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
{
    const int i = controlIndexAt (e.position);
    if (i < 0) return;
    auto& c = ctrls[(size_t) i];
    if (c.kind == Kind::toggle || c.kind == Kind::choice) return;
    const double step = (w.deltaY > 0 ? 1.0 : -1.0) * (e.mods.isShiftDown() ? 0.004 : 0.02);
    c.param->beginChangeGesture();
    setNorm (c, paramNorm (c) + step);
    c.param->endChangeGesture();
    hover = c.id;
    repaint();
}

bool KorEditor::keyPressed (const juce::KeyPress& k)
{
    if (k == juce::KeyPress::escapeKey && helpOpen) { helpOpen = false; repaint(); return true; }
    return false;
}

// ------------------------------------------------------------------------------------------------ timer

void KorEditor::timerCallback()
{
    clock += 1.0 / 30.0;
    for (int b = 0; b < 3; ++b)
    {
        // The VU reads the band's programme level before its DRIVE, like a console channel meter (0 VU = -18 dBFS = +4 dBu):
        // the engine reports the level into the stage (after DRIVE), so the static DRIVE gain of the band's TYPE is taken off.
        // The heat itself is the ember's job. (DYNAMICS moves the drive on hits; the meter ignores that on purpose.)
        const float heat = proc.apvts.getRawParameterValue (KorAudioProcessor::kBand[b])->load();
        const bool classic = proc.apvts.getRawParameterValue (KorAudioProcessor::typeId (b))->load() > 0.5f;
        const float driveDb = classic ? kor::classicDriveDb (heat) : kor::consoleDriveDb (heat);
        const float target = proc.vuDb (b) - driveDb + 18.0f;
        vu[b] += (target - vu[b]) * 0.45f;
        glow[b] += (proc.glow (b) - glow[b]) * 0.35f;
    }
    // The ember: the measured heat of the bands, and with no audio the heat the DRIVE settings promise (as in 1.x),
    // dimmed by MIX.
    float h = 0.0f;
    for (int b = 0; b < 3; ++b)
    {
        const float setting = proc.apvts.getRawParameterValue (KorAudioProcessor::kBand[b])->load()
                            * (proc.apvts.getRawParameterValue (KorAudioProcessor::bypId (b))->load() > 0.5f ? 0.0f : 1.0f);
        h = juce::jmax (h, juce::jmax (glow[b], 0.75f * setting));
    }
    h *= 0.25f + 0.75f * proc.apvts.getRawParameterValue ("mix")->load();
    emberHeat += (h - emberHeat) * 0.25f;
    flicker = 0.93f + 0.07f * (0.5f + 0.5f * std::sin ((float) clock * 7.3f) * std::sin ((float) clock * 2.9f + 1.3f));

    // UI signature 1: knobs glide to values the product (or the host) sets; a held knob does not; a hidden one jumps.
    const bool showing = isShowing() || glideWhenHidden;
    for (auto& c : ctrls)
    {
        const double target = paramNorm (c);
        if (c.held || ! showing || c.kind == Kind::toggle || c.kind == Kind::choice) { c.drawn = target; continue; }
        const double d = target - c.drawn;
        if (std::abs (d) < 1.0e-4) { c.drawn = target; continue; }
        const double stepMin = 0.01;   // one percent: the control grid, so the glide never crawls (settles ~0.4 s)
        const double step = juce::jmax (std::abs (d) * 0.3, stepMin);
        c.drawn += d > 0 ? juce::jmin (step, d) : juce::jmax (-step, d);
    }
    repaint();
}

// ------------------------------------------------------------------------------------------------ text

juce::String KorEditor::valueText (const Control& c) const
{
    if (c.param == nullptr) return {};
    return c.param->getCurrentValueAsText();
}

juce::String KorEditor::hoverText (const juce::String& id) const
{
    if (id == "help") return "HELP - shows what each section does; click anywhere or press Esc to close";
    const auto* c = find (id);
    if (c == nullptr) return {};
    auto hz = [this] (const char* pid) { return proc.apvts.getParameter (pid)->getCurrentValueAsText(); };
    auto range = [&] (int b) -> juce::String
    {
        if (b == 0) return "below " + hz ("xlo");
        if (b == 1) return hz ("xlo") + " to " + hz ("xhi");
        return "above " + hz ("xhi");
    };
    const juce::String v = valueText (*c);
    if (c->paramId == "link")
    {
        const char* what[3] { "LINK FREE - each DRIVE knob turns on its own",
                              "LINK - the neighbouring bands follow a DRIVE move, 30 % less per step",
                              "LINK GANG - all three DRIVE knobs turn together" };
        return what[juce::jlimit (0, 2, c->choiceIndex)];
    }
    if (c->band >= 0)
    {
        const juce::String n (kBandName[c->band]);
        if (c->kind == Kind::choice)
            return n + " TYPE " + (c->choiceIndex == 0 ? juce::String ("CONSOLE - transformer and class-A colour, warm and round")
                                                       : juce::String ("CLASSIC - the ALEV 1 curve, firm and bright"));
        if (c->paramId == KorAudioProcessor::kBand[c->band]) return n + " DRIVE " + v + " - how hard the band " + range (c->band) + " hits its saturator";
        if (c->paramId == KorAudioProcessor::soloId (c->band)) return n + " SOLO " + (c->param->getValue() > 0.5f ? "on" : "off") + " - hear only this band";
        if (c->paramId == KorAudioProcessor::bypId (c->band)) return n + " BYPASS " + (c->param->getValue() > 0.5f ? "on" : "off") + " - this band passes clean";
        if (c->paramId == KorAudioProcessor::bmixId (c->band)) return n + " BLEND " + v + " - the saturated band against its clean self";
        if (c->paramId == KorAudioProcessor::lvlId (c->band)) return n + " LEVEL " + v + " - the band's level after its saturator";
    }
    if (id == "in")   return "INPUT " + v + " - drives all three bands harder before the split";
    if (id == "xlo")  return "LOW / MID " + v + " - where the low band ends and the mid band starts";
    if (id == "xhi")  return "MID / HIGH " + v + " - where the mid band ends and the high band starts";
    if (id == "mix")  return "MIX " + v + " - dry against saturated, in phase";
    if (id == "dyn")  return "DYNAMICS " + v + " - below 0 hits get less drive (keeps the punch), above 0 hits get more grit";
    if (id == "glue") return "GLUE " + v + " - one saturator over the whole mix after the bands: the bands meet, the low end moves the top";
    if (id == "out")  return "OUTPUT " + v + " - level after the saturation; the output never passes -1 dBTP";
    if (id == "auto") return juce::String ("AUTO GAIN ") + (c->param->getValue() > 0.5f ? "on" : "off") + " - each band, and GLUE, keep their loudness as the drive goes up";
    return {};
}

void KorEditor::caption (juce::Graphics& g, const juce::String& text, float cx, float y, float em, juce::Colour col, float tracking) const
{
    auto f = Theme::legendEm (em).withExtraKerningFactor (tracking / 20.0f);
    g.setFont (f);
    g.setColour (juce::Colours::black.withAlpha (0.55f));
    g.drawText (text, juce::Rectangle<float> (300.0f, em * 1.6f).withCentre ({ cx, y + 0.8f }), juce::Justification::centred, false);
    g.setColour (col);
    g.drawText (text, juce::Rectangle<float> (300.0f, em * 1.6f).withCentre ({ cx, y }), juce::Justification::centred, false);
}

void KorEditor::paintName (juce::Graphics& g, juce::Rectangle<float> box, juce::Colour col) const
{
    // ALEV in Roman serif capitals drawn narrow and tall (owner's lettering reference, 5 Dec 2026), sized to fill the box.
    juce::GlyphArrangement ga;
    ga.addLineOfText (Theme::nameEm (100.0f).withExtraKerningFactor (0.06f), "ALEV", 0.0f, 0.0f);
    juce::Path p; ga.createPath (p);
    const auto pb = p.getBounds();
    p.applyTransform (juce::AffineTransform::translation (-pb.getX(), -pb.getY())
                          .scaled (box.getWidth() / pb.getWidth(), box.getHeight() / pb.getHeight())
                          .translated (box.getX(), box.getY()));
    g.setColour (juce::Colours::black.withAlpha (0.6f)); g.fillPath (p, juce::AffineTransform::translation (0.0f, 1.2f));
    g.setColour (col); g.fillPath (p);
}

// ------------------------------------------------------------------------------------------------ static layer

void KorEditor::paintStrip (juce::Graphics& g, juce::Rectangle<float> r, const juce::Image& face)
{
    g.setOpacity (1.0f); g.drawImage (face, r, juce::RectanglePlacement::stretchToFit);
    // Edge light and shadow of a module front, a gold hairline at the seam (concept A).
    g.setColour (juce::Colours::white.withAlpha (0.06f)); g.drawLine (r.getX() + 1.5f, r.getY(), r.getX() + 1.5f, r.getBottom(), 1.0f);
    g.setColour (juce::Colours::black.withAlpha (0.5f));  g.drawLine (r.getRight() - 2.5f, r.getY(), r.getRight() - 2.5f, r.getBottom(), 1.5f);
    g.setColour (Theme::frame); g.fillRect (r.getRight() - 1.5f, r.getY(), 1.5f, r.getHeight());
    g.setColour (Theme::gold.withAlpha (0.75f)); g.fillRect (r.getRight() - 1.0f, r.getY(), 0.8f, r.getHeight());
    const float s = 15.0f;
    for (auto c : { juce::Point<float> (r.getX() + 16.0f, r.getY() + 16.0f), juce::Point<float> (r.getRight() - 18.0f, r.getY() + 16.0f),
                    juce::Point<float> (r.getX() + 16.0f, r.getBottom() - 16.0f), juce::Point<float> (r.getRight() - 18.0f, r.getBottom() - 16.0f) })
        { g.setOpacity (1.0f); g.drawImage (imgScrew, juce::Rectangle<float> (s, s).withCentre (c), juce::RectanglePlacement::stretchToFit); }
}

void KorEditor::paintKnobScale (juce::Graphics& g, const Control& c, bool numbers)
{
    const float r0 = c.size * 0.5f + 5.0f;
    const int n = numbers ? 10 : 10;
    for (int i = 0; i <= n * 2; ++i)
    {
        const float a = kKnobA0 + (kKnobA1 - kKnobA0) * (float) i / (float) (n * 2);
        const bool major = i % 2 == 0;
        const float len = major ? 6.0f : 3.5f;
        const auto p0 = c.centre.getPointOnCircumference (r0, a), p1 = c.centre.getPointOnCircumference (r0 + len, a);
        g.setColour ((major ? Theme::gold : Theme::goldDim).withAlpha (0.9f));
        g.drawLine ({ p0, p1 }, major ? 1.4f : 1.0f);
    }
    if (numbers)
    {
        g.setFont (Theme::legendEm (11.5f));
        for (int i = 0; i <= 10; ++i)
        {
            const float a = kKnobA0 + (kKnobA1 - kKnobA0) * (float) i / 10.0f;
            const auto p = c.centre.getPointOnCircumference (r0 + 15.0f, a);
            g.setColour (Theme::ink);
            g.drawText (juce::String (i), juce::Rectangle<float> (24.0f, 14.0f).withCentre (p), juce::Justification::centred, false);
        }
    }
}

void KorEditor::paintVuFace (juce::Graphics& g, int b)
{
    const auto f = vuFace (b);
    const auto pv = vuPivot (b);
    const float R = pv.y - f.getY() - f.getHeight() * 0.34f;
    const int marks[] { -20, -10, -7, -5, -3, -2, -1, 0, 1, 2, 3 };
    // Over-zero arc.
    juce::Path red;
    red.addCentredArc (pv.x, pv.y, R + 1.5f, R + 1.5f, 0.0f, -kVuA + 2.0f * kVuA * vuPos (0.0f), kVuA, true);
    g.setColour (Theme::vuRed); g.strokePath (red, juce::PathStrokeType (3.0f));
    juce::Path arc;
    arc.addCentredArc (pv.x, pv.y, R, R, 0.0f, -kVuA, -kVuA + 2.0f * kVuA * vuPos (0.0f), true);
    g.setColour (Theme::vuInk); g.strokePath (arc, juce::PathStrokeType (1.0f));
    g.setFont (Theme::legendEm (8.0f));
    for (int m : marks)
    {
        const float a = -kVuA + 2.0f * kVuA * vuPos ((float) m);
        const bool major = m == -20 || m == -10 || m == -7 || m == -5 || m == -3 || m == 0 || m == 3;
        const auto p0 = pv.getPointOnCircumference (R, a), p1 = pv.getPointOnCircumference (R + (major ? 6.0f : 4.0f), a);
        g.setColour (m > 0 ? Theme::vuRed : Theme::vuInk);
        g.drawLine ({ p0, p1 }, 1.0f);
        if (major || m == 1 || m == 2)
        {
            const auto t = pv.getPointOnCircumference (R + 13.0f, a);
            const juce::String s = m > 0 ? "+" + juce::String (m) : juce::String (m);
            g.drawText (s, juce::Rectangle<float> (22.0f, 10.0f).withCentre (t), juce::Justification::centred, false);
        }
    }
    g.setColour (Theme::vuInk);
    g.setFont (Theme::legendEm (13.0f));
    g.drawText ("VU", juce::Rectangle<float> (40.0f, 16.0f).withCentre ({ f.getCentreX(), f.getBottom() - 22.0f }), juce::Justification::centred, false);
}

void KorEditor::rebuildStatic (float scale)
{
    cacheScale = scale;
    staticLayer = juce::Image (juce::Image::ARGB, juce::roundToInt ((float) kW * scale), juce::roundToInt ((float) kH * scale), true);
    juce::Graphics g (staticLayer);
    g.addTransform (juce::AffineTransform::scale (scale));
    g.setImageResamplingQuality (juce::Graphics::highResamplingQuality);

    g.fillAll (Theme::frame);
    paintStrip (g, { 0.0f, 0.0f, kInW, kStripH }, imgFaceWide);
    for (int b = 0; b < 3; ++b) paintStrip (g, { bandX (b), 0.0f, kBandW, kStripH }, imgFace);
    paintStrip (g, { kMasterX, 0.0f, kMasterW, kStripH }, imgFaceWide);

    // INPUT strip.
    paintName (g, { 45.0f, 38.0f, 160.0f, 64.0f }, Theme::ink);
    caption (g, "INPUT", 125.0f, 158.0f, 12.0f, Theme::ink);
    caption (g, "CROSSOVER", 125.0f, 300.0f, 10.0f, Theme::gold, 2.4f);
    caption (g, "LOW / MID", 72.0f, 326.0f, 10.0f, Theme::ink);
    caption (g, "MID / HIGH", 178.0f, 326.0f, 10.0f, Theme::ink);
    g.setColour (Theme::gold.withAlpha (0.45f));
    g.drawLine (40.0f, 300.0f, 78.0f, 300.0f, 0.8f); g.drawLine (172.0f, 300.0f, 210.0f, 300.0f, 0.8f);
    caption (g, "LINK", 125.0f, 478.0f, 10.0f, Theme::gold, 2.4f);
    const char* linkNames[3] { "FREE", "LINK", "GANG" };
    for (int i = 0; i < 3; ++i) caption (g, linkNames[i], 70.0f + 55.0f * (float) i, 552.0f, 9.0f, Theme::ink);

    // Band strips.
    for (int b = 0; b < 3; ++b)
    {
        const float cx = bandCx (b);
        caption (g, kBandName[b], cx, 38.0f, 24.0f, Theme::ink, 1.0f);
        g.setOpacity (1.0f); g.drawImage (imgVu, vuRect (b), juce::RectanglePlacement::stretchToFit);
        paintVuFace (g, b);
        caption (g, "DRIVE", cx, 386.0f, 11.0f, Theme::ink);
        caption (g, "SOLO", cx - 38.0f, 462.0f, 9.0f, Theme::ink);
        caption (g, "BYPASS", cx + 38.0f, 462.0f, 9.0f, Theme::ink);
        caption (g, "BLEND", cx - 46.0f, 500.0f, 10.0f, Theme::ink);
        caption (g, "LEVEL", cx + 54.0f, 500.0f, 10.0f, Theme::ink);
        // Fader slot and its scale.
        const float fx = cx + 54.0f;
        g.setColour (Theme::slot); g.fillRoundedRectangle (fx - 3.5f, kFaderTop - 8.0f, 7.0f, kFaderBottom - kFaderTop + 16.0f, 3.5f);
        g.setColour (juce::Colours::white.withAlpha (0.07f)); g.drawRoundedRectangle (fx - 3.5f, kFaderTop - 8.0f, 7.0f, kFaderBottom - kFaderTop + 16.0f, 3.5f, 0.8f);
        g.setFont (Theme::legendEm (8.0f));
        for (int db = -12; db <= 12; db += 6)
        {
            const float y = kFaderBottom - (float) (db + 12) / 24.0f * (kFaderBottom - kFaderTop);
            g.setColour (Theme::goldDim); g.drawLine (fx - 22.0f, y, fx - 14.0f, y, db == 0 ? 1.4f : 0.9f);
            g.setColour (Theme::inkDim);
            g.drawText (db > 0 ? "+" + juce::String (db) : juce::String (db), juce::Rectangle<float> (20.0f, 10.0f).withCentre ({ fx - 34.0f, y }), juce::Justification::centredRight, false);
        }
    }
    for (auto& c : ctrls)
        if (c.kind == Kind::bigKnob) paintKnobScale (g, c, c.band >= 0);
        else if (c.kind == Kind::smallKnob) paintKnobScale (g, c, false);

    // MASTER strip.
    caption (g, "MIX", kMasterCx, 244.0f, 13.0f, Theme::ink);
    caption (g, "DRY", kMasterCx - 64.0f, 398.0f, 9.0f, Theme::inkDim);
    caption (g, "WET", kMasterCx + 64.0f, 398.0f, 9.0f, Theme::inkDim);
    caption (g, "DYNAMICS", kMasterCx - 72.0f, 440.0f, 10.0f, Theme::ink);
    caption (g, "OUTPUT", kMasterCx + 72.0f, 440.0f, 10.0f, Theme::ink);
    caption (g, "GLUE", kMasterCx - 72.0f, 572.0f, 10.0f, Theme::ink);
    caption (g, "AUTO GAIN", kMasterCx + 72.0f, 572.0f, 10.0f, Theme::ink);
    // The ember's bezel ring (the glass itself is drawn live).
    const auto er = juce::Rectangle<float> (176.0f, 176.0f).withCentre ({ kMasterCx, 132.0f });
    g.setColour (juce::Colours::black.withAlpha (0.6f)); g.fillEllipse (er.expanded (6.0f).translated (0.0f, 2.0f));
    g.setColour (Theme::gold.withAlpha (0.65f)); g.drawEllipse (er.expanded (5.0f), 1.0f);

    // Foot rail.
    g.setColour (Theme::rail); g.fillRect (0.0f, kStripH, (float) kW, kRailH);
    g.setColour (Theme::gold.withAlpha (0.7f)); g.fillRect (0.0f, kStripH, (float) kW, 0.8f);
    g.setOpacity (0.9f);
    g.drawImage (mark, svl::markRect (mark, (float) kW - 22.0f, kStripH + kRailH * 0.5f, 24.0f), juce::RectanglePlacement::stretchToFit);
    g.setOpacity (1.0f);
}

// ------------------------------------------------------------------------------------------------ live parts

void KorEditor::paintKnob (juce::Graphics& g, const Control& c)
{
    const float a = kKnobA0 + (kKnobA1 - kKnobA0) * (float) c.drawn;
    const float d = c.size;
    // Drop shadow under the knob, then the knob: body turned to its angle, room light still.
    g.setColour (juce::Colours::black.withAlpha (0.55f));
    g.fillEllipse (juce::Rectangle<float> (d * 0.98f, d * 0.98f).withCentre (c.centre.translated (0.0f, d * 0.05f)));
    const float scale = juce::jmax (1.0f, (float) g.getInternalContext().getPhysicalPixelScaleFactor());
    const int px = juce::roundToInt (d * scale);
    auto& cc = const_cast<Control&> (c);
    if (! cc.lit.isValid() || cc.lit.getWidth() != px || cc.litDrawn != c.drawn)
    {
        cc.lit = renderKnob (px, a);
        cc.litDrawn = c.drawn;
    }
    g.setOpacity (1.0f);
    g.drawImage (cc.lit, juce::Rectangle<float> (d, d).withCentre (c.centre), juce::RectanglePlacement::stretchToFit);
    if (c.kind == Kind::smallKnob)
    {
        g.setFont (Theme::monoEm (9.5f));
        g.setColour (Theme::ink.withAlpha (0.92f));
        g.drawText (valueText (c), juce::Rectangle<float> (96.0f, 14.0f).withCentre (c.centre.translated (0.0f, d * 0.5f + 20.0f)), juce::Justification::centred, false);
    }
}

juce::Image KorEditor::renderKnob (int px, float angle)
{
    if (knobLightScaled.getWidth() != px)
        knobLightScaled = imgKnobLight.rescaled (px, px, juce::Graphics::highResamplingQuality).convertedToFormat (juce::Image::ARGB);
    juce::Image out (juce::Image::ARGB, px, px, true);
    {
        juce::Graphics kg (out);
        kg.setImageResamplingQuality (juce::Graphics::highResamplingQuality);
        const float w = (float) imgKnobBody.getWidth(), sc = (float) px / w;
        kg.drawImageTransformed (imgKnobBody, juce::AffineTransform::translation (-0.5f * w, -0.5f * w)
                                                  .rotated (angle).scaled (sc).translated (0.5f * (float) px, 0.5f * (float) px));
    }
    // body x light, per channel, on premultiplied pixels: out = (c + 3a) * gain - 3a, gain = light / 255 * 12
    // (the same offset and range split_knob.py used when it took the light out).
    juce::Image::BitmapData bo (out, juce::Image::BitmapData::readWrite);
    const juce::Image::BitmapData bl (knobLightScaled, juce::Image::BitmapData::readOnly);
    for (int y = 0; y < px; ++y)
        for (int x = 0; x < px; ++x)
        {
            auto* p = reinterpret_cast<juce::PixelARGB*> (bo.getPixelPointer (x, y));
            const int al = p->getAlpha();
            if (al == 0) continue;
            const auto* l = reinterpret_cast<const juce::PixelARGB*> (bl.getPixelPointer (x, y));
            const float off = 3.0f * (float) al / 255.0f, k = 12.0f / 255.0f;
            auto ch = [&] (int v, int lv) { return (juce::uint8) juce::jlimit (0, al, juce::roundToInt (((float) v + off) * (float) lv * k - off)); };
            p->setARGB ((juce::uint8) al, ch (p->getRed(), l->getRed()), ch (p->getGreen(), l->getGreen()), ch (p->getBlue(), l->getBlue()));
        }
    return out;
}

void KorEditor::paintFader (juce::Graphics& g, const Control& c)
{
    const float y = kFaderBottom - (float) c.drawn * (kFaderBottom - kFaderTop);
    const auto r = juce::Rectangle<float> (30.0f, 53.0f).withCentre ({ c.centre.x, y });
    g.setColour (juce::Colours::black.withAlpha (0.5f)); g.fillRoundedRectangle (r.translated (0.0f, 3.0f).reduced (1.0f), 3.0f);
    g.setOpacity (1.0f); g.drawImage (imgFader, r, juce::RectanglePlacement::stretchToFit);
}

void KorEditor::paintToggle (juce::Graphics& g, const Control& c)
{
    const bool on = c.choiceIndex >= 0 ? juce::roundToInt (c.param->convertFrom0to1 (c.param->getValue())) == c.choiceIndex
                                       : c.param->getValue() > 0.5f;
    const auto r = juce::Rectangle<float> (c.size, c.size).withCentre (c.centre);
    if (c.id == "auto")
    {
        g.setColour (juce::Colours::black.withAlpha (0.5f)); g.fillEllipse (r.translated (0.0f, 2.0f));
        if (on)
        {
            juce::ColourGradient halo (Theme::ink.withAlpha (0.22f), r.getCentreX(), r.getCentreY(), Theme::ink.withAlpha (0.0f), r.getCentreX() + c.size, r.getCentreY(), true);
            g.setGradientFill (halo); g.fillEllipse (r.expanded (c.size * 0.5f));
        }
        g.setOpacity (1.0f); g.drawImage (imgRound, r, juce::RectanglePlacement::stretchToFit);
        if (! on) { g.setColour (juce::Colour (0xff141210).withAlpha (0.78f)); g.fillEllipse (r.reduced (c.size * 0.17f)); }
        return;
    }
    g.setOpacity (1.0f); g.drawImage (on ? imgBtnLit : imgBtnOff, r, juce::RectanglePlacement::stretchToFit);
    if (! on) { g.setColour (juce::Colours::black.withAlpha (0.35f)); g.fillRect (r.reduced (c.size * 0.2f)); }
}

void KorEditor::paintChoice (juce::Graphics& g, const Control& c)
{
    // TYPE: two legends on a small dark plate; the chosen one is lit (a lamp dot and cream letters), the other dim.
    const bool on = juce::roundToInt (c.param->convertFrom0to1 (c.param->getValue())) == c.choiceIndex;
    const auto r = juce::Rectangle<float> (c.size - 6.0f, 20.0f).withCentre (c.centre);
    g.setColour (juce::Colour (0xff060606)); g.fillRoundedRectangle (r, 3.0f);
    g.setColour (on ? Theme::gold.withAlpha (0.8f) : juce::Colours::white.withAlpha (0.08f)); g.drawRoundedRectangle (r, 3.0f, 0.8f);
    const auto lamp = juce::Rectangle<float> (5.0f, 5.0f).withCentre ({ r.getX() + 9.0f, r.getCentreY() });
    if (on)
    {
        g.setColour (Theme::heat3.withAlpha (0.35f)); g.fillEllipse (lamp.expanded (3.0f));
        g.setColour (Theme::heat3); g.fillEllipse (lamp);
    }
    else { g.setColour (juce::Colour (0xff2a1a14)); g.fillEllipse (lamp); }
    g.setFont (Theme::legendEm (9.0f).withExtraKerningFactor (0.06f));
    g.setColour (on ? Theme::ink : Theme::inkDim.withAlpha (0.7f));
    g.drawText (c.choiceIndex == 0 ? "CONSOLE" : "CLASSIC", r.withTrimmedLeft (14.0f), juce::Justification::centred, false);
}

void KorEditor::paintNeedles (juce::Graphics& g)
{
    for (int b = 0; b < 3; ++b)
    {
        const auto f = vuFace (b);
        const auto pv = vuPivot (b);
        const float a = -kVuA + 2.0f * kVuA * vuPos (vu[b]);
        juce::Graphics::ScopedSaveState s (g);
        g.reduceClipRegion (f.toNearestInt());
        const auto tip = pv.getPointOnCircumference (pv.y - f.getY() - f.getHeight() * 0.26f, a);
        g.setColour (juce::Colours::black.withAlpha (0.18f)); g.drawLine ({ pv.translated (2.0f, 1.5f), tip.translated (2.0f, 1.5f) }, 1.4f);
        g.setColour (juce::Colour (0xff141210)); g.drawLine ({ pv, tip }, 1.3f);
        // The pivot cover at the foot of the face.
        g.setColour (juce::Colour (0xff1b1916)); g.fillEllipse (juce::Rectangle<float> (26.0f, 26.0f).withCentre ({ pv.x, f.getBottom() + 6.0f }));
    }
}

void KorEditor::paintEmber (juce::Graphics& g)
{
    const auto r = juce::Rectangle<float> (176.0f, 176.0f).withCentre ({ kMasterCx, 132.0f });
    const float h = juce::jlimit (0.0f, 1.0f, emberHeat) * flicker;
    // Outer glow on the panel around the glass, then the glass, dark when cold.
    if (h > 0.02f)
    {
        juce::ColourGradient halo (Theme::heat2.withAlpha (0.28f * h), r.getCentreX(), r.getCentreY(),
                                   Theme::heat2.withAlpha (0.0f), r.getCentreX() + r.getWidth() * 0.78f, r.getCentreY(), true);
        g.setGradientFill (halo); g.fillEllipse (r.expanded (r.getWidth() * 0.28f));
    }
    g.setOpacity (1.0f); g.drawImage (imgEmber, r, juce::RectanglePlacement::stretchToFit);
    const auto glass = r.reduced (r.getWidth() * 0.09f);
    g.setColour (juce::Colour (0xff060203).withAlpha (juce::jlimit (0.0f, 0.88f, 0.88f * (1.0f - h))));
    g.fillEllipse (glass);
    if (h > 0.5f)
    {
        juce::ColourGradient core (Theme::heat3.withAlpha (0.35f * (h - 0.5f) * 2.0f), glass.getCentreX(), glass.getCentreY(),
                                   Theme::heat3.withAlpha (0.0f), glass.getCentreX() + glass.getWidth() * 0.5f, glass.getCentreY(), true);
        g.setGradientFill (core); g.fillEllipse (glass);
    }
}

void KorEditor::paintRail (juce::Graphics& g)
{
    const juce::String t = hoverText (hover);
    if (t.isNotEmpty())
    {
        g.setFont (Theme::textEm (12.0f));
        g.setColour (Theme::ink.withAlpha (0.92f));
        const float w = notice.isVisible() ? (float) notice.getX() - 34.0f : 1060.0f;   // stops short of the SvlConnect line while it shows
        g.drawText (t, juce::Rectangle<float> (22.0f, kStripH + 1.0f, w, kRailH - 1.0f), juce::Justification::centredLeft, true);
    }
    const auto hb = helpButton();
    g.setColour (helpOpen ? Theme::gold : Theme::inkDim.withAlpha (0.8f));
    g.drawEllipse (hb.reduced (1.0f), 1.2f);
    g.setFont (Theme::legendEm (12.0f));
    g.drawText ("?", hb, juce::Justification::centred, false);
}

void KorEditor::paintHelp (juce::Graphics& g)
{
    struct Note { const char* anchor; juce::Point<float> at; const char* text; };
    const Note notes[] {
        { "in",   { 40.0f, 112.0f },  "INPUT drives all three bands; the crossovers set where LOW, MID and HIGH meet." },
        { "low",  { 268.0f, 380.0f }, "DRIVE: how hard each band hits its saturator. The VU shows the band's level before DRIVE (0 VU = -18 dBFS); the ember shows the heat." },
        { "type:1:0", { 486.0f, 150.0f }, "TYPE: CONSOLE = transformer and class-A colour. CLASSIC = the ALEV 1 sound. Sessions from ALEV 1 open in CLASSIC." },
        { "lvl_mid", { 486.0f, 600.0f }, "SOLO hears one band, BYPASS lets it through clean. BLEND mixes the band with its clean self, LEVEL sets its level after." },
        { "dyn",  { 930.0f, 384.0f }, "DYNAMICS: below 0 the hits get less drive, above 0 more. MIX: dry against saturated. AUTO GAIN keeps each band's and GLUE's loudness." },
        { "glue", { 930.0f, 650.0f }, "GLUE: one more saturator over the sum of the three bands, so they press together. 0 = off." },
        { "link:1", { 30.0f, 586.0f }, "LINK: FREE turns one DRIVE knob, LINK lets the neighbours follow, GANG turns all three." },
    };
    g.setColour (juce::Colours::black.withAlpha (0.35f)); g.fillRect (0.0f, 0.0f, (float) kW, kStripH);
    for (const auto& n : notes)
    {
        const auto* c = find (n.anchor);
        const auto box = juce::Rectangle<float> (n.at.x, n.at.y, 240.0f, 62.0f);
        if (c != nullptr)
        {
            g.setColour (Theme::gold.withAlpha (0.8f));
            const auto from = box.getConstrainedPoint (c->centre);
            g.drawLine ({ from, c->centre }, 1.0f);
            g.fillEllipse (juce::Rectangle<float> (5.0f, 5.0f).withCentre (c->centre));
        }
        g.setColour (juce::Colour (0xf0101010)); g.fillRoundedRectangle (box, 5.0f);
        g.setColour (Theme::gold.withAlpha (0.85f)); g.drawRoundedRectangle (box, 5.0f, 1.0f);
        g.setColour (Theme::ink); g.setFont (Theme::textEm (11.0f));
        g.drawFittedText (n.text, box.reduced (10.0f, 6.0f).toNearestInt(), juce::Justification::centredLeft, 4, 1.0f);
    }
}

void KorEditor::paint (juce::Graphics& g)
{
    const float scale = juce::jmax (1.0f, (float) g.getInternalContext().getPhysicalPixelScaleFactor());
    if (std::abs (scale - cacheScale) > 1.0e-3f || ! staticLayer.isValid()) rebuildStatic (scale);
    g.setImageResamplingQuality (juce::Graphics::highResamplingQuality);
    g.setOpacity (1.0f); g.drawImage (staticLayer, getLocalBounds().toFloat(), juce::RectanglePlacement::stretchToFit);

    paintEmber (g);
    paintNeedles (g);
    for (auto& c : ctrls)
        switch (c.kind)
        {
            case Kind::bigKnob: case Kind::smallKnob: paintKnob (g, c); break;
            case Kind::fader:  paintFader (g, c); break;
            case Kind::toggle: paintToggle (g, c); break;
            case Kind::choice: paintChoice (g, c); break;
        }
    // A band you do not hear (bypassed, or another band is soloed) dims: its meter, DRIVE, BLEND and LEVEL. Its buttons
    // and TYPE stay lit so you can see why.
    bool anySolo = false;
    for (int b = 0; b < 3; ++b) anySolo = anySolo || proc.apvts.getRawParameterValue (KorAudioProcessor::soloId (b))->load() > 0.5f;
    for (int b = 0; b < 3; ++b)
    {
        const bool solo = proc.apvts.getRawParameterValue (KorAudioProcessor::soloId (b))->load() > 0.5f;
        const bool byp = proc.apvts.getRawParameterValue (KorAudioProcessor::bypId (b))->load() > 0.5f;
        if (! byp && (! anySolo || solo)) continue;
        g.setColour (juce::Colours::black.withAlpha (0.42f));
        g.fillRect (bandX (b) + 2.0f, 0.0f, kBandW - 4.0f, kStripH);
        for (auto& c : ctrls)
            if (c.band == b && (c.kind == Kind::toggle || c.kind == Kind::choice)) { if (c.kind == Kind::toggle) paintToggle (g, c); else paintChoice (g, c); }
    }
    paintRail (g);
    if (helpOpen) paintHelp (g);
}
