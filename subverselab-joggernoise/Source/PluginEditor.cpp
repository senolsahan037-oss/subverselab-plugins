#include "PluginEditor.h"
#include "BinaryData.h"

/*  The JOGGERNOISE face, 1000 x 560: an 80s sports portable with its own little television (its own look, not the family plate).
    Top: the name (top left, no model line), the speaker slots, IN and "?" (top right). Left: the black fascia with the preset dial
    (a tuning scale: every preset a station; the needle moves only when the preset changes) over the picture tube (CrtScreen.h) that receives the dirt
    over a programme for the kind of preset (TubeShow.h: mouth, kit, strings, keys), played by the input.
    Black rubber pads: DRIVE, the big yellow-capped knob (BIAS), TRACE (TONE, PINCH, CRACKLE); under them GRIT (FREQ, NOISE / WIDE / SINE),
    CRUSH (DOWN, BITS, JITTER), JOG (RATE, SHAPE, SWING), MIX (OUT). Bottom left the hover line, bottom right the SubverseLab
    icon, linked to the manual. All parts are one relief under one lamp (Moulding.h), built once per display scale.
    Interface signature (UI_SIGNATURE_STANDARD.md): knobs glide to values set from outside, double-click = the default,
    the icon links to the manual, "?" opens in place, hover summary bottom left. */
namespace
{
using Pt = juce::Point<float>;
using R = juce::Rectangle<float>;

const juce::String kDash (juce::CharPointer_UTF8 ("\xe2\x80\x94"));
const juce::String kDot (juce::CharPointer_UTF8 ("\xc2\xb7"));
const juce::String kManualUrl ("https://subverselab.com/plugins/joggernoise/manual");

const R kFascia (24, 70, 360, 280);
const R kDial (38, 77, 332, 23);
const R kTube (34, 103, CrtScreen::kW, CrtScreen::kH);
const R kIn (838, 20, 84, 34);
const R kHelp (936, 20, 34, 34);
const R kHoverStrip (30, 522, 800, 24);
const R kNotice (200, 542, 600, 16);       // SvlConnect's line: bottom centre, under the hover text, on the shell seam; shown only with something to say
const R kPads[6] = { { 396, 70, 284, 280 }, { 692, 70, 284, 280 }, { 24, 362, 208, 152 }, { 244, 362, 272, 152 }, { 528, 362, 290, 152 }, { 830, 362, 146, 152 } };
enum { padDrive, padTrace, padGrit, padCrush, padJog, padMix };
constexpr float kLowMain = 416.0f, kLowSmall = 430.0f;

const char* kModeLines[3] = {
    "NOISE " "\xe2\x80\x94" " one noisy shake for both sides: grain and fizz on the signal",
    "WIDE " "\xe2\x80\x94" " its own shake on each side: the grit spreads across the stereo field",
    "SINE " "\xe2\x80\x94" " a steady tone shake at FREQ: metallic, ring-like",
};

R iconBox (const juce::Image& mark)
{
    const float h = 26.0f, w = mark.isNull() ? h : h * (float) mark.getWidth() / (float) mark.getHeight();
    return { (float) JoggerEditor::kW - 32.0f - w, (float) JoggerEditor::kH - 15.0f - h, w, h };
}

void text (juce::Graphics& g, const juce::String& s, juce::Font f, R r, juce::Justification j, juce::Colour c, float track = 0.0f)
{
    if (track > 0.0f) f = f.withExtraKerningFactor (track / f.getHeight());
    g.setFont (f);
    g.setColour (c);
    g.drawText (s, r, j, false);
}

/** Sport lettering: the text slanted forward, left-aligned at x with its baseline at y. */
void slanted (juce::Graphics& g, const juce::String& s, juce::Font f, float x, float baseline, juce::Colour c, float track = 0.0f)
{
    if (track > 0.0f) f = f.withExtraKerningFactor (track / f.getHeight());
    juce::GlyphArrangement ga;
    ga.addLineOfText (f, s, x, baseline);
    juce::Path p;
    ga.createPath (p);
    p.applyTransform (juce::AffineTransform::shear (-0.2f, 0.0f).translated (0.2f * baseline, 0.0f));
    g.setColour (c);
    g.fillPath (p);
}

float textWidth (const juce::String& s, juce::Font f, float track = 0.0f)
{
    if (track > 0.0f) f = f.withExtraKerningFactor (track / f.getHeight());
    juce::GlyphArrangement ga;
    ga.addLineOfText (f, s, 0.0f, 0.0f);
    return ga.getBoundingBox (0, -1, true).getWidth() + track;
}

}

//==============================================================================
void RubberKnob::paint (juce::Graphics& g)
{
    const float w = (float) getWidth();
    const Pt c (w / 2, r + 8.0f);
    const float prop = (float) valueToProportionOfLength (getValue());
    const float a0 = -135.0f, a1 = 135.0f, av = a0 + (a1 - a0) * prop;

    // value arc on the pad, outside the cap
    const float ar = r + (capped() ? 6.5f : 5.0f);
    juce::Path track;
    track.addCentredArc (c.x, c.y, ar, ar, 0.0f, juce::degreesToRadians (a0), juce::degreesToRadians (a1), true);
    g.setColour (juce::Colours::black.withAlpha (0.55f));
    g.strokePath (track, juce::PathStrokeType (capped() ? 4.0f : (main() ? 3.0f : 2.4f), juce::PathStrokeType::curved, juce::PathStrokeType::butt));
    const float from = centred ? a0 + (a1 - a0) * (float) valueToProportionOfLength (0.0) : a0;
    if (std::abs (av - from) > 0.5f)
    {
        juce::Path arc;
        arc.addCentredArc (c.x, c.y, ar, ar, 0.0f, juce::degreesToRadians (std::min (from, av)), juce::degreesToRadians (std::max (from, av)), true);
        g.setColour (Theme::accent);
        g.strokePath (arc, juce::PathStrokeType (capped() ? 4.0f : (main() ? 3.0f : 2.4f), juce::PathStrokeType::curved, juce::PathStrokeType::butt));
    }
    // the knob itself: a lit solid, drawn again only when it has turned
    const float s = g.getInternalContext().getPhysicalPixelScaleFactor();
    if (cap.isNull() || std::abs (capAngle - av) > 0.05f || std::abs (capScale - s) > 0.01f) { cap = drawKnob (r, s, av, capped()); capAngle = av; capScale = s; }
    const float cw = (float) cap.getWidth() / s;
    g.setOpacity (1.0f);
    g.drawImage (cap, R (c.x - cw / 2, c.y - cw / 2, cw, cw));

    if (main())
        text (g, label, Theme::sport (capped() ? 22.0f : 17.0f), R (0, 2 * r + (capped() ? 23.0f : 20.0f), w, 22), juce::Justification::centred, Theme::accent, 1.5f);
    else
        text (g, label, Theme::sport (13.0f), R (0, 2 * r + 20, w, 18), juce::Justification::centred, Theme::print, 1.2f);
    text (g, valueText ? valueText (getValue()) : juce::String (getValue()), Theme::mono (10.5f), R (0, 2 * r + (capped() ? 47.0f : (main() ? 41.0f : 39.0f)), w, 15),
          juce::Justification::centred, Theme::printDim);
}

