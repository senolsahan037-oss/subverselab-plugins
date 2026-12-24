#include "PluginEditor.h"
#include "Theme.h"
#include "BinaryData.h"

namespace
{
constexpr int kW = 1100, kH = 640;
constexpr float kStart = juce::MathConstants<float>::pi * 1.25f, kEnd = juce::MathConstants<float>::pi * 2.75f;

// The screen's own colours, taken from the approved render.
const juce::Colour lcdOn { 0xffDFF1ED }, lcdDim { 0xff7FB3A8 }, lcdGrid { 0xff4F6864 }, lcdWarm { 0xffF3E1CB }, lcdFaint { 0xff3F6A62 };
const juce::Colour printInk { 0xff2A2524 }, pointer { 0xffC9A767 };

void tracked (juce::Graphics& g, const juce::String& s, juce::Font f, juce::Rectangle<float> r, juce::Justification j, float tracking)
{
    g.setFont (f.withExtraKerningFactor (tracking));
    g.drawText (s, r, j, false);
}

int choice (KasetProcessor& p, const char* id) { return (int) p.apvts.getRawParameterValue (id)->load(); }
bool on (KasetProcessor& p, const char* id) { return p.apvts.getRawParameterValue (id)->load() > 0.5f; }

#if SVL_LICENSING
/** The activation card wears the panel's own palette and its embedded typefaces. */
svl::LicenseOverlay::Style licenseStyle()
{
    svl::LicenseOverlay::Style s;
    s.panel = Theme::panel;       s.panelDeep = Theme::panelDeep;  s.ink = Theme::ink;
    s.capCream = Theme::capCream; s.gold = Theme::gold;            s.goldDark = Theme::goldDark;
    s.screen = Theme::screen;     s.vfd = Theme::vfd;              s.danger = Theme::danger;
    s.legend = [] (float size) { return Theme::legend (size); };
    s.fine   = [] (float size) { return Theme::fine (size); };
    s.mono   = [] (float size) { return Theme::mono (size); };
    return s;
}
#endif

} // namespace

//==============================================================================
PanelArt::PanelArt()
    : base (juce::ImageFileFormat::loadFrom (BinaryData::panel_base_jpg, BinaryData::panel_base_jpgSize)),
      atlas (juce::ImageFileFormat::loadFrom (BinaryData::panel_parts_png, BinaryData::panel_parts_pngSize)),
      mark (juce::ImageFileFormat::loadFrom (BinaryData::mark_cream_png, BinaryData::mark_cream_pngSize)),
      hub (atlas.getClippedImage ({ parts::hub.downlit[0], parts::hub.downlit[1], parts::hub.w * 2, parts::hub.h * 2 }))
{
}

void PanelArt::draw (juce::Graphics& g, const int (&at)[2], const parts::Part& p, juce::Point<int> origin) const
{
    if (at[0] < 0) return;
    g.setImageResamplingQuality (juce::Graphics::highResamplingQuality);
    g.drawImage (atlas, p.x - origin.x, p.y - origin.y, p.w, p.h, at[0], at[1], p.w * 2, p.h * 2);
}

//==============================================================================
KasetLookAndFeel::KasetLookAndFeel()
{
    // Nothing on the panel asks the system for a font.
    setDefaultSansSerifTypeface (faces->regular);
}

void KasetLookAndFeel::drawRotarySlider (juce::Graphics& g, int x, int y, int w, int h, float, float startAngle, float endAngle, juce::Slider& s)
{
    // The knob itself is in the plate; only its pointer turns.
    const juce::Point<float> c ((float) x + (float) w * 0.5f, (float) y + (float) h * 0.5f);
    const auto* knob = dynamic_cast<GlideKnob*> (&s);
    const float a = startAngle + (knob != nullptr ? knob->drawn() : 0.0f) * (endAngle - startAngle);
    juce::Path line;
    line.addRectangle (-1.5f, -28.5f, 3.0f, 20.0f);
    const auto turn = juce::AffineTransform::rotation (a).translated (c.x, c.y);
    g.setColour (juce::Colours::black.withAlpha (0.22f));
    g.fillPath (line, turn.translated (0.7f, 0.9f));
    g.setColour (pointer);
    g.fillPath (line, turn);
    // In BYPASS the knobs still move but the tape is out of the path: say so by dimming them.
    if ((bool) s.getProperties()["bypassed"])
    {
        g.setColour (juce::Colour (0xff0A211E).withAlpha (0.45f));
        g.fillEllipse (c.x - 40.5f, c.y - 40.5f, 81.0f, 81.0f);
    }
}

