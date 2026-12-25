#pragma once

#include <JuceHeader.h>
#include "PluginProcessor.h"
#include "Theme.h"
#include "PanelParts.h"
#include "SvlMarkLink.h"

/*  The face of TEMAS, 1200 x 820 panel units. A machine: the display is its head. Five speakers are the eyes (GUITAR opens
    one, PHONES two, PA all five), jack plugs are the teeth and the LOCK meter, the scope burns in the throat, the jaw opens
    with the sound and bites shut when a sweet spot locks. Left of it SEARCH, right of it HAVOC, under its chin the four slots;
    then the knobs, then the keys. The preset's name, the arrows and SAVE stand on top.
    Pictures: tools/blender/panel.py -> tools/build_panel_atlas.py -> Assets/panel_*.{jpg,png} and PanelParts.h. */

/** The rendered pictures, shared by all open windows: at 2 pixels per panel unit as they were drawn, and halved for a screen with 1. */
struct Skin
{
    Skin();
    struct Set { juce::Image base, keys, sheet, brows, eyes; };         // brows: the forehead in every pose, one below the other; eyes: a heat map of the five lit eyes for each
    juce::Image mark;
    static int pixels (const juce::Graphics&);                  // per unit: 1 or 2
    const Set& set (int px) const { return sets[px - 1]; }
    const Set& set (const juce::Graphics& g) const { return set (pixels (g)); }

    /** The pieces of the face as plain memory: Face lights them anew for every picture. After the first three they are heat maps. */
    struct Pieces { juce::Image face, lip, jaw, fire, lipHeat, jawHeat, toothUp[8], toothLow[8]; };
    const Pieces& pieces (int px);
    /** Lights a picture. The map's alpha says how hot each pixel is at full heat; the colour follows from it as on iron, dark red to white. */
    static void glow (juce::Image& to, const juce::Image& map, juce::Point<int> at, float level, juce::Range<int> rows = { 0, 1 << 20 });      // rows: of the picture that is lit
    void beside (juce::Graphics&, int pose) const;                                                  // the case next to the right horn, with its shadow
    void forehead (juce::Image& face, int px, int pose, const int* level) const;                    // the brows in a pose, and how brightly the eyes light each column (0..256)
    void lamp (juce::Graphics&, const parts::Part& map, float level, int pose) const;               // on the panel's own picture, as the brows shade it
    void blade (juce::Graphics&, int step, float heat, juce::Point<float> centre) const;            // HAVOC's knob

    void part (juce::Graphics&, const parts::Part&, float alpha = 1.0f, float dx = 0.0f, float dy = 0.0f) const;   // at its place on the panel
    void frame (juce::Graphics&, parts::Frame, int size, juce::Point<float> centre, float alpha = 1.0f) const;
    static void region (juce::Graphics&, const juce::Image&, juce::Rectangle<int> place, juce::Point<int> corner);  // of a picture whose own corner is there

private:
    Set sets[2];
    std::unique_ptr<Pieces> cuts[2];
};
using SkinPtr = juce::SharedResourcePointer<Skin>;

class TemasLookAndFeel : public juce::LookAndFeel_V4
{
public:
    TemasLookAndFeel();
    void drawRotarySlider (juce::Graphics&, int x, int y, int w, int h, float pos, float startAngle, float endAngle, juce::Slider&) override;

private:
    juce::SharedResourcePointer<Theme::Faces> faces;
    SkinPtr skin;
};

/** A knob whose pointer glides to any value the product sets; a move by hand is followed at once (UI signature 1).
    Double-click: the loaded preset's value, asked at click time (signature 2). */
class GlideKnob : public juce::Slider
{
public:
    GlideKnob (TemasProcessor& p, juce::String paramId, int diameter) : proc (p), id (std::move (paramId)), size (diameter) {}
    void tick (bool visible);        // 30 Hz
    float drawn() const { return shown; }
    int diameter() const { return size; }
    void setHeat (float h) { if (std::abs (h - heat) > 0.01f) { heat = h; repaint(); } }   // HAVOC's blade: how red-hot
    float heatNow() const { return heat; }
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    double snapValue (double attempted, DragMode) override;   // SEARCH: a locked spot holds the knob within 6 of its value

private:
    float target() { return (float) valueToProportionOfLength (getValue()); }
    TemasProcessor& proc;
    juce::String id;
    int size;
    float shown = -1.0f, heat = 0.0f;
    bool returning = false, byHand = false;
};