//==============================================================================
const juce::StringArray& JoggerEditor::knobIds()
{
    static const juce::StringArray ids { "drive", "bias", "trace", "tone", "pinch", "crackle", "grit", "freq", "crush", "down", "bits", "jitter",
                                         "jog", "shape", "swing", "mix", "out" };
    return ids;
}

JoggerEditor::JoggerEditor (JoggerProcessor& p) : juce::AudioProcessorEditor (p), proc (p)
{
    mark = juce::ImageCache::getFromMemory (BinaryData::mark_cream_png, BinaryData::mark_cream_pngSize);

    RubberKnob* knobs[] = { &drive, &bias, &trace, &tone, &pinch, &crackle, &grit, &freq, &crush, &down, &bits, &jitter, &jog, &shape, &swing, &mix, &out };
    for (int i = 0; i < knobIds().size(); ++i) bind (*knobs[i], knobIds()[i].toRawUTF8());

    auto pct = [] (double v) { return juce::String (juce::roundToInt (v)) + " %"; };
    auto hz = [] (double v) { return v >= 1000.0 ? juce::String (v / 1000.0, v >= 10000.0 ? 1 : 2) + " kHz" : juce::String (juce::roundToInt (v)) + " Hz"; };
    for (auto* k : { &drive, &bias, &trace, &pinch, &crackle, &grit, &crush, &jitter, &jog, &shape, &swing, &mix }) k->valueText = pct;
    for (auto* k : { &tone, &freq, &down }) k->valueText = hz;
    bits.valueText = [] (double v) { return juce::String (v, 1) + " BIT"; };
    out.valueText = [] (double v) { return (v > 0.05 ? "+" : "") + juce::String (v, 1) + " dB"; };

    notice.setStyle ({ Theme::sport (11.0f), Theme::print, Theme::accent, Theme::rubber, Theme::ink });
    addChildComponent (notice);
    setWantsKeyboardFocus (true);
    addMouseListener (this, true);
    setSize (kW, kH);
    syncControls (false);
    startTimerHz (30);
}

void JoggerEditor::bind (RubberKnob& k, const char* id)
{
    auto* prm = proc.apvts.getParameter (id);
    const auto range = prm->getNormalisableRange();
    k.setNormalisableRange ({ (double) range.start, (double) range.end, (double) range.interval, (double) range.skew });
    k.setDoubleClickReturnValue (false, 0.0);
    addAndMakeVisible (k);
    bound.push_back ({ &k, prm });
    const size_t i = bound.size() - 1;
    k.onDragStart = [this, i] { bound[i].held = true; bound[i].knob->animating = false; bound[i].param->beginChangeGesture(); };
    k.onDragEnd   = [this, i] { bound[i].param->endChangeGesture(); bound[i].held = false; };
    k.onValueChange = [this, i]
    {
        auto& b = bound[i];
        if (b.held) b.param->setValueNotifyingHost (b.param->convertTo0to1 ((float) b.knob->getValue()));
    };
    // Double-click: the value of the preset that is loaded now, asked at the click.
    k.onDoubleClick = [this, i]
    {
        auto& b = bound[i];
        svl::setParamAsGesture (b.param, proc.presetValue (proc.preset(), b.param->getParameterID()));
    };
}

void JoggerEditor::syncControls (bool glide)
{
    for (auto& b : bound)
    {
        auto& k = *b.knob;
        const double target = b.param->convertFrom0to1 (b.param->getValue());
        if (b.held) continue;
        if (std::abs (k.getValue() - target) < 1.0e-6) { k.animating = false; continue; }
        if (glide && k.isVisible()) { k.animTarget = target; k.animating = true; }
        else { k.animating = false; k.setValue (target, juce::dontSendNotification); }
    }
    inOn = proc.apvts.getRawParameterValue ("in")->load() > 0.5f;
}