//==============================================================================
void GlideKnob::tick (bool visible)
{
    const float to = target();
    if (juce::exactlyEqual (to, shown)) { returning = byHand = false; return; }
    const bool follow = ! visible || shown < 0.0f || byHand || (isMouseButtonDown() && ! returning);
    const float left = to - shown, step = 0.01f;   // one grid step: a hundredth of the travel
    if (follow || std::abs (left) <= step) shown = to;
    else shown += juce::jmax (step, std::abs (left) * 0.3f) * (left > 0.0f ? 1.0f : -1.0f);
    if (juce::exactlyEqual (to, shown)) returning = false;
    byHand = false;
    repaint();
}

void GlideKnob::mouseDoubleClick (const juce::MouseEvent& e)
{
    returning = true;   // the product sets this value, so the pointer glides there although the button is down
    juce::Slider::mouseDoubleClick (e);
}

void GlideKnob::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
{
    byHand = true;
    juce::Slider::mouseWheelMove (e, w);
}

//==============================================================================
void PanelKey::paintButton (juce::Graphics& g, bool over, bool down)
{
    const bool lit = lamp && getToggleState(), pressed = getToggleState() || down;
    if (pressed || lit) art->draw (g, pressed ? (lit ? part.downlit : part.down) : part.lit, part, getPosition());
    if (over && ! pressed)
    {
        g.setColour (juce::Colours::white.withAlpha (0.05f));
        g.fillRoundedRectangle (getLocalBounds().toFloat().reduced (8.0f, 9.0f), 2.0f);
    }
}

//==============================================================================
namespace screenmap   // the glass is 412 x 116 at (384, 72); everything below is measured from its corner
{
constexpr float x20 = 20.0f, xPerDecade = 124.0f, yZero = 42.0f, pxPerDb = 2.1f, top = 24.0f, bottom = 74.0f;
static float xOf (float hz) { return x20 + xPerDecade * std::log10 (hz / 20.0f); }
constexpr float tabX[] { 82.0f, 206.0f, 330.0f };
constexpr float tabY = 102.0f;
}

int ResponseScreen::tabAt (juce::Point<int> p) const
{
    if (p.y < 88 || p.y > 115) return -1;
    for (int i = 0; i < 3; ++i) if (std::abs ((float) p.x - screenmap::tabX[i]) < 60.0f) return i;
    return -1;
}

void ResponseScreen::mouseDown (const juce::MouseEvent& e)
{
    if (const int t = tabAt (e.getPosition()); t >= 0)
        svl::setParamAsGesture (proc.apvts.getParameter ("tape"), (float) t);   // one click = one undo step
}

void ResponseScreen::sync()
{
    const int now = choice (proc, "generation") + 10 * choice (proc, "tape") + 100 * (on (proc, "play") ? 1 : 0);
    if (now != seen) { seen = now; repaint(); }
}

