#pragma once

#include <JuceHeader.h>
#include "PluginProcessor.h"
#include "Theme.h"
#include "FamilyDraw.h"
#include "PanelLayout.h"

/*  SEDA 2.0 panel: a bucket-brigade delay on a bench, 1600 x 840 logical units, scaled as one piece (SIZE 60 / 75 / 100 %). The 1.0 panel is in docs/v1_panel.
    The hardware is rendered (docs/v2_concept: layout.py -> scene.py -> cut_panel.py): one plate picture and one sheet with the moving parts in their positions, cut from the same
    camera and light, so a part is simply drawn over its own place. Pointers, names, read-outs and lamps are drawn here.
    The editor paints everything; the controls are transparent children that take the mouse. All moving things are read from the processor at 30 Hz, nothing is faked:
    the DELAY LINE window shows what went into the line, at the place on the line where it is now. */
class SedaEditor;

namespace sedaui
{
/** Every control that is bound to a parameter says which one (the editor tests walk the tree and check this). */
struct PanelControl
{
    virtual ~PanelControl() = default;
    virtual juce::String paramId() const = 0;
};

class SedaLookAndFeel : public juce::LookAndFeel_V4
{
public:
    SedaLookAndFeel();
    void drawRotarySlider (juce::Graphics&, int, int, int, int, float, float, float, juce::Slider&) override {}   // the editor draws the knob
private:
    juce::SharedResourcePointer<Theme::Faces> faces;
};

/** The knob's slider: double-click, Option- or Cmd-click: back to the default of what is loaded; Shift-drag five times finer; the wheel is the Slider's own. */
class KnobSlider : public juce::Slider, public PanelControl
{
public:
    explicit KnobSlider (const juce::String& id) : pid (id) {}
    juce::String paramId() const override { return pid; }
    std::function<void()> onDoubleClick;
    std::function<void (bool)> onHold;
    bool hitTest (int x, int y) override { return juce::Point<int> (x, y).toFloat().getDistanceFrom (getLocalBounds().toFloat().getCentre()) <= (float) getWidth() * 0.5f; }
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override { if (onDoubleClick) onDoubleClick(); }
private:
    juce::String pid;
    bool swallow = false;
};

/** The knob's printed name. It turns into the value while the knob is held; a double-click opens a type-in field (Enter sets, Esc leaves, unreadable text changes nothing). */
class ValueBox : public juce::Component, public PanelControl
{
public:
    ValueBox (juce::AudioProcessorValueTreeState&, const juce::String& paramId, std::function<juce::String()> text);
    juce::String paramId() const override { return id; }
    void resized() override;
    void mouseDoubleClick (const juce::MouseEvent&) override { beginEdit(); }
    juce::String text() const { return textFn ? textFn() : juce::String(); }
    void beginEdit();
    bool isEditing() const { return field != nullptr && field->isVisible(); }
    bool commitText (const juce::String&);
    void endEdit (bool commit);
    juce::TextEditor* textField() { return field.get(); }
private:
    juce::AudioProcessorValueTreeState& apvts;
    juce::String id;
    std::function<juce::String()> textFn;
    std::unique_ptr<juce::TextEditor> field;
    bool closing = false;
};

/** A lever switch, a footswitch or a pointer selector: a transparent area that turns a click into a position. `positions` are parameter values in the order of the pictures. */
class SwitchArea : public juce::Component, public PanelControl
{
public:
    enum Kind { lever, foot, selector };
    SwitchArea (Kind k, const juce::String& param, std::vector<int> values, std::function<int()> current, std::function<void (int)> set)
        : kind (k), pid (param), positions (std::move (values)), currentFn (std::move (current)), setFn (std::move (set)) {}
    juce::String paramId() const override { return pid; }
    int  position() const;                                  // index into `positions` of the value in force
    void choose (int value) { if (setFn) setFn (value); }
    void press() { step (1); }                              // what a plain click does on a two-way switch
    void step (int dir);
    bool isDown() const { return down; }
    float selectorRadius = 0.0f, spreadDeg = 0.0f; juce::Point<float> centre;   // selector: geometry inside this component
    std::function<void()> onLook;                           // the picture changed (pressed / released)
    bool hitTest (int x, int y) override;
    void mouseDown (const juce::MouseEvent&) override { down = true; if (onLook) onLook(); }
    void mouseUp (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    const Kind kind;
private:
    juce::String pid;
    std::vector<int> positions;
    std::function<int()> currentFn;
    std::function<void (int)> setFn;
    bool down = false; double lastWheel = 0.0;
};

/** The small printed keys at the foot of the panel: CIRCUIT, SIZE, SIGN IN (until this computer is signed in), ?. */
class FootKey : public juce::Component, public PanelControl
{
public:
    FootKey (const juce::String& param, std::function<juce::String()> text, std::function<void()> press) : pid (param), textFn (std::move (text)), pressFn (std::move (press)) { setRepaintsOnMouseActivity (true); }
    juce::String paramId() const override { return pid; }   // empty: a panel setting, not a parameter
    void paint (juce::Graphics&) override;
    void mouseUp (const juce::MouseEvent& e) override { if (! e.mouseWasDraggedSinceMouseDown()) press(); }
    void press() { if (pressFn) pressFn(); }
    juce::String text() const { return textFn(); }
private:
    juce::String pid;
    std::function<juce::String()> textFn;
    std::function<void()> pressFn;
};

/** "?": short cards over the panel, each at its section. A click or Esc closes it; the window keeps its size. */
class HelpLayer : public juce::Component
{
public:
    void paint (juce::Graphics&) override;
    void mouseUp (const juce::MouseEvent&) override { setVisible (false); }
};

/** SIGN IN: one card over the panel. Drawn here, its two keys too; Esc or a click beside the card closes it, the window keeps its size. */
class SignInCard : public juce::Component
{
public:
    explicit SignInCard (svl::signin::SignIn& s) : in (s) {}
    void paint (juce::Graphics&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void press (int key);                                   // 0: the left key, 1: the right one
    juce::String keyText (int key) const;
    juce::String text() const;
    juce::Rectangle<float> keyArea (int key) const;
    static juce::Rectangle<float> area() { return { 520.0f, 262.0f, 560.0f, 250.0f }; }
    std::function<void (const juce::String&)> openUrl;
private:
    svl::signin::SignIn& in;
    int over = -1;
};

/** The two pictures of the panel (50 MB decoded): decoded when the first editor of the process opens, shared by all open ones, freed with the last. */
struct PanelPictures
{
    PanelPictures();
    juce::Image plate, parts;   // two dots to a unit