void JoggerEditor::advance (float dt)
{
    syncControls (true);
    // Glide (signature 1): 30 % of the way per 30 Hz tick, at least one grid step.
    const int ticks = (int) std::ceil (dt * 30.0f);
    for (auto& b : bound)
    {
        auto& k = *b.knob;
        if (! k.animating) continue;
        double v = k.getValue();
        // the grid step in the knob's own proportion, so the skewed frequency knobs glide like the rest
        for (int t = 0; t < ticks; ++t)
        {
            const double pv = k.valueToProportionOfLength (v), pt = k.valueToProportionOfLength (k.animTarget);
            const double minStep = std::max (k.getInterval() / std::max (1.0e-9, k.getMaximum() - k.getMinimum()), 1.0e-3);
            const double step = std::max (std::abs (pt - pv) * 0.3, minStep);
            const double np = std::abs (pt - pv) <= step ? pt : pv + (pt > pv ? step : -step);
            v = juce::exactlyEqual (np, pt) ? k.animTarget : k.proportionOfLengthToValue (np);
        }
        k.setValue (v, juce::dontSendNotification);
        if (juce::exactlyEqual (v, k.animTarget)) k.animating = false;
    }
    disp = proc.display();
    feed.resize ((size_t) CrtScreen::kNeed);
    proc.copyDirt (feed.data(), CrtScreen::kNeed);
    if (++tick % 5 == 1 || print.bottomLeft.isEmpty())               // the figures stand still long enough to be read
    {
        print.bottomLeft = "DIRT " + (disp.dirtDb > -100.0f ? juce::String (disp.dirtDb, 1) + " dB" : juce::String (kDash));
    }
    // the preset's name, with a star once a knob has left it
    const auto wasName = presetName;
    presetName = juce::String (svl::jogger::presets()[(size_t) proc.preset()].name).toUpperCase() + (proc.matches (proc.preset()) ? "" : " *");
    if (wasName != presetName && listOpen) repaint();
    print.topLeft = presetName;
    // the needle glides to the preset as a knob does, and stands there
    const float goal = stationX (proc.preset());
    if (needle < 0.0f || dt <= 0.0f) needle = goal;
    needle = std::abs (goal - needle) < 0.6f ? goal : needle + (goal - needle) * 0.3f;
    if (proc.preset() != station) { if (station >= 0) screen.retune(); station = proc.preset(); }
    print.on = inOn;
    // the programme of the preset's kind, played by the input; the more dirt there is against the input, the more snow lies on it
    const juce::String group (svl::jogger::presets()[(size_t) proc.preset()].group);
    const auto kind = group == "DRUMS" ? TubeShow::kDrums : group == "BASS" ? TubeShow::kBass : group == "VOICE" ? TubeShow::kVoice : group == "SYNTH" ? TubeShow::kSynth : TubeShow::kNone;
    heard.resize ((size_t) TubeShow::kNeed);
    proc.copyInput (heard.data(), TubeShow::kNeed);
    show.frame (heard.data(), proc.getSampleRate() > 0.0 ? proc.getSampleRate() : 48000.0, kind);
    double ei = 1.0e-9, ed = 0.0, ec = 1.0e-12;
    kept.resize (4096);
    proc.copyClean (kept.data(), 4096);
    for (int i = 1; i <= 4096; ++i) { ei += juce::square ((double) heard[heard.size() - (size_t) i]); ed += juce::square ((double) feed[feed.size() - (size_t) i]); ec += juce::square ((double) kept[4096 - (size_t) i]); }
    // the damage: the share of the sound that did not arrive whole. 'ec' is what is still the input in the output; against the larger of the
    // output and the input, so dirt over the sound and a sound that is gone (CRUSH down to silence) both count, and nothing caps it
    lastEi = ei; lastEd = ed; lastEc = ec;
    const double whole = juce::jlimit (1.0e-9, 1.0, ec / std::max (ec + ed, ei));
    dirtToClean = 10.0 * std::log10 ((1.0 - whole + 1.0e-9) / whole);
    const bool sounds = ei > 4096 * 1.0e-9;                                       // -90 dBFS
    const float to = sounds && inOn ? CrtScreen::snowFor (dirtToClean) : 0.0f;
    snow += (to - snow) * (to > snow ? 0.45f : 0.22f);                            // up with the hit, down a little slower
    if (snow < 0.0005f) snow = 0.0f;
    // the picture is lost to the damage of the last second or so, not to one hit: a preset that bites on the beat keeps its picture
    slowI += (ei - slowI) * 0.06; slowD += (ed - slowD) * 0.06; slowC += (ec - slowC) * 0.06;
    const double whole1 = juce::jlimit (1.0e-9, 1.0, slowC / std::max (slowC + slowD, slowI));
    slowDamage = 10.0 * std::log10 ((1.0 - whole1 + 1.0e-9) / whole1);
    const float lose = sounds && inOn ? CrtScreen::goneFor (slowDamage) : 0.0f;
    gone += (lose - gone) * (lose > gone ? 0.25f : 0.12f);                        // the picture goes slower than a hit, and comes back slower
    if (gone < 0.002f) gone = 0.0f;
    CrtScreen::Show on;
    on.snow = snow;
    if (kind != TubeShow::kNone) on = { show.picture().data(), TubeShow::W, TubeShow::H, snow, sounds, gone };
    // every engine marks the picture its own way, as far as its knob is open, times MIX, while the input plays
    {
        auto pv = [&] (const char* id) { return proc.apvts.getRawParameterValue (id)->load(); };
        const float lev = sounds && inOn ? juce::jmin (1.0f, 4.0f * std::sqrt (std::sqrt ((float) (ei / 4096.0)))) : 0.0f;
        const float w = lev * pv ("mix") * 0.01f, drive = pv ("drive") * 0.01f;
        auto& m = on.m;
        m.drive = w * drive; m.bias = w * pv ("bias") * 0.01f * juce::jmin (1.0f, 3.0f * drive);
        m.trace = w * pv ("trace") * 0.01f; m.tone = (float) (std::log (pv ("tone") / 200.0) / std::log (40.0));
        m.pinch = w * pv ("pinch") * 0.01f; m.crackle = w * pv ("crackle") * 0.01f;
        m.grit = w * pv ("grit") * 0.01f; m.mode = (int) pv ("mode"); m.fine = (float) (std::log (pv ("freq") / 100.0) / std::log (120.0));
        m.crush = w * pv ("crush") * 0.01f; m.block = 1.0f + 15.0f * (1.0f - (float) (std::log (pv ("down") / 500.0) / std::log (96.0)));
        m.greys = 1.0f - (pv ("bits") - 1.0f) / 15.0f; m.jitter = pv ("jitter") * 0.01f;
        // JOG: dark between the steps; at each new step the picture is thrown and settles
        const float jog = w * pv ("jog") * 0.01f;
        const double stepB = svl::jogger::rateBeats ((int) pv ("rate"));
        const double pos = disp.beats / stepB, pair = std::floor (pos * 0.5);            // SWING: the second step of each pair comes late, as in the engine
        const long stepNow = (long) pair * 2 + (pos - 2.0 * pair >= 1.0 + 0.5 * pv ("swing") * 0.01 ? 1 : 0);
        if (stepNow != lastStep) { if (lastStep != LONG_MIN) thrown = jog; lastStep = stepNow; }
        m.dim = 0.8f * jog * (1.0f - disp.gate); m.throwAt = thrown; thrown *= 0.55f;
        m.bright = std::pow (juce::Decibels::decibelsToGain (pv ("out")), 0.35f);
    }
    print.centre = ! inOn ? juce::String ("OFF") : screen.isShowing() ? juce::String() : juce::String (sounds ? "NO DIRT" : "NO INPUT");
    const double t0 = juce::Time::getMillisecondCounterHiRes();
    screen.frame (feed.data(), print, on);
    tubeMs = juce::Time::getMillisecondCounterHiRes() - t0;
    // only the fascia moves by itself; the knobs repaint when they turn, the rest when a word or IN changes
    const int now = (int) proc.apvts.getRawParameterValue ("mode")->load() * 100 + (int) proc.apvts.getRawParameterValue ("rate")->load() * 10 + (inOn ? 1 : 0);
    if (now != shown) { shown = now; repaint(); }
    else repaint (kFascia.toNearestInt());
}

