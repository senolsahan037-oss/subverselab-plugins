// JING FANG panel: every engine parameter in sections (3 oscillators, filter, amp / filter envelopes, pitch / click / drum,
// drift / floor, voice, tuning), the preset browser across the top, the 3-row keyboard at the bottom with the normal / micro
// switch beside it. Drawn at 1568 x 1024 logical units (Ui.h kW, kH) and scaled as one piece; the front itself: PanelFace.cpp.
#pragma once
#include "Ui.h"
#include "Analog.h"
#include "Keyboard.h"
#include "PatchBay.h"
#include "Scopes.h"
#include "AnalogDoor.h"
#include "LabDoor.h"
#include "FxDoor.h"
#include "score/ScoreRoom.h"
#include "HoverLine.h"
#include "Camera.h"
#include "SignIn.h"

class JingFangEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit JingFangEditor (JingFangProcessor&);
    ~JingFangEditor() override;

    void paint (juce::Graphics&) override;
    void paintOverChildren (juce::Graphics&) override;
    void resized() override;
    bool keyPressed (const juce::KeyPress&) override;
    bool keyStateChanged (bool isKeyDown) override;
    void modifierKeysChanged (const juce::ModifierKeys&) override;   // Shift / Ctrl bend (the strip)
    void focusLost (FocusChangeType) override { keyboard.releaseAllComputerKeys(); }

    // ---- tests
    jfui::Knob* knob (const juce::String& paramId) const;
    const std::vector<std::unique_ptr<jfui::Knob>>& allKnobs() const noexcept { return knobs; }
    jfui::Help& helpOverlay() noexcept { return help; }
    jfui::Keyboard3& keyboardView() noexcept { return keyboard; }
    jfui::BendStrip& bendStripView() noexcept { return bendStrip; }
    jfui::Lockup& lockupLink() noexcept { return lockup; }
    svl::connect::NoticeLine& noticeLine() noexcept { return notice; }
    juce::Component& panelView() noexcept { return panel; }
    jfui::PanelKey& helpKey() noexcept { return helpBtn; }
    jfui::PanelKey& microKey() noexcept { return microBtn; }
    jfui::PanelKey& normalKey() noexcept { return normalBtn; }
    jfui::PanelKey& patchKey() noexcept { return patchBtn; }
    juce::Component* slotCell (int s) const { return s >= 0 && s < (int) slotCells.size() ? slotCells[(size_t) s].get() : nullptr; }
    jfui::PatchBay& patchBay() noexcept { return bay; }
    jfui::AnalogDoor* seqDoorView() noexcept { return seqDoor.get(); }
    jfui::AnalogDoor* drumDoorView() noexcept { return drumDoor.get(); }
    jfui::PanelKey& drumKey() noexcept { return drumBtn; }
    jfui::PanelKey& closeKey() noexcept { return closeBtn; }
    jfui::PanelKey& seqKey() noexcept { return seqBtn; }
    jfui::LabDoor* labDoorView() noexcept { return labDoor.get(); }
    jfui::FxDoor* fxDoorView() noexcept { return fxDoor.get(); }
    svlscore::ui::ScoreRoom* scoreRoomView() noexcept { return scoreRoom.get(); }
    jfui::PanelKey& scoreKey() noexcept { return scoreBtn; }
    void openDoorForTest (int which) { openDoor (which); }
    jfui::PanelKey& labKey() noexcept { return labBtn; }
    void tickForTest() { timerCallback(); }
    juce::PopupMenu presetListForTest() { return presetFace.list(); }                             // what a click on the preset's name opens
    juce::PopupMenu slotListForTest (int section) { return slotCells[(size_t) section]->list(); }
    std::unique_ptr<juce::AlertWindow> saveDialogForTest (const juce::String& name) { return saveDialog ({}, name); }
    std::unique_ptr<juce::AlertWindow> replaceDialogForTest (const juce::String& family, const juce::String& name) { return replaceDialog (family, name); }
    std::unique_ptr<juce::AlertWindow> deleteDialogForTest (const juce::String& name, bool factory) { return deleteDialog (name, factory); }
    struct SaveTarget { juce::String family, name; bool fixed = false; };   // where SAVE puts a preset now (the open door decides)
    SaveTarget saveTarget() const;
    jfui::PanelKey& saveKey() noexcept { return saveBtn; }
    juce::Component& bpmReadout() noexcept { return bpmFace; }
    juce::String readoutText() const { return bpmFace.shownText(); }
    std::vector<std::pair<juce::String, juce::Rectangle<int>>> sectionsForTest() const;
    juce::String layoutJson() const;   // every section, knob, display and the keyboard, for the Blender scene
    // the camera (owner 31 Oct): the view of the panel for a recording or a lesson; its controls float over the panel
    jfui::Camera& cameraForTest() noexcept { return camera; }
    jfui::CameraPanel& cameraPanelView() noexcept { return *camPanel; }
    jfui::PanelKey& cameraKey() noexcept { return camBtn; }
    void showCameraPanel (bool show);
    void touchAt (juce::Point<int> panelPoint);               // what FOLLOW frames after a press there, at once (the watcher defers it to the release)
    juce::MouseListener& touchWatcherForTest() noexcept { return touchWatcher; }
    bool touchHeldForTest() const noexcept { return touchHeld; }
    juce::Rectangle<int> openDoorRect() const;                 // the open door's full area, empty when none is open
    // the licence gate (owner 7 Nov 2026): the sign-in screen over everything while this computer does not own JING FANG
    jfui::SignInScreen& signInView() noexcept { return *signInScreen; }
    jfui::HoverLine& hoverView() noexcept { return hover; }
    void pointForTest (juce::Component* c, juce::Point<int> at = {}) { hoverTest = c; hoverTestAt = at; followPointer(); }   // a pointer for the checks
    bool signInShown() const noexcept { return signInScreen != nullptr && signInScreen->isVisible(); }

