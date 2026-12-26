// GENERATE on the doors (docs/GENERATE_PLAN.md §8.5). On the SEQ door the 16-column knob field became a piano roll with the
// GENERATE strip above it; the selected step's own knobs and switches (the same host parameters as before) sit beside it.
// On the DRUM door a small ROLL block in the top module. Every value is a host parameter; the roll only draws and edits them.
#pragma once
#include "Analog.h"
#include "HoverLine.h"

namespace jfui
{
/** The sequencer's steps drawn like a DAW clip: piano keys, bar.beat ruler, notes with their names (chord notes stacked), raised /
    lowered steps offset with their cents, accents, slides, chance and ratchets, a velocity lane and the playhead.
    Click a note: select its step (drag up / down: its note). Click an empty place: that step plays that key. Double-click: off.
    Shift-click above a note: add / remove a chord note there. Drag in the velocity lane: velocity. Wheel: scroll the keys. */
class PianoRoll : public juce::Component, public HoverZones
{
public:
    PianoRoll (JingFangProcessor&, std::function<int()> currentStep);
    void tick();                                     // 30 Hz: repaint when a step or the playhead changed
    int selected() const noexcept { return sel; }
    void select (int s);
    std::function<void (int)> onSelect;
    int lowKey() const noexcept { return low; }      // the lowest key on view (relative to the root, C4 = 0)

    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;

    juce::String hoverText (juce::Point<int>) const override;

    static constexpr int kKeys = 25, kKeysW = 34, kRulerH = 20, kVelH = 54;

private:
    struct View { bool on; int note, row; float vel, gate, prob; int ratchet; bool slide, accent; std::array<int, 3> chord; };
    std::array<View, 16> read() const;
    float v (const juce::String& id) const;
    void set (const juce::String& id, float value);
    juce::Rectangle<float> grid() const;
    juce::Rectangle<float> velLane() const;
    int stepAt (float x) const;
    int keyAt (float y) const;
    float yOfKey (float key) const;
    void fitView (const std::array<View, 16>&);
    JingFangProcessor& proc;
    std::function<int()> stepNow;
    int sel = 0, low = -6, len = 16, play = -1, dragStep = -1, dragNote = 0, dragStartKey = 0;
    bool dragVel = false;
    juce::String shownSig;
};

/** The SEQ door's GENERATE panel: the strip (direction, ROLL / RHYTHM / NOTES, DENSITY / COMPLEX / MUTATE / RANGE / MICRO, what it
    writes and the seeds, the scale, < > through the last rolls), the piano roll, and the selected step's column. */
class SeqGenPanel : public juce::Component
{
public:
    using KnobMaker = std::function<Knob& (const juce::String&, const juce::String&, juce::Rectangle<int>, juce::Component*)>;
    /** stepControls: the door's own controls of every step by parameter id (NOTE / VEL / GATE / PROB / RATCH knobs, ROW / SLIDE /
        ACCENT switches); the panel shows the selected step's set in its column (door coordinates = panel + origin) */
    SeqGenPanel (JingFangProcessor&, KnobMaker, std::function<int()> currentStep, std::map<juce::String, juce::Component*> stepControls, juce::Point<int> origin);
    void tick();
    void paint (juce::Graphics&) override;
    PianoRoll& roll() noexcept { return pianoRoll; }
    PanelKey* key (const juce::String& text) const;
    void selectStep (int s);

private:
    JingFangProcessor& proc;
    PianoRoll pianoRoll;
    std::map<juce::String, juce::Component*> stepCtl;
    juce::Point<int> origin;
    std::vector<std::unique_ptr<juce::Component>> owned;
    Knob* microKnob = nullptr;
    juce::String shownWrites, shownSeeds;
    bool microShown = true;
};

/** The DRUM door's GENERATE line above the step keys: ROLL, < >, DENSITY / COMPLEX / MUTATE, what it wrote and the seed */
class DrumGenBlock : public juce::Component
{
public:
    DrumGenBlock (JingFangProcessor&, SeqGenPanel::KnobMaker);
    void paint (juce::Graphics&) override;
    void tick();
    PanelKey* rollKey() const noexcept { return roll; }
    PanelKey* styleKey() const noexcept { return style; }
    /** gen.drum_style; a measured genre also sets its tempo (unless the host gives one) and its swing (owner 8 Dec) */
    void pickStyle (int index);
    juce::PopupMenu styleList() const;                             // what STYLE opens
private:
    JingFangProcessor& proc;
    std::vector<std::unique_ptr<juce::Component>> owned;
    PanelKey* roll = nullptr;
    PanelKey* style = nullptr;
    juce::String shown;
    int shownStyle = -1;
};

/** 2.0 DRUM room (owner 8 Dec): the edit lane under the step grid. One track at a time (a press on a step key picks its track;
    the arrows step through them); four lanes on the same 16 cells, aligned with the step keys: VEL (off / on / accent), ROLL
    (off, x2, x3, x4, triplet), NOTE (-24..+24 semitones) and SLIDE. Drag up / down in a cell sets it, a drag across cells
    paints; double-click puts a cell back to its default. The values are the host parameters drums.tN.sM(.roll/.note/.slide). */
class DrumEditLane : public juce::Component, public HoverZones
{
public:
    explicit DrumEditLane (JingFangProcessor&);
    enum Lane { vel, roll, note, slide };
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override { dragStep = -1; }
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void tick (int playingStep);
    void setTrack (int t);
    void setLane (int l);
    int track() const noexcept { return trk; }
    int lane() const noexcept { return ln; }
    juce::RangedAudioParameter* cellParam (int step) const;
    juce::Rectangle<float> cellRect (int step) const;        // local; the cells line up with the step keys above
    juce::String hoverText (juce::Point<int>) const override;
    static constexpr int kCellLeft = 359;                      // local x of step 1's centre (the door's 367 minus the lane's 8)
    static constexpr float kCellPitch = 50.13f;
private:
    int stepAt (float x) const;
    void setFromY (int step, float y, bool first);
    JingFangProcessor& proc;
    std::vector<std::unique_ptr<juce::Component>> owned;
    std::array<PanelKey*, 4> tabs {};
    int trk = 0, ln = vel, dragStep = -1, dragFrom = 0, playing = -2, lastSig = 0, paintValue = 0;
    float dragY = 0;
};
} // namespace jfui