void ResponseScreen::paint (juce::Graphics& g)
{
    using namespace screenmap;
    const int gen = choice (proc, "generation"), tape = choice (proc, "tape");
    const bool engaged = on (proc, "play");
    g.setColour (lcdDim);
    tracked (g, "RESPONSE", Theme::legend (8.4f), { 14.0f, 6.0f, 120.0f, 12.0f }, juce::Justification::centredLeft, 0.12f);
    g.setColour (lcdWarm);
    tracked (g, engaged ? KasetProcessor::generationNames[gen] : juce::String ("BYPASS"), Theme::legend (8.6f), { 248.0f, 6.0f, 150.0f, 12.0f }, juce::Justification::centredRight, 0.10f);

    g.setColour (lcdGrid);
    for (float hz : { 50.0f, 100.0f, 200.0f, 500.0f, 1000.0f, 2000.0f, 5000.0f, 10000.0f }) g.fillRect (xOf (hz) - 0.5f, top, 1.0f, bottom - top);
    for (float db : { 0.0f, -12.0f }) g.fillRect (x20, yZero - db * pxPerDb - 0.5f, xOf (20000.0f) - x20, 1.0f);
    g.setColour (lcdDim);
    tracked (g, "0", Theme::mono (7.0f), { 6.0f, yZero - 5.0f, 10.0f, 10.0f }, juce::Justification::centred, 0.0f);
    tracked (g, "-12", Theme::mono (7.0f), { 0.0f, yZero + 12.0f * pxPerDb - 5.0f, 18.0f, 10.0f }, juce::Justification::centred, 0.0f);
    for (auto [hz, name] : { std::pair<float, const char*> { 100.0f, "100" }, { 1000.0f, "1k" }, { 10000.0f, "10k" } })
        tracked (g, name, Theme::mono (7.4f), { xOf (hz) - 20.0f, 76.0f, 40.0f, 10.0f }, juce::Justification::centred, 0.0f);

    auto curve = [&] (int t)
    {
        juce::Path p;
        const float sr = (float) (proc.getSampleRate() > 0.0 ? proc.getSampleRate() : 48000.0);
        for (int i = 0; i <= 186; ++i)
        {
            const float x = x20 + 2.0f * (float) i, hz = 20.0f * std::pow (10.0f, (x - x20) / xPerDecade);
            const float y = juce::jlimit (top, bottom + 20.0f, yZero - pxPerDb * (engaged ? kaset::KasetEngine::responseDb (hz, gen + 1, (kaset::TapeType) t, sr) : 0.0f));
            i == 0 ? p.startNewSubPath (x, y) : p.lineTo (x, y);
        }
        return p;
    };
    g.saveState();
    g.reduceClipRegion (juce::Rectangle<float> (0.0f, top - 2.0f, (float) getWidth(), bottom - top + 2.0f).toNearestInt());   // the curve leaves the graph at the bottom instead of running along it
    if (engaged)
        for (int t = 0; t < 3; ++t)
            if (t != tape) { g.setColour (lcdFaint); g.strokePath (curve (t), juce::PathStrokeType (1.1f)); }
    g.setColour (engaged ? lcdOn : lcdDim);
    g.strokePath (curve (tape), juce::PathStrokeType (2.4f, juce::PathStrokeType::curved));
    g.restoreState();

    for (int i = 0; i < 3; ++i)
    {
        g.setColour (i == tape ? lcdWarm : lcdOn);
        tracked (g, KasetProcessor::tapeNames[i].toUpperCase(), Theme::legend (9.4f), { tabX[i] - 50.0f, tabY - 7.0f, 100.0f, 14.0f }, juce::Justification::centred, 0.10f);
        if (i == tape) g.drawRect (juce::Rectangle<float> (tabX[i] - 50.0f, tabY - 10.0f, 100.0f, 20.0f), 1.3f);
        g.setColour (lcdGrid);
        if (i > 0) g.fillRect ((tabX[i - 1] + tabX[i]) * 0.5f - 0.5f, tabY - 7.0f, 1.0f, 14.0f);
    }
}

//==============================================================================
void CopyKeys::mouseDown (const juce::MouseEvent& e)
{
    const int i = juce::jlimit (0, 3, (int) (e.position.x / 57.0f)), gen = choice (proc, "generation");
    svl::setParamAsGesture (proc.apvts.getParameter ("generation"), (float) (gen == i + 1 ? i : i + 1));   // one click = one undo step
}

void CopyKeys::sync()
{
    const int now = choice (proc, "generation");
    if (now != seen) { seen = now; repaint(); }
}

void CopyKeys::paint (juce::Graphics& g)
{
    static const parts::Part* key[] { &parts::copy0, &parts::copy1, &parts::copy2, &parts::copy3 };
    for (int i = 0; i < choice (proc, "generation"); ++i) art->draw (g, key[i]->downlit, *key[i], getPosition());
}

//==============================================================================
DeckKeyButton::DeckKeyButton (KasetProcessor& p, KasetProcessor::DeckKey k) : proc (p), key (k) {}