double JoggerEditor::drawnValue (const juce::String& id) const
{
    for (const auto& b : bound) if (b.param->getParameterID() == id) return b.knob->getValue();
    return 0.0;
}

void JoggerEditor::doubleClick (const juce::String& id)
{
    for (auto& b : bound) if (b.param->getParameterID() == id && b.knob->onDoubleClick) b.knob->onDoubleClick();
}

//==============================================================================
void JoggerEditor::resized()
{
    auto place = [] (RubberKnob& k, float cx, float cy)
    {
        const float r = k.radius();
        const int w = k.main() ? (int) (2 * r + 20) : (r > 20 ? 60 : 52);
        k.setBounds (juce::Rectangle<int> (w, (int) (2 * r + 58)).withPosition ((int) (cx - (float) w / 2), (int) (cy - r - 8)));
    };
    auto px = [] (int pad, float x) { return kPads[pad].getX() + x; };
    place (drive, px (padDrive, 114), 192);   place (bias, px (padDrive, 236), 235);
    place (trace, px (padTrace, 142), 138);   place (tone, px (padTrace, 54), 280);   place (pinch, px (padTrace, 142), 280);  place (crackle, px (padTrace, 230), 280);
    place (grit, px (padGrit, 50), kLowMain);   place (freq, px (padGrit, 120), kLowSmall);
    place (crush, px (padCrush, 54), kLowMain); place (down, px (padCrush, 128), kLowSmall); place (bits, px (padCrush, 184), kLowSmall); place (jitter, px (padCrush, 240), kLowSmall);
    place (jog, px (padJog, 54), kLowMain);     place (shape, px (padJog, 206), kLowSmall);  place (swing, px (padJog, 258), kLowSmall);
    place (mix, px (padMix, 48), kLowMain);     place (out, px (padMix, 113), kLowSmall);
    notice.setBounds (kNotice.toNearestInt());
}

// the dial: an arrow at each end, the presets between them; the name stands on the tube
static R dialEnd (int side) { return side < 0 ? kDial.withWidth (20) : kDial.withTrimmedLeft (kDial.getWidth() - 20); }
static const R kName (kTube.getX() + 30, kTube.getY() + 28, 170, 22);
float JoggerEditor::stationX (int i)
{
    const R s = kDial.reduced (28, 0);
    return s.getX() + s.getWidth() * (float) i / (float) (svl::jogger::presets().size() - 1);
}

// the list that opens on a click on the name: a column for each kind of sound, "Default" alone on top
static const R kList (34, 104, 560, 196);
static R listRow (int i)
{
    if (i == 0) return { kList.getX() + 16, kList.getY() + 10, 124, 20 };
    const int c = (i - 1) / 6, r = (i - 1) % 6;
    return { kList.getX() + 16 + 136.0f * (float) c, kList.getY() + 56 + 21.0f * (float) r, 124, 20 };
}

/** The list and the help lie over the knobs: while one is open the knobs do not answer. */
void JoggerEditor::cover()
{
    for (auto& b : bound) b.knob->setInterceptsMouseClicks (! (listOpen || helpOpen), false);
    notice.setAlpha (helpOpen ? 0.0f : 1.0f);                        // the help prints its own line there
    notice.setInterceptsMouseClicks (! helpOpen, false);             // under the help, a click closes the help, never SEND / NO / GET IT
    repaint();
}

std::vector<JoggerEditor::Word> JoggerEditor::words() const
{
    std::vector<Word> w;
    const auto f = Theme::sport (14.0f);
    for (int i = 0; i < JoggerProcessor::modeNames().size(); ++i)
    {
        const auto& t = JoggerProcessor::modeNames()[i];
        w.push_back ({ t, "mode" + juce::String (i), R (kPads[padGrit].getX() + 162, 398.0f + 25.0f * (float) i, textWidth (t, f, 1.2f), 20) });
    }
    for (int i = 0; i < JoggerProcessor::rateNames().size(); ++i)
    {
        const auto& t = JoggerProcessor::rateNames()[i];
        const float x = kPads[padJog].getX() + (i < 4 ? 110.0f : 147.0f);
        w.push_back ({ t, "rate" + juce::String (i), R (x, 396.0f + 24.0f * (float) (i % 4), textWidth (t, f, 1.2f), 20) });
    }
    return w;
}