    /** The same pictures on the pixels of a display that has fewer than two dots to a unit. Left to the system, the plate and a part on it are reduced each on its own and land up to a pixel
        apart: the numbers beside a turned knob showed twice (60 and 75 % on a 1x display). Here a part is reduced together with the plate around it, by the filter the approved picture was made with. */
    struct Fitted
    {
        struct Picture { juce::Image image; int x = 0, y = 0; };   // x, y: its place in display pixels
        Fitted (const PanelPictures& source, float dotsPerUnit);
        void drawPlate (juce::Graphics& g) const { put (g, plate, 1.0f); }
        void drawPart (juce::Graphics&, juce::Rectangle<int> place, juce::Point<int> inSheet, float alpha);
        const float k;
    private:
        void put (juce::Graphics&, const Picture&, float alpha) const;
        const PanelPictures& from;
        Picture plate;
        std::map<int, Picture> made;   // the parts, each made when it is first drawn
    };
    std::shared_ptr<Fitted> fitted (float dotsPerUnit);   // shared by the editors of one size, freed with the last of them
private:
    std::vector<std::weak_ptr<Fitted>> sizes;
};

/** What the panel shows, read from the processor at 30 Hz. */
struct DisplayState
{
    std::array<float, layout::kNumLamps> lamps {};      // 0 .. 1
    float duckDb = 0.0f, throwLamp = 0.0f, guardDb = 0.0f, over = 0.0f;
    bool  listen = false, sync = false, noteAuto = false, guard = false, runaway = false, in = true;
    juce::String note, time, stages, listenLine;
};
} // namespace sedaui

class SedaEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit SedaEditor (SedaAudioProcessor&);
    ~SedaEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override {}
    bool keyPressed (const juce::KeyPress&) override;   // Cmd+Z / Cmd+Shift+Z, Esc closes the help
    void mouseDown (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;     // a click on the SubverseLab icon opens the manual
    void mouseMove (const juce::MouseEvent&) override;

    /** UI signature 2: knob `id` to the default of what is loaded now (SedaAudioProcessor::knobDefault), one gesture, the drawing glides. */
    void resetKnob (const juce::String& id);
    juce::Rectangle<float> lockupArea() const;
    static constexpr const char* kLockupUrl = "https://subverselab.com/plugins/seda/manual";
    std::function<void()> openLockupLink_forTest;

    int  scalePercent() const { return proc.editorScalePct.load(); }
    void setScalePercent (int pct);

    // ---- for the tests and the snapshot tool
    void tickForSnapshot() { timerCallback(); }
    const juce::Image& plateImageForTest() const { return plate; }
    std::vector<sedaui::PanelControl*> controls();
    sedaui::KnobSlider* knob (const juce::String& id);
    sedaui::SwitchArea* sw (const juce::String& id);          // sync, noteAuto, age, shape, stereo, bypass, listen, mode, source
    sedaui::FootKey* footKey (const juce::String& firstWord);
    const sedaui::DisplayState& shown() const { return ds; }
    float shownDuckDb() const { return ds.duckDb; }
    bool  throwLampLit() const { return ds.throwLamp > 0.05f; }
    bool  runawayLampLit() const { return ds.runaway; }        // the name RUNAWAY in red: the loop gain is over 1
    juce::String knobLabelText (const juce::String& id) const;
    juce::String shownNoteText() const { return ds.note; }
    juce::String timeWindowText() const { return ds.time; }
    int   sourceIndex() const { return choiceOf ("source"); }
    float shownKnobPos (const juce::String& id) const;         // 0 .. 1, where the drawing is (glides)
    bool  dimmed (const juce::String& id) const;               // the control does nothing right now; the hover line says why
    juce::String hoverText (const juce::String& id) const;
    void  hoverForTest (const juce::String& id) { hovered = id; }
    bool  monoBus() const { return proc.getMainBusNumOutputChannels() == 1; }
    bool  helpOpen() const { return help.isVisible(); }
    svl::connect::NoticeLine& noticeLine() { return notice; }
    sedaui::SignInCard& signInCard() { return signCard; }

    static constexpr int kW = sedaui::layout::kW, kH = sedaui::layout::kH;

private:
    struct KnobSpec
    {
        const sedaui::layout::Knob* k = nullptr; const sedaui::layout::Part* part = nullptr;
        std::unique_ptr<sedaui::KnobSlider> slider;
        std::unique_ptr<sedaui::ValueBox> box;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attachment;
        float shown = 0.0f; bool held = false; juce::String lastSig;
        juce::Rectangle<float> labelArea() const;
        bool big() const { return k->r > 40.0f; }
    };
    struct SwitchSpec { const sedaui::layout::Part* part = nullptr; std::unique_ptr<sedaui::SwitchArea> area; int lastPos = -1; };

    void addSwitch (sedaui::SwitchArea::Kind, const juce::String& id, std::vector<int> values, juce::Rectangle<float> bounds, std::function<int()> current, std::function<void (int)> set);
    void timerCallback() override;
    void refresh();
    void drawPart (juce::Graphics&, juce::Rectangle<int> place, juce::Point<int> inSheet, float alpha) const;
    void drawPart (juce::Graphics& g, const sedaui::layout::Part& p, int frame, float alpha = 1.0f) const { drawPart (g, { p.x, p.y, p.w, p.h }, { p.sx + frame * p.w * 2, p.sy }, alpha); }
    void repaintF (juce::Rectangle<float> r) { repaint (r.getSmallestIntegerContainer()); }
    juce::Rectangle<float> hoverArea() const;

    float rawOf (const juce::String& id) const { return proc.apvts.getRawParameterValue (id)->load(); }
    bool  onOf (const juce::String& id) const { return rawOf (id) > 0.5f; }
    int   choiceOf (const juce::String& id) const { return juce::roundToInt (rawOf (id)); }
    bool  circuit2() const { return onOf ("circuit"); }
    bool  shortMode() const { return circuit2() && choiceOf ("mode") != 0; }
    bool  effSync() const { return onOf ("sync") && ! shortMode(); }
    bool  effAuto() const { return onOf ("noteAuto") && onOf ("listen") && effSync(); }
    int   shownNote() const;
    float shownTimeMs() const;
    void  noteGrabbed();
    void  setGesture (const juce::String& id, float plain);
    void  chooseSource (int index);
    juce::String ptextOf (const juce::String& id) const;
    void  openLockupLink();

    SedaAudioProcessor& proc;
    sedaui::SedaLookAndFeel lnf;
    juce::SharedResourcePointer<Theme::Faces> faces;
    juce::SharedResourcePointer<sedaui::PanelPictures> pictures;   // held as long as this editor lives, or every editor would decode its own copy
    const juce::Image& plate { pictures->plate };
    const juce::Image& parts { pictures->parts };
    std::shared_ptr<sedaui::PanelPictures::Fitted> fit;   // null: the display has two dots to a unit (or more), the pictures are drawn as they are
    juce::Image mark;
    std::vector<std::unique_ptr<KnobSpec>> knobs;
    std::vector<std::unique_ptr<SwitchSpec>> switches;
    std::vector<std::unique_ptr<sedaui::FootKey>> footKeys;
    sedaui::HelpLayer help;
    sedaui::SignInCard signCard;
    sedaui::FootKey* signKey = nullptr;
    juce::String signShown;
    void refreshSignIn();
    svl::connect::NoticeLine notice;   // SvlConnect: one line, bottom centre, only while there is something to say
    sedaui::DisplayState ds;
    juce::String hovered, hoverLine;
    bool firstRefresh = true, lastThrowOn = false, hoverUp = false;
    int flashTicks = 0;
    unsigned dimBits = 0;
    std::unique_ptr<svl::ParamUndo::Group> noteGroup;
    static constexpr float kLogoRight = 1540.0f, kLogoY = 790.0f, kLogoMarkH = 34.0f;   // the icon at (1492, 772) as in the approved picture: fam::logoArea lifts it by 1

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SedaEditor)
};