bool DeckKeyButton::isDown() const
{
    using K = KasetProcessor::DeckKey;
    const bool stopped = on (proc, "stop");
    const int wind = proc.uiWind.load();
    switch (key)
    {
        case K::rew:  return wind < 0 && ! stopped;
        case K::ffwd: return wind > 0 && ! stopped;
        case K::play: return wind == 0 && ! stopped;
        case K::stop:   return stopped || held;
        case K::tangle: case K::flip: case K::half: case K::crinkle: return on (proc, KasetProcessor::heldKeyId (key)) || held;
    }
    return false;
}

void DeckKeyButton::mouseDown (const juce::MouseEvent& e)
{
    if (! e.mods.isLeftButtonDown()) return;
    held = true;
    proc.pressDeckKey (key);
    repaint();
}

void DeckKeyButton::release()
{
    if (! held) return;
    held = false;
    proc.releaseDeckKey (key);
    repaint();
}

void DeckKeyButton::sync()
{
    const bool now = isDown();
    if (now != shown) { shown = now; repaint(); }
}

void DeckKeyButton::paint (juce::Graphics& g)
{
    static const parts::Part* arts[] { &parts::deckRew, &parts::deckPlay, &parts::deckFfwd, &parts::deckStop, &parts::deckTangle, &parts::deckFlip, &parts::deckHalf, &parts::deckCrinkle };
    const auto& p = *arts[(int) key];
    const bool lit = key == KasetProcessor::DeckKey::play && isDown();
    if (isDown() || held) art->draw (g, lit ? p.downlit : p.down, p, { p.x, p.y });
}

//==============================================================================
CassetteWell::CassetteWell (KasetProcessor& p, int number) : proc (p), index (number) {}

bool CassetteWell::plays() const      { return index < KasetProcessor::cassettesPlaying (choice (proc, "generation")); }
bool CassetteWell::headOnTape() const { return plays() && proc.uiWind.load() == 0 && ! on (proc, "stop"); }

namespace well   // measured from the component's corner; the cassette is centred at x = 99
{
constexpr float hubL = 66.44f, hubR = 131.56f, hubY = 70.0f;
const juce::Rectangle<int> window { 51, 57, 96, 25 };
}

void CassetteWell::advance (float seconds)
{
    const bool running = plays() && proc.uiRunning.load();
    if (const float speed = running ? proc.uiReelSpeed.load() : 0.0f; speed != 0.0f)
    {
        // Drawn at 30 frames a second: past 4 turns a second the six teeth would seem to stand or run backwards.
        angle += seconds * juce::MathConstants<float>::twoPi * juce::jlimit (-2.3f, 2.3f, 0.62f * speed);
        angle = std::fmod (angle + juce::MathConstants<float>::twoPi, juce::MathConstants<float>::twoPi);
        tapeSeconds = proc.uiTapeSeconds.load();
        repaint (well::window);
    }
    const int now = (running ? 1 : 0) + (headOnTape() ? 2 : 0) + 4 * choice (proc, "tape");   // lamp, head, label
    if (now != seen) { seen = now; repaint(); }
}

