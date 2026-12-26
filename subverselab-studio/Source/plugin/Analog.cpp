#include "Analog.h"
#include "BinaryData.h"

namespace jfui
{
FrontLook::FrontLook()
{
    using M = Modern; using P = juce::PopupMenu; using A = juce::AlertWindow; using T = juce::TextEditor;
    setColourScheme ({ M::panel, M::well, M::panel, M::line, M::label, M::panelHi, M::label, Pal::gold.withAlpha (0.25f), M::label });
    for (auto [id, c] : { std::pair<int, juce::Colour> { P::backgroundColourId, M::panel }, { P::textColourId, M::label }, { P::headerTextColourId, Pal::gold },
                          { P::highlightedBackgroundColourId, Pal::gold.withAlpha (0.22f) }, { P::highlightedTextColourId, M::label },
                          { A::backgroundColourId, M::panel }, { A::textColourId, M::label }, { A::outlineColourId, M::lineHi },
                          { T::backgroundColourId, M::well }, { T::textColourId, M::label }, { T::outlineColourId, M::line }, { T::focusedOutlineColourId, Pal::gold },
                          { T::highlightColourId, Pal::gold.withAlpha (0.3f) }, { T::highlightedTextColourId, M::label }, { juce::CaretComponent::caretColourId, M::label },
                          { juce::ComboBox::outlineColourId, M::line }, { juce::TextButton::buttonColourId, M::panelHi }, { juce::TextButton::textColourOffId, M::label }, { juce::TextButton::textColourOnId, M::label } })
        setColour (id, c);
}
juce::Font FrontLook::getPopupMenuFont() { return heros (15.0f); }
void FrontLook::drawPopupMenuBackground (juce::Graphics& g, int w, int h) { g.fillAll (Modern::panel); g.setColour (Modern::lineHi); g.drawRect (0, 0, w, h, 1); }
void FrontLook::drawAlertBox (juce::Graphics& g, juce::AlertWindow& w, const juce::Rectangle<int>&, juce::TextLayout& words)
{   // square to its edge like the list: JUCE's rounded box draws half of its line outside the window and leaves light specks in the corners
    drawPopupMenuBackground (g, w.getWidth(), w.getHeight());
    words.draw (g, w.getLocalBounds().reduced (1).withTop (30).toFloat());
}
juce::Font FrontLook::getAlertWindowTitleFont() { return heros (16.0f, true); }
juce::Font FrontLook::getAlertWindowMessageFont() { return heros (11.5f); }
juce::Font FrontLook::getAlertWindowFont() { return heros (10.5f); }                      // the fields' names: 14 px of room above each field
juce::Font FrontLook::getTextButtonFont (juce::TextButton&, int) { return heros (13.0f, true); }
void graphite (juce::PopupMenu& m) { const juce::SharedResourcePointer<FrontLook> look; m.setLookAndFeel (&look.get()); }
void graphite (juce::Component& c) { const juce::SharedResourcePointer<FrontLook> look; c.setLookAndFeel (&look.get()); }

namespace
{
juce::Image loadNamed (const juce::String& resource)
{
    int size = 0;
    if (const char* data = BinaryData::getNamedResource (resource.toRawUTF8(), size))
        return juce::ImageFileFormat::loadFrom (data, (size_t) size);
    return {};
}
std::unique_ptr<juce::ParameterAttachment> attach (juce::RangedAudioParameter* p, juce::Component* c)
{
    if (p == nullptr) return nullptr;
    juce::Component::SafePointer<juce::Component> sp (c);
    return std::make_unique<juce::ParameterAttachment> (*p, [sp] (float) { if (sp != nullptr) sp->repaint(); }, nullptr);
}
int plainIndex (juce::RangedAudioParameter* p) { return p == nullptr ? 0 : juce::roundToInt (p->convertFrom0to1 (p->getValue())); }
void drawPart (juce::Graphics& g, const juce::Image& img, juce::Rectangle<float> r)
{
    g.setImageResamplingQuality (juce::Graphics::highResamplingQuality);
    g.setOpacity (1.0f);
    g.drawImage (img, r);
}
} // namespace

namespace
{
/** 2.0 DRUM room (owner 8 Dec, "drum tarafını modernize edelim"): the 8 track rows move closer (54.6 -> 42 px a row), which
    frees the bottom of the grid module for the edit lane (VEL / ROLL / NOTE / SLIDE); PLAY grows, CLEAR joins PATTERN / CLIP */
void compactDrumRoom (juce::var& all)
{
    auto d = all["drum"];
    if (! d.isObject()) return;
    static constexpr double row0 = 157.3, k = 42.0 / 54.6;   // static: MSVC will not use a local constexpr in a capture-less lambda
    auto f = [] (double y) { return y < 135.0 ? y : row0 + (y - row0) * k; };
    for (auto key : { "knobs", "switches", "selectors", "steps", "leds", "tempo" })
        if (auto* a = d[key].getArray())
            for (auto& e : *a)
                if (auto* c = e["c"].getArray(); c != nullptr && c->size() > 1)
                {
                    c->set (1, f ((double) (*c)[1]));
                    if (juce::String (key) == "steps") e.getDynamicObject()->setProperty ("d", juce::jmin (36.0, (double) e["d"]));
                }
    auto moveRect = [&f] (juce::var& r)
    {
        if (auto* a = r.getArray(); a != nullptr && a->size() > 3)
            a->set (1, f ((double) (*a)[1] + (double) (*a)[3] * 0.5) - (double) (*a)[3] * 0.5);
    };
    if (auto* a = d["pickers"].getArray()) for (auto& e : *a) { auto r = e["rect"]; moveRect (r); }
    if (auto* a = d["windows"].getArray()) for (auto& e : *a) moveRect (e);
    if (auto* a = d["prints"].getArray()) for (auto& e : *a) e.getDynamicObject()->setProperty ("y", f ((double) e["y"]));
    if (auto* a = d["keys"].getArray())
        for (auto& e : *a)
        {
            const auto l = e["label"].toString();
            juce::Array<juce::var> r;
            if (l == "PATTERN") r = { 986, 12, 74, 18 };
            else if (l == "CLIP") r = { 986, 34, 74, 18 };
            else if (l == "CLEAR") r = { 986, 56, 74, 18 };
            else if (l == "PLAY") r = { 1068, 12, 74, 62 };
            else continue;
            e.getDynamicObject()->setProperty ("rect", r);
        }
}
} // namespace

const juce::var& doorsLayout()
{
    static const juce::var v = []
    {
        auto j = juce::JSON::parse (juce::String::fromUTF8 (BinaryData::doors_json, BinaryData::doors_jsonSize));
        compactDrumRoom (j);
        return j;
    }();
    return v;
}

const juce::Image& partImage (const juce::String& name)
{
    static std::map<juce::String, juce::Image> cache;
    auto& img = cache[name];
    if (! img.isValid()) img = loadNamed (name + "_png");
    return img;
}

juce::Rectangle<int> partBox (const juce::var& c, float d)
{
    const float cx = (float) (double) c[0], cy = (float) (double) c[1];
    const int s = juce::roundToInt (d + 6.0f);
    return { juce::roundToInt (cx - s * 0.5f), juce::roundToInt (cy - s * 0.5f), s, s };
}

//==============================================================================
BatSwitch::BatSwitch (JingFangProcessor& p, const juce::String& id, int pos, int up, int down, int mid)
    : param (p.apvts.getParameter (id)), positions (pos), upV (up), downV (down), midV (mid)
{
    attachment = attach (param, this);
    setMouseCursor (juce::MouseCursor::PointingHandCursor);
}

BatSwitch::BatSwitch (std::function<int()> get, std::function<void (int)> set, int pos)
    : getter (std::move (get)), setter (std::move (set)), positions (pos)
{
    setMouseCursor (juce::MouseCursor::PointingHandCursor);
}

int BatSwitch::position() const
{
    if (getter) return getter();
    const int v = plainIndex (param);
    if (v == upV) return 2;
    if (positions == 3 && v == midV) return 1;
    return 0;
}

void BatSwitch::setPosition (int p)
{
    if (setter) { setter (p); repaint(); return; }
    if (attachment == nullptr) return;
    attachment->setValueAsCompleteGesture ((float) (p == 2 ? upV : (p == 1 ? midV : downV)));
}

void BatSwitch::paint (juce::Graphics& g)
{
    const int p = position();
    // the physical lever, and a green LED above it while it is not down
    drawPart (g, partImage (p == 2 ? "switch_up" : (p == 1 ? "switch_mid" : "switch_down")), getLocalBounds().toFloat().reduced (3.0f));
    const auto c = juce::Point<float> ((float) getWidth() * 0.5f, 4.6f);
    if (p != 0) { g.setColour (kLed.withAlpha (0.3f)); g.fillEllipse (juce::Rectangle<float> (9.0f, 9.0f).withCentre (c)); }
    g.setColour (p != 0 ? kLed : juce::Colour (0xff1d2a22)); g.fillEllipse (juce::Rectangle<float> (4.5f, 4.5f).withCentre (c));
}

void BatSwitch::mouseUp (const juce::MouseEvent& e)
{
    // every click moves the lever (owner 18 Oct: "birçok buton işlevsiz": the old rule - upper half up, lower half down - did
    // nothing when the lever was already where the click was, which is where the lever is drawn)
    if (! isEnabled() || ! getLocalBounds().contains (e.getPosition())) return;
    const int cur = position();
    if (positions == 3) setPosition (cur == 1 ? 2 : (cur == 2 ? 0 : 1));   // mid -> high -> low -> mid
    else setPosition (cur == 2 ? 0 : 2);
}

//==============================================================================
ChickenSelector::ChickenSelector (JingFangProcessor& p, const juce::String& id, int n) : param (p.apvts.getParameter (id)), count (juce::jmax (2, n))
{
    attachment = attach (param, this);
    setMouseCursor (juce::MouseCursor::PointingHandCursor);
}

// position i = the parameter's lowest value + i (a choice: 0..n-1; drums.octave: -2..+2)
int ChickenSelector::index() const
{
    if (param == nullptr) return 0;
    const float lo = param->getNormalisableRange().start;
    return juce::jlimit (0, count - 1, juce::roundToInt (param->convertFrom0to1 (param->getValue()) - lo));
}
void ChickenSelector::setIndex (int i)
{
    if (attachment == nullptr) return;
    attachment->setValueAsCompleteGesture (param->getNormalisableRange().start + (float) juce::jlimit (0, count - 1, i));
}

void ChickenSelector::paint (juce::Graphics& g)
{
    const auto b = getLocalBounds().toFloat().reduced (3.0f);
    const float a = juce::degreesToRadians (-135.0f + 270.0f * (float) index() / (float) (count - 1));
    // the physical pointer knob, a lit dot at the chosen position
    const auto c = b.getCentre();
    const float R = b.getWidth() * 0.5f;
    for (int i = 0; i < count; ++i)
    {
        const float ai = juce::degreesToRadians (-135.0f + 270.0f * (float) i / (float) (count - 1));
        const auto pt = c.getPointOnCircumference (R - 1.5f, ai);
        const bool on = i == index();
        if (on) { g.setColour (kLed.withAlpha (0.3f)); g.fillEllipse (juce::Rectangle<float> (8.0f, 8.0f).withCentre (pt)); }
        g.setColour (on ? kLed : juce::Colour (0xff1d2a22));
        g.fillEllipse (juce::Rectangle<float> (on ? 4.2f : 3.0f, on ? 4.2f : 3.0f).withCentre (pt));
    }
    const auto kb = b.reduced (R * 0.22f);
    g.setColour (juce::Colours::black.withAlpha (0.35f)); g.fillEllipse (kb.reduced (kb.getWidth() * 0.12f).translated (kb.getWidth() * 0.03f, kb.getWidth() * 0.06f));
    g.setImageResamplingQuality (juce::Graphics::highResamplingQuality);
    g.drawImageTransformed (partImage ("chicken"), juce::AffineTransform::scale (kb.getWidth() / (float) partImage ("chicken").getWidth())
                                                     .rotated (a, kb.getWidth() * 0.5f, kb.getHeight() * 0.5f).translated (kb.getX(), kb.getY()));
}

void ChickenSelector::mouseDown (const juce::MouseEvent&) { dragFrom = index(); dragged = false; }
void ChickenSelector::mouseDrag (const juce::MouseEvent& e)
{
    const int steps = (int) std::round ((float) (e.getDistanceFromDragStartX() - e.getDistanceFromDragStartY()) / 18.0f);
    if (steps != 0) dragged = true;
    if (dragged) setIndex (dragFrom + steps);
}
void ChickenSelector::mouseUp (const juce::MouseEvent& e)
{
    if (dragged || ! getLocalBounds().contains (e.getPosition())) return;
    setIndex ((index() + (e.mods.isShiftDown() ? count - 1 : 1)) % count);
}
void ChickenSelector::mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails& w)
{
    if (w.deltaY != 0.0f) setIndex (index() + (w.deltaY > 0 ? 1 : -1));
}