/** A bat switch of three or four ways with its legends; a click moves it one step (as the prototype), a click on a legend sets it. */
class Lever : public juce::Component
{
public:
    Lever (TemasProcessor& p, juce::String paramId, juce::StringArray legends) : id (std::move (paramId)), proc (p), names (std::move (legends)) {}
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void tick() { if (const int v = value(); v != shown) { shown = v; repaint(); } }
    int value() const;
    const juce::String id;

private:
    TemasProcessor& proc;
    juce::StringArray names;
    SkinPtr skin;
    int shown = -1;
};

/** A key of bone (SAVE: red) with a word or a sign on it. */
class PlateButton : public juce::Button
{
public:
    enum Sign { word, toLeft, toRight, toUp, toDown };
    PlateButton (const juce::String& name, const parts::Part& pressedPicture, Sign s = word, bool lightLegend = false) : juce::Button (name), pressed (pressedPicture), sign (s), light (lightLegend)
    { setMouseCursor (juce::MouseCursor::PointingHandCursor); setWantsKeyboardFocus (false); }
    void place() { setBounds (juce::Rectangle<float> (pressed.x, pressed.y, pressed.w, pressed.h).toNearestInt()); }
    void paintButton (juce::Graphics&, bool over, bool down) override;

private:
    const parts::Part pressed;
    Sign sign;
    bool light;
    SkinPtr skin;
};

/** A slot: the tape with its sound's name. The socket and the plug belong to the face. Click: the keys play it. Double-click the plug: pulls it out. */
class SlotKey : public juce::Component
{
public:
    SlotKey (TemasProcessor& p, int i) : proc (p), index (i) { setMouseCursor (juce::MouseCursor::PointingHandCursor); setTitle ("Slot " + TemasProcessor::slotNames[i]); }
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override { proc.selectSlot (index); }
    void mouseDoubleClick (const juce::MouseEvent& e) override { if (e.x < 46) proc.clearSlot (index); }
    void tick();

private:
    TemasProcessor& proc;
    const int index;
    bool full = false, on = false;
    juce::String sound;
};

/** The head: brows, eyes, mouth, throat, the strip on the snout. Moves at 30 Hz. Its temper follows HAVOC: gentle at TAME, cheerful as long as something plays, furious at SAVAGE. */
class Face : public juce::Component
{
public:
    explicit Face (TemasProcessor&);
    void paint (juce::Graphics&) override;
    void tick (juce::Point<float> look);         // look: where the eyes turn, panel units
    juce::String status() const;
    int found() const;
    enum Part { readout, scope, lockMeter, speakers, brows, neck };
    Part partAt (juce::Point<int> panel) const;
    float jawOpen() const { return open; }
    float heatNow() const { return fire; }
    float eyeOpen (int i) const { return eye[i].open; }
    float havoc() const { return wild; }         // what the engine uses, the mod wheel included
    int browPose() const { return pose; }        // parts::furious .. parts::cheerful .. parts::gentle
    juce::String temper() const { return anger > 0.5f ? "furious" : joy > 0.5f ? "cheerful" : "gentle"; }

private:
    static constexpr int split = (int) (parts::brows.y + parts::brows.h - parts::face.y);        // above it the brows and the eyes, below it the mouth: each is drawn when it moves
    void light (int px, bool upper, bool lower);
    float jawY() const { return std::round (open * parts::jawTravel * 2.0f) * 0.5f; }     // on whole pixels, which are drawn much faster
    void paintEye (juce::Graphics&, int i);
    void paintNames (juce::Graphics&);
    void paintScope (juce::Graphics&);
    void paintArcs (juce::Graphics&);
    int lockSteps() const;                       // of 16