void CassetteWell::paint (juce::Graphics& g)
{
    static const parts::Part* lamps[] { &parts::lamp0, &parts::lamp1, &parts::lamp2, &parts::lamp3 };
    static const parts::Part* heads[] { &parts::head0, &parts::head1, &parts::head2, &parts::head3 };
    if (plays() && proc.uiRunning.load()) art->draw (g, lamps[index]->lit, *lamps[index], getPosition());
    if (headOnTape()) art->draw (g, heads[index]->down, *heads[index], getPosition());

    // The label says which tape is in.
    static const char* typeName[] { "TYPE I  NORMAL", "TYPE II  CHROME", "TYPE IV  METAL" };
    g.setColour (printInk);
    tracked (g, typeName[juce::jlimit (0, 2, choice (proc, "tape"))], Theme::fine (5.6f), { 28.6f, 83.0f, 80.0f, 10.0f }, juce::Justification::centredLeft, 0.14f);

    // Tape packs in the window: what one gives, the other takes (a C-60 side is 30 minutes).
    const float progress = (float) std::fmod (juce::jmax (0.0, tapeSeconds) / 1800.0, 1.0);
    const juce::Point<float> hubs[2] { { well::hubL, well::hubY }, { well::hubR, well::hubY } };
    g.saveState();
    g.reduceClipRegion (well::window);
    for (int k = 0; k < 2; ++k)
    {
        constexpr float empty = 10.6f, full = 22.9f;
        const float fill = k == 0 ? 1.0f - progress : progress, r = std::sqrt (empty * empty + (full * full - empty * empty) * fill);
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xff4A2E24), hubs[k].x, hubs[k].y, juce::Colour (0xff5F3C2E), hubs[k].x + r, hubs[k].y, true));
        g.fillEllipse (hubs[k].x - r, hubs[k].y - r, r * 2.0f, r * 2.0f);
    }
    g.restoreState();
    for (auto h : hubs)
    {
        g.saveState();
        g.addTransform (juce::AffineTransform::rotation (angle, h.x, h.y));
        juce::Path round;
        round.addEllipse (h.x - 8.1f, h.y - 8.1f, 16.2f, 16.2f);
        g.reduceClipRegion (round);
        g.setImageResamplingQuality (juce::Graphics::highResamplingQuality);
        g.drawImage (art->hub, juce::Rectangle<float> (h.x - 10.0f, h.y - 10.0f, 20.0f, 20.0f), juce::RectanglePlacement::stretchToFit, false);
        g.restoreState();
    }
}

//==============================================================================
//==============================================================================
//==============================================================================
void HelpNotes::paint (juce::Graphics& g)
{
    g.fillAll (juce::Colour (0xff04100E).withAlpha (0.5f));
    struct Note { float x, y, w, h; const char *head, *text; };
    static const Note notes[] {
        { 40, 84, 324, 88, "SIGNAL PATH, LEVEL", "TAPE sends the sound through the cassette, BYPASS lets it pass untouched. AUTO GAIN keeps the loudness the same whatever the tape does to it." },
        { 392, 84, 396, 88, "RESPONSE", "What the tape in use does to the tone. Click NORMAL, CHROME or METAL to change the tape; the two faint lines are the other ones." },
        { 816, 60, 252, 118, "COPIES, TRACK", "Each key down is one more copy of a copy: 1ST runs one cassette, 2ND two. Click the last lit key to take it off; with none down you hear the MASTER and all four run. TRACK keeps the delay low while you record." },
        { 52, 246, 232, 92, "RECORD", "INPUT is the level going onto the tape, SATURATION how hard the tape is hit." },
        { 307, 246, 232, 92, "TRANSPORT", "WOW is the slow drift of the motor, FLUTTER the fast tremble." },
        { 562, 246, 232, 92, "TAPE", "HISS is the noise of each copy, WEAR the dropouts of a used tape." },
        { 817, 246, 232, 92, "OUTPUT", "MIX blends the tape with the dry sound, OUTPUT sets the final level." },
        { 44, 392, 388, 132, "DECK KEYS", "Hold STOP and the tape sinks to a stand; let go and it carries on. F.FWD and REW wind until the tape catches up, or press PLAY to end it. Hold TANGLE and the tape gets caught: it winds itself up, never the same way twice. Hold FLIP and the deck turns the tape over: what just played runs backwards. HALF runs it at half speed; CRINKLE plays a crumpled stretch. The keys move every cassette that plays; its head touches the tape and its lamp is lit." },
        { 450, 420, 352, 104, "KNOBS", "Drag up or down, or use the wheel. Double-click returns a knob to its default. Cmd+Z undoes, Shift+Cmd+Z brings it back. Click anywhere to close these notes." },
    };
    for (auto& n : notes)
    {
        const juce::Rectangle<float> r (n.x, n.y, n.w, n.h);
        g.setColour (juce::Colour (0xff10211F).withAlpha (0.97f));
        g.fillRoundedRectangle (r, 5.0f);
        g.setColour (lcdGrid);
        g.drawRoundedRectangle (r.reduced (0.5f), 5.0f, 1.0f);
        auto in = r.reduced (12.0f, 9.0f);
        g.setColour (lcdWarm);
        tracked (g, n.head, Theme::legend (9.5f), in.removeFromTop (14.0f), juce::Justification::centredLeft, 0.14f);
        in.removeFromTop (3.0f);
        juce::AttributedString s;
        s.setJustification (juce::Justification::topLeft);
        s.setLineSpacing (1.5f);
        s.append (n.text, Theme::fine (12.5f), Theme::ink);
        s.draw (g, in);
    }
}

