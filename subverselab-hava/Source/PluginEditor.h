#pragma once

#include <JuceHeader.h>
#include "PluginProcessor.h"
#include "Theme.h"
#include "SvlMarkLink.h"
#include "SvlConnect.h"
#if SVL_LICENSING
#include "../../subverselab-plugin-common/Licensing/LicenseOverlay.h"
#endif

/*  HAVA 1.1: the approved face of 1.0 (green plate, cream label window, red
    lamps and digits), with its hardware now a picture drawn in 3D, the KUBBE
    1.2 way (Assets/Panel, drawn by the Blender script kept with the renewal
    notes, STATUS.md). Two pictures of the front: everything off, and every key
    lit, both levers up, the lamp lit; the panel copies the lit parts from the
    second where they are on. What moves or speaks is drawn here: legends, the
    label window, pointers, values, the hover line and the "?" notes.
    Face 1600 x 640 units, rear 1200 x 480 (it fills the same 5:2 window).
*/

class HavaLookAndFeel : public juce::LookAndFeel_V4
{
public:
    HavaLookAndFeel();

private:
    juce::SharedResourcePointer<Theme::Faces> faces;   // the embedded panel typefaces, held while a panel is open
};

/** Anything the hover line can describe: a name with its state, and one sentence on what it does. */
struct Described
{
    virtual ~Described() = default;
    virtual juce::String head() const = 0;
    juce::String what;
};

/** A knob whose body is in the picture; only its gold pointer turns. It travels to a value the product sets
    (a MOOD key, undo, the host) instead of jumping, and a double-click returns it to where the loaded MOOD put it.
    It also has a small value box, inside the panel (UI signature 2, owner 29 Dec 2026): a double-click on the gold value under
    the knob opens it there (ValueSpot); the user types the value, Enter sets it as one undoable gesture, Escape cancels. */
class Knob : public juce::Slider, public Described
{
public:
    Knob (HavaProcessor&, const char* paramId, const char* name, const char* what, float cx, float cy, float r);
    void paint (juce::Graphics&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    juce::String head() const override { return name + "  " + valueText(); }
    juce::String valueText() const;
    void glide();     // 30 times a second
    void settle();
    void setDim (bool d) { if (d != dim) { dim = d; repaint(); } }
    bool isDim() const { return dim; }
    /** The value box: openEntry() puts it at `at` (face units; the knob's centre if left out) with the current value selected;
        closeEntry (true) sets what was typed. */
    void openEntry (juce::Point<float> at = { -1.0f, -1.0f });
    void closeEntry (bool apply);
    bool entryOpen() const { return entry != nullptr && entry->isVisible(); }
    juce::TextEditor* entryBox() { return entry.get(); }

    const juce::String id, name;
    const float cx, cy, r;

private:
    HavaProcessor& proc;
    double shown = 0.0;
    bool dim = false;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attachment;
    std::unique_ptr<juce::TextEditor> entry;   // a child of the face, made on the first openEntry(), hidden (never deleted) when closed
};

/** Invisible, over the gold value under a knob: a double-click there opens the knob's value box (owner 29 Dec 2026:
    "panelde knobun değerini gösteren değere çift tıkla elle değer girilebilir"). Draws nothing; the face paints the value. */
class ValueSpot : public juce::Component
{
public:
    explicit ValueSpot (Knob& k) : knob (k) { setTitle (k.name + " value"); }
    void mouseDoubleClick (const juce::MouseEvent&) override { if (knob.isEnabled()) knob.openEntry (getBounds().toFloat().getCentre()); }
    Knob& knob;
};

/** A cream key; its cap is in the picture, the panel copies the lit cap from the "on" picture. This draws the legend. */
class KeyButton : public juce::Button, public Described
{
public:
    KeyButton (const juce::String& text, float fontSize, float track, const juce::String& whatItDoes);
    void paintButton (juce::Graphics&, bool over, bool down) override;
    juce::String head() const override { return getButtonText(); }

private:
    float size, tracking;
};

/** A bat-handle lever over the picture; up is on (the panel copies the raised lever from the "on" picture). */
class BatToggle : public juce::Button, public Described
{
public:
    BatToggle (const juce::String& n, const juce::String& w) : juce::Button (n) { what = w; setClickingTogglesState (true); setMouseCursor (juce::MouseCursor::PointingHandCursor); }
    void paintButton (juce::Graphics&, bool, bool) override {}
    juce::String head() const override { return getName() + (getToggleState() ? "  ON" : "  OFF"); }
};

/** The "?" by the maker's icon: opens the notes over the panel. */
class HelpKey : public juce::Button, public Described
{
public:
    HelpKey() : juce::Button ("?") { what = "Shows what each part of the panel does. Click anywhere to close."; setMouseCursor (juce::MouseCursor::PointingHandCursor); }
    void paintButton (juce::Graphics&, bool over, bool down) override;
    juce::String head() const override { return "HELP"; }
    bool open = false;
    float unit = 1.0f;   // the face's units per front unit: the rear is drawn at 1200 x 480 and scaled up by 4/3
};

/** Everything the cream label window shows; the window repaints only when this changes. */
struct DisplayState
{
    juce::String airDigits, gainDigits, latency;
    int liftLamps = 0, sheenLamps[2] { 0, 0 };
    bool liftOn = false, sheenOn = false, safeOn = false;
    bool operator== (const DisplayState& o) const
    {
        return airDigits == o.airDigits && gainDigits == o.gainDigits && latency == o.latency && liftLamps == o.liftLamps
            && sheenLamps[0] == o.sheenLamps[0] && sheenLamps[1] == o.sheenLamps[1]
            && liftOn == o.liftOn && sheenOn == o.sheenOn && safeOn == o.safeOn;
    }
    bool operator!= (const DisplayState& o) const { return ! (*this == o); }
};

/** The cream label window: AIR, SHEEN and MASTER SAFE sections. */
class LabelWindow : public juce::Component
{
public:
    LabelWindow() { setOpaque (true); setInterceptsMouseClicks (false, false); }
    void show (const DisplayState& s) { if (s != state) { state = s; repaint(); } }
    void paint (juce::Graphics&) override;

private:
    DisplayState state;
};

/** A rendered picture, kept scaled to the screen it is drawn on. */
struct Art
{
    juce::Image original, scaled;
    float scaledFor = 0.0f;
    const juce::Image& at (juce::Graphics&, int unitsW, int unitsH);
};

/** What both faces share: knobs, the hover line, the "?" notes. */
class Face : public juce::Component
{
public:
    Face (HavaProcessor& p, int w, int h) : proc (p), unitsW (w), unitsH (h) {}
    void paintOverChildren (juce::Graphics&) override;
    void setHovered (juce::Component*);
    void setHelp (bool on) { help.open = on; repaint(); }
    bool helpOpen() const { return help.open; }
    Knob& addKnob (const char* id, const char* name, const char* what, float cx, float cy, float r);
    /** Bottom left: what the pointer rests on. */
    void paintHoverLine (juce::Graphics&, float x, float y, float maxW) const;
    juce::String hoverText() const;