juce::Point<float> JoggerEditor::wordCentre (const juce::String& id) const
{
    if (id == "in") return kIn.getCentre();
    if (id == "help") return kHelp.getCentre();
    if (id == "prev") return dialEnd (-1).getCentre();
    if (id == "next") return dialEnd (1).getCentre();
    if (id.startsWith ("station")) return listOpen ? listRow (id.getTrailingIntValue()).getCentre() : Pt (stationX (id.getTrailingIntValue()), kDial.getCentreY());
    if (id == "name") return kName.getCentre();
    for (const auto& w : words()) if (w.id == id) return w.box.getCentre();
    return {};
}

juce::String JoggerEditor::hitId (Pt p) const
{
    if (dialEnd (-1).expanded (4, 4).contains (p)) return "prev";
    if (dialEnd (1).expanded (4, 4).contains (p)) return "next";
    if (kDial.expanded (0, 4).contains (p))
        return "station" + juce::String (juce::jlimit (0, (int) svl::jogger::presets().size() - 1, juce::roundToInt ((p.x - stationX (0)) / (stationX (1) - stationX (0)))));
    if (listOpen)
    {
        for (int i = 0; i < (int) svl::jogger::presets().size(); ++i) if (listRow (i).expanded (6, 0.5f).contains (p)) return "station" + juce::String (i);
        return {};
    }
    for (const auto& w : words()) if (w.box.expanded (5, 2).contains (p)) return w.id;
    if (kIn.contains (p)) return "in";
    if (kHelp.contains (p)) return "help";
    if (iconBox (mark).contains (p)) return "icon";
    if (kName.contains (p)) return "name";
    if (kTube.contains (p)) return "track";
    return {};
}

juce::String JoggerEditor::hoverText (const juce::String& id) const
{
    auto val = [this] (const char* pid) { return proc.apvts.getParameter (pid)->getCurrentValueAsText(); };
    auto hz = [&] (const char* pid) { return val (pid) + (val (pid).endsWith ("k") ? "Hz" : " Hz"); };
    if (id == "drive")   return "DRIVE " + val ("drive") + " % " + kDash + " saturation in the character of the engines that are up; quiet comes up, loud is held";
    if (id == "bias")    return "BIAS " + val ("bias") + " % " + kDash + " leans the saturation to one side: even harmonics, rounder and warmer";
    if (id == "trace")   return "TRACE " + val ("trace") + " % " + kDash + " the input bends its own timing, like a stylus in a groove; louder input, more harmonics";
    if (id == "tone")    return "TONE " + hz ("tone") + " " + kDash + " where TRACE bites: low for warm fuzz, high for edge";
    if (id == "pinch")   return "PINCH " + val ("pinch") + " % " + kDash + " even harmonics leaning opposite ways left and right: wide, gone in mono";
    if (id == "crackle") return "CRACKLE " + val ("crackle") + " % " + kDash + " surface ticks; their size follows the input, silent when it is";
    if (id == "grit")    return "GRIT " + val ("grit") + " % " + kDash + " the input shaken through a tiny delay: grain made of the signal itself";
    if (id == "freq")    return "FREQ " + hz ("freq") + " " + kDash + " the speed of GRIT's shake: low = rough flutter, high = fine fizz";
    if (id == "crush")   return "CRUSH " + val ("crush") + " % " + kDash + " how much of the crushed signal (DOWN, BITS) is blended in";
    if (id == "down")    return "DOWN " + hz ("down") + " " + kDash + " the crushed signal's sample rate: lower = more aliasing";
    if (id == "bits")    return "BITS " + val ("bits") + " " + kDash + " the crushed signal's resolution: fewer bits = coarser steps";
    if (id == "jitter")  return "JITTER " + val ("jitter") + " % " + kDash + " shakes CRUSH's clock: the aliasing turns noisy";
    if (id == "jog")     return "JOG " + val ("jog") + " % " + kDash + " how deep the beat moves the dirt; 0 = steady dirt";
    if (id == "shape")   return "SHAPE " + val ("shape") + " % " + kDash + " short dirt hits to the left, long swells to the right";
    if (id == "swing")   return "SWING " + val ("swing") + " % " + kDash + " pushes every second step late";
    if (id == "mix")     return "MIX " + val ("mix") + " % " + kDash + " the input against the processed signal; 0 = the input untouched";
    if (id == "out")     return "OUT " + val ("out") + " dB " + kDash + " output level";
    if (id.startsWith ("mode")) return juce::String (juce::CharPointer_UTF8 (kModeLines[juce::jlimit (0, 2, id.getTrailingIntValue())]));
    if (id.startsWith ("rate")) return "RATE " + JoggerProcessor::rateNames()[id.getTrailingIntValue()] + " " + kDash + " one step per " + JoggerProcessor::rateNames()[id.getTrailingIntValue()] + " note, on the host's beat";
    if (id == "in")      return juce::String ("IN ") + (inOn ? "ON" : "OFF") + " " + kDash + " JOGGERNOISE on or off; off gives the input back untouched";
    if (id == "track")   return "The programme follows the input; the snow is the dirt against it: none is a clean picture, every step more is more snow";
    if (id == "prev" || id == "next") return juce::String (id == "prev" ? "Previous" : "Next") + " preset " + kDash + " the arrow keys do the same";
    if (id == "name") return "Presets " + kDash + " click for the list; a star means a knob has left the preset";
    if (id.startsWith ("station"))
    {
        const auto& p = svl::jogger::presets()[(size_t) juce::jlimit (0, (int) svl::jogger::presets().size() - 1, id.getTrailingIntValue())];
        return (*p.group != 0 ? juce::String (p.group) + " " + kDot + " " : juce::String()) + p.name + " " + kDash + " " + p.note;
    }
    if (id == "help")    return "? " + kDash + " what each part does";
    if (id == "icon")    return "JOGGERNOISE manual " + kDash + " opens subverselab.com in the browser";
    return {};
}