//==============================================================================
KasetEditor::KasetEditor (KasetProcessor& p)
    : AudioProcessorEditor (&p), proc (p), screen (p), copies (p)
#if SVL_LICENSING
    , licenseOverlay (p.license, licenseStyle())
#endif
{
    setLookAndFeel (&lnf);
    setOpaque (true);
    setWantsKeyboardFocus (true);
    addMouseListener (this, true);

    auto setPlay = [this] (bool in) { svl::setParamAsGesture (proc.apvts.getParameter ("play"), in ? 1.0f : 0.0f); };   // one click = one undo step
    tapeKey.onClick = [setPlay] { setPlay (true); };
    bypassKey.onClick = [setPlay] { setPlay (false); };
    autoKey.setClickingTogglesState (true);
    trackKey.setClickingTogglesState (true);
    autoAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (proc.apvts, "autoGain", autoKey);
    trackAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (proc.apvts, "track", trackKey);
    for (auto* c : std::initializer_list<juce::Component*> { &tapeKey, &bypassKey, &autoKey, &trackKey, &screen, &copies, &helpButton })
        addAndMakeVisible (*c);
    for (int i = 0; i < 4; ++i)
    {
        cassettes[i] = std::make_unique<CassetteWell> (p, i);
        addAndMakeVisible (*cassettes[i]);
    }
    for (int i = 0; i < 8; ++i)
    {
        deckKeys[i] = std::make_unique<DeckKeyButton> (p, (KasetProcessor::DeckKey) i);
        addAndMakeVisible (*deckKeys[i]);
    }
    helpButton.setMouseCursor (juce::MouseCursor::PointingHandCursor);

    const std::tuple<const char*, const char*, const char*> ids[] {
        { "input", "INPUT", "level going onto the tape" }, { "drive", "SATURATION", "how hard the tape is hit" },
        { "wow", "WOW", "slow drift of the tape speed" }, { "flutter", "FLUTTER", "fast tremble of the tape speed" },
        { "hiss", "HISS", "tape noise, added by every copy" }, { "wear", "WEAR", "worn tape: the sound drops out now and then" },
        { "mix", "MIX", "tape against the dry sound" }, { "output", "OUTPUT", "final level" }
    };
    for (auto [id, name, what] : ids)
    {
        auto k = std::make_unique<Knob>();
        k->id = id; k->name = name; k->what = what;
        k->slider.setSliderStyle (juce::Slider::RotaryVerticalDrag);
        k->slider.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
        k->slider.setRotaryParameters (kStart, kEnd, true);
        k->attachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (proc.apvts, id, k->slider);
        addAndMakeVisible (k->slider);
        knobs.push_back (std::move (k));
    }

    addAndMakeVisible (markLink);
    markLink.setTooltip ({});   // the hover line says it
    noticeLine.setStyle ({ Theme::legend (8.5f), Theme::ink, lcdWarm, juce::Colour (0xff10211F), lcdGrid, 1.5f, 0.0f, 14.0f });
    addChildComponent (noticeLine);   // shows itself only when there is something to say
    addChildComponent (help);

    setSize (kW, kH);
    lastTick = juce::Time::getMillisecondCounterHiRes();
    timerCallback();
#if SVL_LICENSING
    // Licence: the card covers the panel until the plugin is activated; LICENSE reopens it.
    licenseButton.setColour (juce::TextButton::buttonColourId, juce::Colours::transparentBlack);
    licenseButton.setColour (juce::TextButton::textColourOffId, Theme::ink.withAlpha (0.6f));
    licenseButton.onClick = [this] { licenseOverlay.refresh(); licenseOverlay.setVisible (true); licenseOverlay.toFront (true); };
    addAndMakeVisible (licenseButton);
    addChildComponent (licenseOverlay);
    licenseOverlay.setVisible (! proc.license.isLicensed());
#endif
    startTimerHz (30);
}