    TemasProcessor& proc;
    SkinPtr skin;
    juce::Path mouthHole;
    juce::Random dice { 41 };
    struct Eye { float open = 0.0f, low = 0.0f, lit = 0.0f, dx = 0.0f, dy = 0.0f; int blink = 0; } eye[5];        // open: the upper lid, low: the lower one
    struct Arc { int from = 0, to = 0, life = 0, seed = 0; } arcs[3];
    float lv[5] {}, tooth[16] {};
    float open = 0.0f, fire = 0.0f, flash = 0.0f, shake = 0.0f, shakeX = 0.0f, shakeY = 0.0f, supply = 1.0f, wild = 0.0f;
    float anger = 0.0f, joy = 0.0f;
    float usual = 0.0f;                          // how loud it has been lately: what goes over it is a beat
    int pose = parts::gentle, edgesOf = -1, lastWrite = 0, idle = 0;
    std::vector<juce::Point<float>> browEdge[2]; // the lower edge of the left and the right brow in this pose, from the inner end outwards
    int frame = 0, lastArc = 0, lastLock = 0, lastSlam = 0, nextBlink = 90;
    std::array<float, 1024> wave {};
    juce::Image faceNow, lipNow, jawNow;         // as hot as they are now
    using Look = std::array<int, 40>;
    Look drawnEyes {}, drawnMouth {};            // what the last picture showed: nothing is drawn again while nothing moves
    int drawnBrows = -1;
};

/** Where CONTACT puts the plug: OUT, BUZZ, a short, GROUND, SIGNAL. Dots are the notes. */
class Zones : public juce::Component
{
public:
    explicit Zones (TemasProcessor& p) : proc (p) {}
    void paint (juce::Graphics&) override;
    void tick();

private:
    TemasProcessor& proc;
    std::array<int, 5> drawnLook {};
};

/** The screen on top: the preset's name. Click: the list. SAVE turns it into a line to type in. */
class PresetScreen : public juce::Component
{
public:
    explicit PresetScreen (TemasProcessor&);
    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    void tick();

    enum class Mode { name, typing, replace, note };
    Mode mode() const { return state; }
    bool asking() const { return state == Mode::typing || state == Mode::replace; }
    void save();                                 // the SAVE key: starts typing, then does what Enter does
    void cancel();
    juce::TextEditor& line() { return editor; }
    std::function<void()> onList, onDone;        // onDone: the keyboard goes back to the panel
    bool listOpen = false;

private:
    void confirm();
    void finish (TemasProcessor::Saved);
    void go (Mode m) { state = m; editor.setVisible (m == Mode::typing); repaint(); }
    juce::Rectangle<int> yes() const { return { getWidth() - 92, 5, 42, getHeight() - 10 }; }
    juce::Rectangle<int> no() const  { return { getWidth() - 46, 5, 38, getHeight() - 10 }; }

    TemasProcessor& proc;
    juce::TextEditor editor;
    Mode state = Mode::name;
    juce::String note, shownName;
    bool shownEdited = false;
    double noteUntil = 0;
};

/** All presets, over the face: the factory's on the left, the user's on the right. A click loads and the list stays, so sounds can be tried in a row. */
class PresetList : public juce::Component
{
public:
    explicit PresetList (TemasProcessor&);
    void paint (juce::Graphics&) override;
    void visibilityChanged() override { if (isVisible()) refresh(); }
    void mouseDown (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent& e) override { if (const auto h = hit (e.getPosition()); ! (h == over)) { over = h; repaint(); } }
    void mouseExit (const juce::MouseEvent&) override { over = {}; repaint(); }
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    void refresh();
    juce::String hoverText (juce::Point<int>) const;
    std::function<void()> onClose;

    enum What { nothing, close, factory, user, remove, yes, no };       // factory: the row is the preset's number
    struct Hit { What what = nothing; int row = -1; bool operator== (const Hit& o) const { return what == o.what && row == o.row; } };
    Hit hit (juce::Point<int>) const;
    enum Column { clean, distorted, yours };
    static juce::Rectangle<int> rowArea (Column, int row);    // row on screen
    static juce::Rectangle<int> factoryArea (int i) { return i < TemasProcessor::cleanOnes ? rowArea (clean, i) : rowArea (distorted, i - TemasProcessor::cleanOnes); }

    static constexpr int rowH = 19, top = 28, rows = 16;

private:
    TemasProcessor& proc;
    juce::Array<juce::File> own;
    int first = 0, asked = -1;
    Hit over;
};