void JoggerEditor::clickAt (Pt p)
{
    if (helpOpen) { setHelpOpen (false); return; }
    const auto id = hitId (p);
    if (id == "in")
    {
        auto* prm = proc.apvts.getParameter ("in");
        svl::setParamAsGesture (prm, prm->getValue() > 0.5f ? 0.0f : 1.0f);
    }
    else if (id.startsWith ("mode")) svl::setParamAsGesture (proc.apvts.getParameter ("mode"), (float) id.getTrailingIntValue());
    else if (id.startsWith ("rate")) svl::setParamAsGesture (proc.apvts.getParameter ("rate"), (float) id.getTrailingIntValue());
    else if (id == "help") { listOpen = false; setHelpOpen (true); }
    if (id == "name") { listOpen = ! listOpen; cover(); }
    else if (listOpen && id != "prev" && id != "next") { listOpen = false; cover(); }   // a pick or a click elsewhere closes it
    if (id == "prev" || id == "next" || id.startsWith ("station"))
    {
        const int n = (int) svl::jogger::presets().size();
        proc.loadPreset (id == "prev" ? (proc.preset() + n - 1) % n : (id == "next" ? (proc.preset() + 1) % n : id.getTrailingIntValue()));
        syncControls (true);                                         // the knobs glide to the preset
    }
    else syncControls (false);
    repaint();
}

//==============================================================================
juce::Image JoggerEditor::buildPanel (float s)
{
    // the moulded parts, lit once
    const float rs = std::max (2.0f, s);                                              // on a coarse display: built finer, then taken down
    Relief m (kW, kH, rs);
    const int body = m.material ({ 0.950f, 0.742f, 0.165f, 22.0f, 0.10f, 0.13f }), rubber = m.material ({ 0.118f, 0.118f, 0.124f, 9.0f, 0.075f, 0.30f }),
              gloss = m.material ({ 0.052f, 0.053f, 0.058f, 60.0f, 0.34f, 0.0f }), pit = m.material ({ 0.030f, 0.030f, 0.033f, 12.0f, 0.04f, 0.30f }),
              slot = m.material ({ 0.16f, 0.115f, 0.02f, 10.0f, 0.0f, 0.2f });
    m.fill (body);
    const R all (0, 0, (float) kW, (float) kH);
    m.plate (all.expanded (1), 8.0f, 6.0f, 7.0f, body);
    m.groove (all.reduced (9.0f), 13.0f, 1.3f, 1.5f);                                 // where the two shells meet
    for (int i = 0; i < 19; ++i)                                                      // the speaker slots, on the slant of the name
        m.plate (R (590.0f + 11.0f * (float) i, 22.0f, 4.6f, 30.0f), 2.3f, -2.0f, 1.8f, slot, false, 0.2f);
    auto part = [&] (R b, float rad, float height, float edge, int mat)               // a part let into the body: a gap all round, then its rolled edge
    { m.plate (b.expanded (2.4f), rad + 2.4f, 2.2f, 1.6f, body, false); m.plate (b, rad, 6.0f + height, edge, mat); };
    for (const auto& p : kPads) part (p, 14.0f, 2.6f, 5.0f, rubber);
    part (kFascia, 16.0f, 3.2f, 3.2f, gloss);
    part (kIn, kIn.getHeight() / 2, 3.6f, 7.0f, rubber);
    part (kHelp, kHelp.getHeight() / 2, 3.6f, 7.0f, rubber);
    m.plate (kDial.expanded (3), 5.0f, 5.6f, 2.0f, pit, false);
    m.plate (kTube.expanded (1), 30.0f, -5.0f, 14.0f, pit, false);                    // the deep recess the tube sits in
    for (const auto& b : bound)
    {
        const auto& k = *b.knob; const float r = k.radius(); const Pt c (k.getBounds().toFloat().getCentreX(), (float) k.getY() + r + 8.0f);
        m.disc (c.x, c.y, r + (k.capped() ? 10.0f : 7.6f), 7.2f, 1.6f, rubber, false);  // the well the knob turns in
        m.caster (c.x, c.y, r * 0.97f, k.capped() ? 13.0f : (k.main() ? 9.5f : 7.0f));
    }
    auto img = m.render();
    if (rs > s) img = img.rescaled (juce::roundToInt ((float) kW * s), juce::roundToInt ((float) kH * s), juce::Graphics::highResamplingQuality);

    // the print
    juce::Graphics g (img);
    g.addTransform (juce::AffineTransform::scale (s));
    slanted (g, "JOGGERNOISE", Theme::sport (40.0f), 32.0f, 53.0f, Theme::ink, 1.0f);
    const float nx = 32.0f + textWidth ("JOGGERNOISE", Theme::sport (40.0f), 1.0f) + 14.0f;
    for (int i = 0; i < 3; ++i)
    {
        juce::Path q;
        const float x = nx + 14.0f * (float) i, y0 = 23.0f, y1 = 53.0f;
        q.addQuadrilateral (x + 6, y0, x + 14, y0, x + 8, y1, x, y1);
        g.setColour (i == 0 ? Theme::lamp : Theme::ink);
        g.fillPath (q);
    }
    text (g, "?", Theme::sport (19.0f), kHelp.translated (0, -1), juce::Justification::centred, Theme::print.withAlpha (0.85f));
    text (g, "RATE", Theme::sport (11.0f), R (kPads[padJog].getX() + 110, 376, 76, 14), juce::Justification::centredLeft, Theme::printDim, 1.5f);
    // DRIVE's printed scale, 0 to 10
    {
        const auto& k = drive; const float r = k.radius(); const Pt c (k.getBounds().toFloat().getCentreX(), (float) k.getY() + r + 8.0f);
        for (int i = 0; i <= 10; ++i)
        {
            const float a = juce::degreesToRadians (-135.0f + 27.0f * (float) i), q = r + 20.0f;
            text (g, juce::String (i), Theme::sport (11.0f), R (c.x + q * std::sin (a) - 10, c.y - q * std::cos (a) - 7, 20, 14), juce::Justification::centred, Theme::print.withAlpha (0.75f));
        }
    }
    return img;
}