KasetEditor::~KasetEditor()
{
    setLookAndFeel (nullptr);
}

bool KasetEditor::keyPressed (const juce::KeyPress& key)
{
#if SVL_LICENSING
    if (licenseOverlay.isVisible())
        return false;
#endif
    if (key == juce::KeyPress::escapeKey && help.isVisible()) { help.setVisible (false); return true; }
    return svl::handleUndoKey (proc.undo, key);
}

void KasetEditor::mouseDown (const juce::MouseEvent& e)
{
#if SVL_LICENSING
    if (licenseOverlay.isVisible())
        return;
#endif
    if (e.originalComponent == &helpButton) { help.setVisible (true); help.toFront (false); }
    svl::takeFocusOnClick (*this, e);
}

juce::String KasetEditor::hoverAt (juce::Point<int> at)
{
    const juce::String dot = juce::String::fromUTF8 ("   \xc2\xb7   ");
    auto state = [&] (const char* id) { return on (proc, id) ? "on" : "off"; };
    auto* c = getComponentAt (at);
    if (c == nullptr || c == this) return {};
    for (auto& k : knobs)
        if (c == &k->slider)
        {
            const auto id = k->id;
            const double v = k->slider.getValue();
            const bool db = id == "input" || id == "output";
            return k->name + dot + k->what + dot + (db ? (v > 0.0 ? "+" : "") + juce::String (v, 1) + " dB" : id == "mix" ? juce::String (juce::roundToInt (v * 100.0)) + " %" : juce::String (v * 10.0, 1));
        }
    if (c == &tapeKey)    return "TAPE" + dot + "the sound goes through the cassette" + dot + state ("play");
    if (c == &bypassKey)  return "BYPASS" + dot + "the sound passes untouched" + dot + (on (proc, "play") ? "off" : "on");
    if (c == &autoKey)    return "AUTO GAIN" + dot + "keeps the loudness the same" + dot + state ("autoGain");
    if (c == &trackKey)   return "TRACK" + dot + "low latency for recording" + dot + state ("track");
    if (c == &copies)     return "COPIES" + dot + "how many times the tape was copied" + dot + KasetProcessor::generationNames[choice (proc, "generation")];
    if (c == &screen)
    {
        const int t = screen.tabAt (screen.getLocalPoint (this, at));
        return t < 0 ? "RESPONSE" + dot + "what this tape does to the tone" : KasetProcessor::tapeNames[t].toUpperCase() + dot + "tape type" + dot + (t == choice (proc, "tape") ? "in the deck" : "click to put it in");
    }
    for (int i = 0; i < 8; ++i)
    {
        static const char* line[] { "winds the tape back, then plays on", "runs the tape", "winds the tape forward, then plays on", "hold: the tape sinks to a stand",
                                    "hold: the tape gets caught and tangles", "hold: the deck turns the tape over, it runs backwards",
                                    "hold: the tape runs at half speed", "hold: a crumpled stretch of tape crosses the head" };
        static const char* names[] { "REW", "PLAY", "F.FWD", "STOP", "TANGLE", "FLIP", "HALF", "CRINKLE" };
        if (c == deckKeys[i].get())  return names[i] + dot + line[i] + dot + (deckKeys[i]->isDown() ? "down" : "up");
    }
    for (int i = 0; i < 4; ++i)
    {
        static const char* copy[] { "first copy", "second copy", "third copy", "fourth copy" };
        if (c == cassettes[i].get()) return "CASSETTE " + juce::String (i + 1) + dot + copy[i] + dot + (cassettes[i]->plays() ? "in use" : "not in use");
    }
    if (c == &helpButton) return "?" + dot + "what everything here does";
    if (c == &markLink)   return "SUBVERSELAB" + dot + "opens the manual";
    return {};
}