/** The "?" notes, opened in place over the panel. A click anywhere closes them. */
class HelpNotes : public juce::Component
{
public:
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override { setVisible (false); }
};

/** Four octaves of bone. The picture lies on the panel; only the keys that are held are drawn here. */
class BoneKeys : public juce::MidiKeyboardComponent
{
public:
    explicit BoneKeys (juce::MidiKeyboardState&);
    void shift (int octaves);
    bool canShift (int octaves) const { const int k = lowest + 12 * octaves; return k >= 12 && k <= 60; }
    void drawWhiteNote (int note, juce::Graphics&, juce::Rectangle<float> area, bool isDown, bool isOver, juce::Colour, juce::Colour) override;
    void drawBlackNote (int note, juce::Graphics&, juce::Rectangle<float> area, bool isDown, bool isOver, juce::Colour) override;

private:
    void held (juce::Graphics&, juce::Rectangle<float> area, bool black, bool isDown);
    SkinPtr skin;
    int lowest = 36;
};

class TemasEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit TemasEditor (TemasProcessor&);
    ~TemasEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;
    bool keyPressed (const juce::KeyPress&) override;   // Cmd+Z / Cmd+Shift+Z, Esc closes what is open
    void mouseDown (const juce::MouseEvent&) override;  // takes the keyboard focus (knobs too, via addMouseListener)
    static juce::Rectangle<float> markArea();            // the SubverseLab icon, bottom right
    static float scaleHalf (const parts::Spot&);         // how far from a knob's middle the ends of its scale are printed

    static constexpr int kW = 1200, kH = 820;

    // For the snapshot tool and tests.
    void settleForSnapshot() { for (int i = 0; i < 30; ++i) timerCallback(); }
    void tickForSnapshot() { timerCallback(); }
    juce::String hoverAt (juce::Point<int>);
    void forceHoverForSnapshot (juce::Point<int> p) { hoverLine = hoverAt (p); }
    void showHelp (bool on) { help.setVisible (on); }
    void forceNoticeForSnapshot (svl::connect::Connect::Line l, juce::String v = {}) { noticeLine.forceForSnapshot (l, std::move (v)); }
    void showList (bool on);
    GlideKnob* knobFor (const juce::String& id);
    Face& display() { return face; }
    PresetScreen& nameScreen() { return screen; }
    PresetList& presetList() { return list; }

private:
    void timerCallback() override;
    void sync();
    void backToPanel();

    struct Knob
    {
        const TemasProcessor::Control* c = nullptr;
        std::unique_ptr<GlideKnob> slider;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attachment;
    };

    TemasProcessor& proc;
    TemasLookAndFeel lnf;
    juce::SharedResourcePointer<Theme::Faces> faces;
    SkinPtr skin;
    Face face;
    Zones zones;
    std::vector<std::unique_ptr<Knob>> knobs;
    Lever pitchSw, systemSw, shapeSw;
    std::unique_ptr<SlotKey> slotKeys[4];
    PresetScreen screen;
    PlateButton prevKey { "Previous preset", parts::prevDown, PlateButton::toLeft }, nextKey { "Next preset", parts::nextDown, PlateButton::toRight }, saveKey { "SAVE", parts::saveDown, PlateButton::word, true };
    PlateButton listenKey { "LISTEN", parts::listenDown }, shuffleKey { "SHUFFLE", parts::shuffleDown }, helpKey { "?", parts::helpDown };
    BoneKeys keys;
    PlateButton upKey { "Octave up", parts::upDown, PlateButton::toUp }, downKey { "Octave down", parts::downDown, PlateButton::toDown };
    juce::Component lockLamp, arcLamp;
    PresetList list;
    HelpNotes help;
    svl::connect::NoticeLine noticeLine;   // crash report / update notice: one line in the bottom strip, only when there is something to say
    juce::String hoverLine;
    float lockLit = 0.0f, arcLit = 0.0f;
    int lastArc = 0, lastLock = 0;
    double arcT = -1.0e9, lockT = -1.0e9;

    // UI signature 3: the SubverseLab icon, bottom right, opens this product's manual.
    svl::MarkLink markLink { "https://subverselab.com/plugins/temas/manual" };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (TemasEditor)
};