void JoggerEditor::paint (juce::Graphics& g)
{
    const float s = g.getInternalContext().getPhysicalPixelScaleFactor();
    if (panel.isNull() || std::abs (panelScale - s) > 0.01f) { panel = buildPanel (s); panelScale = s; screen.setScale (std::min (tubeCap, std::max (2.0f, s))); }
    g.setOpacity (1.0f);
    g.drawImage (panel, R (0, 0, (float) kW, (float) kH));
    paintTrack (g);

    // IN: the red lamp in its rubber key
    const Pt lc (kIn.getX() + 24, kIn.getCentreY());
    if (inOn)
    {
        g.setGradientFill (juce::ColourGradient (Theme::lamp.withAlpha (0.55f), lc, Theme::lamp.withAlpha (0.0f), lc.translated (15, 0), true));
        g.fillEllipse (lc.x - 15, lc.y - 15, 30, 30);
    }
    g.setColour (juce::Colours::black.withAlpha (0.7f));
    g.fillEllipse (lc.x - 6.6f, lc.y - 6.6f, 13.2f, 13.2f);
    g.setGradientFill (juce::ColourGradient (inOn ? Theme::lamp.brighter (0.9f) : Theme::lamp.darker (0.9f), lc.x - 1.5f, lc.y - 2.0f, inOn ? Theme::lamp : Theme::lamp.darker (2.0f), lc.x + 5.0f, lc.y + 4.0f, true));
    g.fillEllipse (lc.x - 5.4f, lc.y - 5.4f, 10.8f, 10.8f);
    g.setColour (juce::Colours::white.withAlpha (inOn ? 0.75f : 0.25f));
    g.fillEllipse (lc.x - 3.2f, lc.y - 3.8f, 3.4f, 2.4f);
    text (g, "IN", Theme::sport (17.0f), kIn.withTrimmedLeft (40).translated (0, -0.5f), juce::Justification::centredLeft, Theme::print.withAlpha (inOn ? 1.0f : 0.5f), 1.5f);

    const int mode = (int) proc.apvts.getRawParameterValue ("mode")->load();
    const int rate = (int) proc.apvts.getRawParameterValue ("rate")->load();
    for (const auto& w : words())
    {
        const bool sel = w.id == "mode" + juce::String (mode) || w.id == "rate" + juce::String (rate);
        const bool hov = w.id == hover;
        text (g, w.text, Theme::sport (14.0f), w.box, juce::Justification::centredLeft,
              sel ? Theme::accent : Theme::print.withAlpha (hov ? 0.95f : 0.5f), 1.2f);
        if (sel)
        {
            g.setColour (Theme::accent);
            g.fillRect (w.box.getX() - 9.0f, w.box.getCentreY() - 2.5f, 5.0f, 5.0f);
        }
    }

    // Hover summary (signature 5): bottom left, inside the panel.
    const auto line = hoverText (hover);
    if (line.isNotEmpty()) text (g, line, Theme::label (13.0f), kHoverStrip, juce::Justification::centredLeft, Theme::ink.withAlpha (0.85f));

    // the SubverseLab icon in black print on the body
    g.setColour (Theme::ink.withAlpha (hover == "icon" ? 1.0f : 0.8f));
    g.drawImage (mark, iconBox (mark), juce::RectanglePlacement::centred, true);
}

void JoggerEditor::paintTrack (juce::Graphics& g)
{
    g.setImageResamplingQuality (juce::Graphics::highResamplingQuality);
    g.setOpacity (1.0f);
    g.drawImage (screen.picture(), kTube);

    // the dial: the presets in their groups, the red needle on the one that is loaded
    const auto& list = svl::jogger::presets();
    const int over = hover.startsWith ("station") ? hover.getTrailingIntValue() : -1;
    const float y0 = kDial.getY(), y1 = kDial.getBottom();
    for (int i = 0; i < (int) list.size(); ++i)
    {
        const bool first = i == 0 || juce::String (list[(size_t) i].group) != list[(size_t) i - 1].group;
        const float x = stationX (i), h = first ? 10.0f : 6.5f;
        g.setColour (i == over ? Theme::accent : Theme::print.withAlpha (first ? 0.85f : 0.5f));
        g.fillRect (x - 0.6f, y1 - 1.5f - h, 1.2f, h);
        if (first && i > 0) text (g, list[(size_t) i].group, Theme::sport (10.0f), R (x - 1.0f, y0 - 0.5f, 60, 12), juce::Justification::centredLeft, Theme::print.withAlpha (0.8f), 1.0f);
    }
    g.setColour (Theme::lamp.withAlpha (0.28f));
    g.fillRect (needle - 2.5f, y0 + 11.0f, 5.0f, y1 - y0 - 11.0f);
    g.setColour (Theme::lamp.brighter (0.25f));
    g.fillRect (needle - 1.0f, y0 + 10.0f, 2.0f, y1 - y0 - 10.0f);
    for (int side : { -1, 1 })
    {
        const Pt c = dialEnd (side).getCentre(); const float d = (float) side;
        juce::Path a; a.addTriangle (c.x + 5.0f * d, c.y, c.x - 4.0f * d, c.y - 5.5f, c.x - 4.0f * d, c.y + 5.5f);
        g.setColour (hover == (side < 0 ? "prev" : "next") ? Theme::accent : Theme::print.withAlpha (0.8f));
        g.fillPath (a);
    }
}