void KasetEditor::paint (juce::Graphics& g)
{
    g.setImageResamplingQuality (juce::Graphics::highResamplingQuality);
    g.drawImage (art->base, getLocalBounds().toFloat(), juce::RectanglePlacement::stretchToFit);
    // What the host is told, in samples (66 / 72 with TRACK on at 44.1 / 48 kHz, 660 / 720 off).
    g.setColour (lcdOn);
    tracked (g, juce::String (proc.getLatencySamples()) + " SMP", Theme::mono (10.0f), { 964.0f, 153.0f, 80.0f, 20.0f }, juce::Justification::centredRight, 0.0f);
    g.setColour (Theme::ink.withAlpha (0.88f));
    tracked (g, hoverLine, Theme::fine (9.6f), { 40.0f, 603.0f, 520.0f, 18.0f }, juce::Justification::centredLeft, 0.05f);
    g.setOpacity (0.9f);
    g.drawImage (art->mark, markArea(), juce::RectanglePlacement::centred);
    g.setOpacity (1.0f);
}

juce::Rectangle<float> KasetEditor::markArea() { return { 1032.0f, 602.0f, 28.0f, 20.0f }; }

// Owner, 24 Dec 2026: no REC LEVEL card, the bay runs the whole lower panel (docs/panel_v7/decks_v15.py), the four at equal pitch.
static constexpr int kCassetteCentre[4] { 164, 421, 679, 936 };

void KasetEditor::resized()
{
    markLink.setBounds (markArea().toNearestInt());
    noticeLine.setBounds (400, 603, 440, 18);   // right of the hover line's longest text, left of the icon
#if SVL_LICENSING
    licenseOverlay.setBounds (getLocalBounds());
    licenseButton.setBounds (900, 602, 70, 20);
#endif
    screen.setBounds (384, 72, 412, 116);
    copies.setBounds (828, 78, 228, 62);
    for (int i = 0; i < 4; ++i)
        cassettes[i]->setBounds (kCassetteCentre[i] - 99, 388, 198, 141);   // the door and the lamp over it (parts::lamp*, head*)
    for (int i = 0; i < 8; ++i)
        deckKeys[i]->setBounds (294 + 64 * i, 528, 64, 54);      // the piano keys (parts::deck*), centred under the bay
    helpButton.setBounds (1042, 24, 28, 28);
    help.setBounds (getLocalBounds());
    for (int i = 0; i < (int) knobs.size(); ++i)
        knobs[(size_t) i]->slider.setBounds (juce::Rectangle<int> (82, 82).withCentre ({ juce::roundToInt (103.75f + 127.5f * (float) i), 292 }));
}

void KasetEditor::timerCallback()
{
#if SVL_LICENSING
    if (! proc.license.isLicensed() && ! licenseOverlay.isVisible())
    {
        licenseOverlay.refresh();
        licenseOverlay.setVisible (true);
    }
#endif
    const double now = juce::Time::getMillisecondCounterHiRes();
    const float dt = (float) juce::jlimit (0.0, 0.2, (now - lastTick) / 1000.0);
    lastTick = now;
    for (auto& c : cassettes) c->advance (dt);
    for (auto& k : deckKeys) k->sync();
    screen.sync();
    copies.sync();
    for (auto& k : knobs) k->slider.tick (isShowing());

    const bool play = on (proc, "play");
    if ((int) play != lastPlay)
    {
        lastPlay = (int) play;
        tapeKey.setToggleState (play, juce::dontSendNotification);
        bypassKey.setToggleState (! play, juce::dontSendNotification);
        for (auto& k : knobs)
        {
            k->slider.getProperties().set ("bypassed", ! play);
            k->slider.repaint();
        }
    }
    if (proc.getLatencySamples() != lastLatency)
    {
        lastLatency = proc.getLatencySamples();
        repaint (900, 146, 156, 34);
    }
    if (isShowing())
    {
        // While a control is held the line stays on it, wherever the pointer has gone.
        auto line = hoverLine;
        if (! isMouseButtonDown (true)) line = isMouseOver (true) ? hoverAt (getMouseXYRelative()) : juce::String();
        else if (const auto from = juce::Desktop::getInstance().getMainMouseSource().getLastMouseDownPosition(); true) line = hoverAt (getLocalPoint (nullptr, from).roundToInt());
        if (line != hoverLine) { hoverLine = line; repaint (36, 600, 530, 24); }
    }
}