    HavaProcessor& proc;
    const int unitsW, unitsH;
    std::vector<std::unique_ptr<Knob>> knobs;
    std::vector<std::unique_ptr<ValueSpot>> valueSpots;   // one per knob, same order
    /** Puts each knob's value spot over its gold value, centred at (knob x, y) in face units. */
    void placeValueSpot (Knob&, float y, float w, float h);
    ValueSpot* valueSpotOf (const Knob&) const;
    HelpKey help;
    juce::Component* hovered = nullptr;
    juce::String lastHover;

protected:
    virtual void paintHelp (juce::Graphics&) = 0;
    juce::Rectangle<int> hoverArea;
};

class FrontPanel : public Face
{
public:
    explicit FrontPanel (HavaProcessor&);
    void paint (juce::Graphics&) override;
    void resized() override;

    LabelWindow window;
    Knob *air = nullptr, *sheen = nullptr, *output = nullptr;
    BatToggle bypass { "BYPASS", "Passes the sound through untouched." },
              masterSafe { "MASTER SAFE", "For the mix bus and the master: middle only, loudness held, peaks stopped at -0.3 dBTP." };
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> bypassAttachment, safeAttachment;
    std::vector<std::unique_ptr<KeyButton>> moods;
    KeyButton rearKey { "REAR", 8.2f, 1.6f, "Turns the unit round: the spring set-up." };
    juce::Image mark;
    // UI signature 3 (owner 14 Nov 2026): the SubverseLab icon, bottom right, opens this product's manual.
    svl::MarkLink markLink { "https://subverselab.com/plugins/hava/manual" };
    // CONNECT.md: the crash-report / update line, bottom right of the hover line, only while it has something to say.
    svl::connect::NoticeLine notice;
    int latencyShown = 0;

private:
    void paintHelp (juce::Graphics&) override;
    Art off, on;
};

class RearPanel : public Face
{
public:
    explicit RearPanel (HavaProcessor&);
    void paint (juce::Graphics&) override;
    void resized() override;
    /** SHEEN is 0: TWANG, TENSION, DRIP and LOW CUT have no effect, so they are drawn dimmed. */
    void setSpringIdle (bool idle);

    bool springIdle = false;
    KeyButton frontKey { "FRONT", 8.2f, 1.6f, "Back to the front panel." };
    juce::Image mark;
    // The icon and "?" stand where they stand on the front, at the same size on screen (owner 28 Dec 2026).
    svl::MarkLink markLink { "https://subverselab.com/plugins/hava/manual" };
    int moodShown = -1;

private:
    void paintHelp (juce::Graphics&) override;
    Art plate;
};

class HavaEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit HavaEditor (HavaProcessor&);
    ~HavaEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;
    bool keyPressed (const juce::KeyPress&) override;   // Cmd+Z / Cmd+Shift+Z, Escape closes the notes
    void mouseDown (const juce::MouseEvent&) override;  // takes the keyboard focus (knobs too, via addMouseListener)
    void mouseEnter (const juce::MouseEvent& e) override { hover (e.eventComponent); }
    void mouseExit (const juce::MouseEvent&) override    { hover (nullptr); }

    void showRear (bool rear);
    // For the snapshot tool.
    void settleForSnapshot();
    void forceNoticeForSnapshot (svl::connect::Connect::Line l, const juce::String& v = {}) { front.notice.forceForSnapshot (l, v); }
    void setHelp (bool on) { face().setHelp (on); }
    void hover (juce::Component*);
    void tickForTest() { tick (1.0 / 30.0); }
    Face& face() { return rear.isVisible() ? (Face&) rear : (Face&) front; }
    FrontPanel& frontPanel() { return front; }
    RearPanel& rearPanel() { return rear; }

    static constexpr int kW = 1600, kH = 640;   // logical face size
    static constexpr int kRearW = 1200, kRearH = 480;

private:
    void timerCallback() override;
    void tick (double dt);

    HavaProcessor& proc;
    HavaLookAndFeel lnf;
    FrontPanel front;
    RearPanel rear;
    float liftShown = 0.0f, sheenShown[2] { -120.0f, -120.0f };
    double lastTick = 0.0;
    int lastLook = -1;

#if SVL_LICENSING
    juce::TextButton licenseButton { "LICENSE" };
    svl::LicenseOverlay licenseOverlay;
#endif

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (HavaEditor)
};