void JoggerEditor::paintList (juce::Graphics& g)
{
    for (int i = 6; i > 0; --i) { g.setColour (juce::Colours::black.withAlpha (0.07f)); g.fillRoundedRectangle (kList.expanded ((float) i * 2.0f).translated (0, 4), 12.0f + (float) i); }
    g.setColour (juce::Colour (0xff161617));
    g.fillRoundedRectangle (kList, 12.0f);
    g.setColour (juce::Colours::white.withAlpha (0.14f));
    g.drawRoundedRectangle (kList.reduced (0.5f), 12.0f, 1.0f);
    const auto& list = svl::jogger::presets();
    for (int i = 0; i < (int) list.size(); ++i)
    {
        const auto r = listRow (i);
        if (i % 6 == 1) text (g, list[(size_t) i].group, Theme::sport (12.0f), r.translated (0, -21), juce::Justification::centredLeft, Theme::accent, 1.5f);
        const bool on = i == proc.preset(), hov = hover == "station" + juce::String (i);
        if (on || hov) { g.setColour (on ? Theme::accent : juce::Colours::white.withAlpha (0.10f)); g.fillRoundedRectangle (r.expanded (6, -0.5f), 4.0f); }
        text (g, list[(size_t) i].name, Theme::label (13.0f), r, juce::Justification::centredLeft, on ? Theme::ink : Theme::print.withAlpha (hov ? 1.0f : 0.85f));
    }
}

void JoggerEditor::paintOverChildren (juce::Graphics& g)
{
    if (listOpen) paintList (g);
    if (helpOpen) paintHelp (g);
}

void JoggerEditor::paintHelp (juce::Graphics& g)
{
    // Signature 4: help opens in place, over the panel; the window never grows.
    g.setColour (juce::Colours::black.withAlpha (0.55f));
    g.fillAll();
    struct Note { R box; Pt to; const char* text; };
    const Note notes[] = {
        { R (60, 160, 290, 0), { 204, 300 }, "The picture is played by the input: a mouth, a kit, strings or keys, by the kind of preset. The snow on it is the dirt: none is a clean picture. No input: a still line. Click the name for the preset list." },
        { R (60, 104, 290, 0), { 120, 90 }, "The presets, as stations: click one, or use the arrows. A star after the name means a knob has left the preset." },
        { R (420, 84, 236, 0), { 508, 190 }, "DRIVE: saturation in the character of the engines that are up; quiet comes up, loud is held. BIAS: warmer." },
        { R (716, 84, 236, 0), { 834, 160 }, "TRACE: the input bends its own timing around TONE. PINCH: wide. CRACKLE: ticks." },
        { R (30, 356, 204, 0), { 78, 440 }, "GRIT: the input shaken at FREQ; NOISE, WIDE or SINE." },
        { R (258, 356, 260, 0), { 306, 440 }, "CRUSH: the input cut down to DOWN Hz and BITS. JITTER shakes its clock." },
        { R (542, 340, 278, 0), { 590, 440 }, "JOG: the beat moves the dirt. RATE is the step; SHAPE short hits to long swells; SWING pushes every second step late." },
        { R (834, 340, 146, 0), { 886, 440 }, "MIX: input against processed. OUT: level." },
        { R (640, 14, 170, 0), { 858, 37 }, "IN: on or off. Off gives the input back untouched." },
    };
    const auto f = Theme::fine (12.0f);
    for (const auto& n : notes)
    {
        juce::GlyphArrangement ga;
        ga.addJustifiedText (f, juce::String (juce::CharPointer_UTF8 (n.text)), n.box.getX() + 12, n.box.getY() + 10 + f.getAscent(), n.box.getWidth() - 24, juce::Justification::left);
        const auto box = n.box.withHeight (ga.getBoundingBox (0, -1, true).getBottom() - n.box.getY() + 10);
        g.setColour (Theme::accent);
        g.drawLine (juce::Line<float> (box.getCentre(), n.to), 1.5f);
        g.fillEllipse (n.to.x - 3.5f, n.to.y - 3.5f, 7, 7);
        g.setColour (Theme::print);
        g.fillRoundedRectangle (box, 6.0f);
        g.setColour (Theme::ink);
        ga.draw (g);
    }
    text (g, "CLICK ANYWHERE OR PRESS ESC TO CLOSE", Theme::mono (11.0f), R (0, 532, (float) kW, 20), juce::Justification::centred, Theme::print);
}

//==============================================================================
bool JoggerEditor::keyPressed (const juce::KeyPress& k)
{
    if (k == juce::KeyPress::escapeKey && (helpOpen || listOpen)) { listOpen = false; setHelpOpen (false); return true; }
    if (! helpOpen && (k == juce::KeyPress::leftKey || k == juce::KeyPress::rightKey)) { clickAt (wordCentre (k == juce::KeyPress::leftKey ? "prev" : "next")); return true; }
    const bool done = svl::handleUndoKey (proc.undo, k);
    if (done) proc.followUndo();
    return done;
}

void JoggerEditor::mouseDown (const juce::MouseEvent& e)
{
    svl::takeFocusOnClick (*this, e);
    if (e.originalComponent != this) return;
    clickAt (e.position);
}

void JoggerEditor::mouseUp (const juce::MouseEvent& e)
{
    // The panel's one outbound link: the icon opens the JOGGERNOISE manual (owner rule 14 Nov 2026).
    if (e.originalComponent == this && ! helpOpen && iconBox (mark).contains (e.position) && e.mouseWasClicked())
        juce::URL (kManualUrl).launchInDefaultBrowser();
}

void JoggerEditor::mouseMove (const juce::MouseEvent& e)
{
    juce::String id;
    for (const auto& b : bound) if (e.originalComponent == b.knob) id = b.param->getParameterID();
    if (id.isEmpty()) id = hitId (e.getEventRelativeTo (this).position);
    if (id != hover)
    {
        hover = id;
        const bool link = id == "icon" || id == "in" || id == "help" || id.startsWith ("mode") || id.startsWith ("rate") || id.startsWith ("station") || id == "prev" || id == "next" || id == "name";
        setMouseCursor (link ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor);
        repaint();
    }
}

void JoggerEditor::mouseExit (const juce::MouseEvent& e)
{
    if (! getLocalBounds().contains (e.getEventRelativeTo (this).getPosition())) { hover = {}; repaint(); }
}