//==============================================================================
int StepKey::paintState = -1;

StepKey::StepKey (JingFangProcessor& p, const juce::String& id, int n) : param (p.apvts.getParameter (id)), states (n)
{
    attachment = attach (param, this);
    setMouseCursor (juce::MouseCursor::PointingHandCursor);
}

int StepKey::state() const { return juce::jlimit (0, states - 1, plainIndex (param)); }
void StepKey::setState (int s) { if (attachment && s != state()) attachment->setValueAsCompleteGesture ((float) juce::jlimit (0, states - 1, s)); }

void StepKey::paint (juce::Graphics& g)
{
    const int s = state();
    drawPart (g, partImage (s == 0 ? "step_off" : (s == 1 ? "step_on" : "step_acc")), getLocalBounds().toFloat().reduced (3.0f));
    if (rollP != nullptr)
    {   // 2.0 DRUM room: a lit pad. The cap glows by velocity (on = soft green, accent = bright), the roll's hits are ticks along
        // the bottom (x2 / x3 / x4 bars, triplet = three dots), the pitch offset is a small number top right
        const auto cap = getLocalBounds().toFloat().reduced (getWidth() * 0.16f);
        if (s > 0)
        {
            const auto c = s == 2 ? juce::Colour (0xffe0241a) : kLed;
            juce::ColourGradient glow (c.withAlpha (s == 2 ? 0.42f : 0.24f), cap.getCentreX(), cap.getY() + cap.getHeight() * 0.25f,
                                       c.withAlpha (0.0f), cap.getCentreX(), cap.getBottom() + 4.0f, false);
            g.setGradientFill (glow); g.fillRoundedRectangle (cap, 4.0f);
        }
        const int roll = plainIndex (rollP);
        if (roll > 0)
        {
            const int n = roll == 4 ? 3 : roll + 1;
            const float w = cap.getWidth() * 0.62f, y = cap.getBottom() - 6.0f, step = w / (float) n;
            g.setColour ((s > 0 ? Pal::cream : kKeyTextDim).withAlpha (0.95f));
            for (int i = 0; i < n; ++i)
            {
                const float x = cap.getCentreX() - w * 0.5f + step * ((float) i + 0.5f);
                if (roll == 4) g.fillEllipse (x - 1.8f, y - 1.8f, 3.6f, 3.6f);
                else g.fillRoundedRectangle (x - 1.2f, y - 3.0f, 2.4f, 6.0f, 1.0f);
            }
        }
        if (noteP != nullptr)
            if (const int nt = juce::roundToInt (noteP->convertFrom0to1 (noteP->getValue())); nt != 0)
            {
                g.setColour (s > 0 ? Pal::cream : kKeyTextDim);
                g.setFont (heros (8.5f, true));
                g.drawText ((nt > 0 ? "+" : "") + juce::String (nt), cap.withTrimmedTop (1.0f).withHeight (10.0f).withTrimmedRight (2.0f),
                            juce::Justification::topRight, false);
            }
    }
    if (playing)
    {   // the playhead: a faint wash over the cap
        g.setColour (juce::Colours::white.withAlpha (rollP != nullptr ? 0.16f : 0.10f));
        g.fillRoundedRectangle (getLocalBounds().toFloat().reduced (getWidth() * 0.2f), 3.0f);
    }
}