private:
    struct Section { juce::String title; juce::Rectangle<int> r; };
    struct Panel : juce::Component
    {
        explicit Panel (JingFangEditor& e) : ed (e) {}
        void paint (juce::Graphics&) override;                 // PanelFace.cpp
        JingFangEditor& ed;
        std::vector<juce::Image> stills;                       // the front without its live parts, one picture per window size
    };
    /** the dragon (owner 17 Oct: "üzerine koy"): one RGBA layer drawn above the controls; clicks pass through it */
    struct DragonLayer : juce::Component
    {
        DragonLayer() { setInterceptsMouseClicks (false, false); setComponentID ("dragon"); }
        void paint (juce::Graphics&) override;
    };
    /** one slot of the preset synthesizer: the panel's name, the preset number it takes that panel from, the preset's name.
        Left third steps down, right third steps up, the middle opens the list, the wheel steps. */
    struct SlotCell : juce::Component, jfui::HoverZones
    {
        juce::SharedResourcePointer<jfui::FrontLook> look;
        juce::PopupMenu list();                                 // every preset, by category and family
        SlotCell (JingFangProcessor& p, int s) : proc (p), section (s)
        { setMouseCursor (juce::MouseCursor::PointingHandCursor); }
        juce::String hoverText (juce::Point<int>) const override;
        void paint (juce::Graphics&) override;
        void mouseUp (const juce::MouseEvent&) override;
        void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails& w) override { if (w.deltaY != 0.0f) proc.stepSection (section, w.deltaY > 0 ? -1 : 1); }
        void mouseEnter (const juce::MouseEvent&) override { hover = true; repaint(); }
        void mouseExit (const juce::MouseEvent&) override { hover = false; repaint(); }
        JingFangProcessor& proc;
        int section;
        bool hover = false;
    };
    /** BPM on its own small screen outside the preset arrows: SAVE ? [BPM] < preset > PATCH SEQ DRUM SCORE (owner 19 Oct: "BPM yok";
        "ok tuşları bunların dışında kalmış"; KEY taken out again: "key DAW'a kilitlenmiyorsa key koymaya gerek yok"). BPM: drag / wheel, double-click
        120; in a DAW the host's tempo with HOST and a lock, not editable (RU-8 rule 1). */
    struct Readout : juce::Component, jfui::HoverZones
    {
        explicit Readout (JingFangProcessor& p) : proc (p) { setMouseCursor (juce::MouseCursor::UpDownResizeCursor); }
        void paint (juce::Graphics&) override;
        void mouseDown (const juce::MouseEvent&) override;
        void mouseDrag (const juce::MouseEvent&) override;
        void mouseUp (const juce::MouseEvent&) override;
        void mouseDoubleClick (const juce::MouseEvent&) override;
        void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
        juce::String shownText() const;                      // what it shows now (the timer repaints on a change)
        juce::String hoverText (juce::Point<int>) const override
        {
            return "BPM  " + juce::String (juce::roundToInt (proc.tempoBpm())) + (proc.tempoFromHost() ? ": your host sets the tempo" : ": the tempo; drag it or use the wheel, double-click: 120");
        }
        JingFangProcessor& proc;
        float dragFrom = 120;
    };
    struct PresetFace : juce::Component, jfui::HoverZones
    {
        explicit PresetFace (JingFangProcessor& p) : proc (p) { setMouseCursor (juce::MouseCursor::PointingHandCursor); }
        juce::String hoverText (juce::Point<int>) const override { return "PRESET  " + proc.currentName() + ": a click lists them all"; }
        void paint (juce::Graphics&) override;
        void mouseUp (const juce::MouseEvent&) override;
        juce::SharedResourcePointer<jfui::FrontLook> look;
        juce::PopupMenu list();
        JingFangProcessor& proc;
    };

    void timerCallback() override;
    // the camera's REC (Recorder.h): start / stop, one picture of the window per tick, a REC badge while the controls are hidden
    void toggleRecording();
    void captureFrame();
    juce::String recordingStatus() const;
    juce::String recNote;
    bool capturing = false;
    jfui::Knob& addKnob (const juce::String& id, const juce::String& label, juce::Rectangle<int> cell, juce::Component* parent = nullptr);
    void build();
    void addScope (jfui::Scope*, juce::Rectangle<int>);
    void savePreset (const juce::String& family = {}, const juce::String& name = {});   // the window; the arguments: what was typed before
    void saveOrAsk (const juce::String& family, const juce::String& name);              // a preset of yours with that name is never replaced unasked
    std::unique_ptr<juce::AlertWindow> window (const juce::String& title, const juce::String& message);   // SAVE's windows, in the front's look
    std::unique_ptr<juce::AlertWindow> saveDialog (const juce::String& family, const juce::String& name);
    std::unique_ptr<juce::AlertWindow> replaceDialog (const juce::String& family, const juce::String& name);
    std::unique_ptr<juce::AlertWindow> deleteDialog (const juce::String& name, bool factory);   // "Delete preset?"
    void askDelete (int presetIndex);

    JingFangProcessor& proc;
    // keeps the embedded typefaces alive while the editor is open: heros() / mono() look them up through a
    // SharedResourcePointer, which otherwise built all three typefaces again on every call (measured 18 Oct: ~60 % CPU while
    // the doors painted, the owner: "takıldı mı")
    juce::SharedResourcePointer<jfui::Faces> faces;
    Panel panel { *this };
    std::vector<Section> sections;
    std::vector<std::unique_ptr<jfui::Knob>> knobs;
    std::vector<std::unique_ptr<juce::Component>> others;
    std::vector<jfui::Scope*> scopes;
    PresetFace presetFace { proc };
    Readout bpmFace { proc };                                  // its own screen outside the preset arrows (owner 19 Oct)
    jfui::PanelKey prevBtn { "" }, nextBtn { "" }, saveBtn { "SAVE" }, helpBtn { "?" }, patchBtn { "PATCH" }, seqBtn { "SEQ" }, drumBtn { "DRUM" }, scoreBtn { "SCORE" }, normalBtn { "NORMAL" }, microBtn { "MICRO" }, labBtn { "LAB" }, closeBtn { "CLOSE" };
    jfui::Keyboard3 keyboard { proc };
    jfui::BendStrip bendStrip { proc };
    jfui::PatchBay bay { proc, [this] (const juce::String& id, const juce::String& l, juce::Rectangle<int> r, juce::Component* parent) -> jfui::Knob&
                         { return addKnob (id, l, r, parent); } };
    jfui::Lockup lockup;
    svl::connect::NoticeLine notice;                           // SvlConnect: the crash / update line, at the bottom beside the hover line's place
    jfui::HoverLine hover;                                     // bottom left: what the pointer rests on
    juce::Component::SafePointer<juce::Component> hoverTest; juce::Point<int> hoverTestAt;
    DragonLayer dragon;
    std::unique_ptr<jfui::AnalogDoor> seqDoor, drumDoor;
    std::unique_ptr<jfui::LabDoor> labDoor;
    std::unique_ptr<jfui::FxDoor> fxDoor;
    std::unique_ptr<svlscore::ui::ScoreRoom> scoreRoom;
    jfui::PanelKey fxBtn { "FX RACK" };
    bool anyDoorOpen() const;
    bool oscOn (int osc) const;                                // 0..2: the oscillator plays (its type is not OFF)
    juce::Rectangle<int> doorArea;                   // where the doors roll down (help hides what they cover)
    void stopEverything();                                     // Esc on the panel
    bool seqWasRunning = false, drumWasRunning = false, recWasOn = false;
    juce::String seqScratchFor;                                // the loaded preset the SEQ door last cleared for
    void openDoor (int which);                                 // 0 none, 1 PATCH, 2 SEQ, 3 LAB, 4 DRUM, 5 FX, 6 SCORE: one door at a time
    std::vector<std::unique_ptr<SlotCell>> slotCells;
    juce::String lastSlots, lastReadouts;
    int probeTick = 0, probeGaps = 0, probeStalls = 0;
    double probeLastTick = 0, probeGapSum = 0, probeGapMax = 0;
    jfui::Help help;
    // the camera: the panel's transform is the window scale times the camera (resized / applyCamera); FOLLOW frames the open
    // door, else the module last touched (the watcher hears every press on the panel)
    jfui::Camera camera;
    std::unique_ptr<jfui::CameraPanel> camPanel;
    std::unique_ptr<jfui::SignInScreen> signInScreen;
    void followGate();                                         // shows / hides the sign-in screen as the processor's gate says
    jfui::PanelKey camBtn { "CAMERA" };
    juce::Rectangle<int> lastTouched, pendingTouch;
    bool touchHeld = false;                                    // a control is held on the panel: the camera waits (a knob's drag must not move under the hand)
    struct TouchWatcher : juce::MouseListener
    {
        explicit TouchWatcher (JingFangEditor& e) : ed (e) {}
        void mouseDown (const juce::MouseEvent& e) override { ed.noteTouch (e, true); }
        void mouseUp (const juce::MouseEvent& e) override { ed.noteTouch (e, false); }
        JingFangEditor& ed;
    } touchWatcher { *this };
    void noteTouch (const juce::MouseEvent&, bool down);
    void followPointer();                                      // the hover line, every tick
    void applyCamera();
    std::vector<jfui::CameraPanel::Place> cameraPlaces() const;
    juce::String lastFace, lastTuning;
    int lastOscOn = -1;                                        // which oscillators play, as last drawn (their knobs and labels step back when off)
    juce::SharedResourcePointer<jfui::FrontLook> frontLook;     // outlives the window below
    std::unique_ptr<juce::AlertWindow> saveWindow;
    int focusTick = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (JingFangEditor)
};