void StepKey::mouseDown (const juce::MouseEvent& e)
{
    if (! isEnabled()) return;
    if (onPress) onPress();
    if (e.mods.isPopupMenu()) setState (0);                   // right-click: this step off (drag on: clear across)
    else setState ((state() + 1) % states);
    paintState = state();
    if (paintState > 0 && onLit) onLit();
}

void StepKey::mouseDrag (const juce::MouseEvent& e)
{
    // paint the first key's new state onto every key of the same row the mouse passes over
    auto* parent = getParentComponent();
    if (parent == nullptr || paintState < 0) return;
    const auto at = e.getEventRelativeTo (parent).getPosition();
    for (auto* c : parent->getChildren())
        if (auto* k = dynamic_cast<StepKey*> (c))
            if (k->getBounds().contains (at) && std::abs (k->getY() - getY()) < 4) k->setState (paintState);
}

//==============================================================================
void StepLed::paint (juce::Graphics& g)
{
    const auto b = getLocalBounds().toFloat().reduced (3.0f);
    if (lit)
    {
        juce::ColourGradient glow (juce::Colour (0x88D0140A), b.getCentreX(), b.getCentreY(), juce::Colour (0x00D0140A), b.getRight() + 4.0f, b.getCentreY(), true);
        g.setGradientFill (glow); g.fillEllipse (b.expanded (3.0f));
    }
    drawPart (g, partImage (lit ? "led_on" : "led_off"), b);
}

//==============================================================================
void ValueKnob::paint (juce::Graphics& g)
{
    const float n = hi > lo ? (value - lo) / (hi - lo) : 0.0f;
    litKnob (g, getLocalBounds().toFloat(), n, false, hover, false, format ? format (value) : juce::String(), isEnabled());
}

void ValueKnob::mouseDrag (const juce::MouseEvent& e)
{
    if (! isEnabled()) return;
    const float px = (float) (e.getDistanceFromDragStartX() - e.getDistanceFromDragStartY());
    set (from + px / 200.0f * (hi - lo));
}
} // namespace jfui
