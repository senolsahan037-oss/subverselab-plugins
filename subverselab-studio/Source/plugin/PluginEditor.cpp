#include "PluginEditor.h"
#include "Analog.h"

using namespace jfui;
using R = juce::Rectangle<int>;

JingFangEditor::JingFangEditor (JingFangProcessor& p) : juce::AudioProcessorEditor (&p), proc (p)
{
    setOpaque (true);
    addAndMakeVisible (panel);
    build();
    // the row under the device: the hover line at the left, the icon at the right, SvlConnect's line (CONNECT.md) between them,
    // shown only when there is something to say
    const auto hoverPlace = layoutRect (panelLayout()["hover"]).toNearestInt();
    panel.addChildComponent (hover);
    hover.setBounds (hoverPlace.expanded (HoverLine::kShadow));
    notice.setStyle ({ heros (10.5f, true), Pal::cream, Pal::gold, Pal::ground, Pal::gold.withAlpha (0.4f) });
    notice.setBounds (R (hoverPlace.getRight() + 12, 0, lockup.getX() - 21 - hoverPlace.getRight() - 12, 24).withCentre ({ (hoverPlace.getRight() + 12 + lockup.getX() - 21) / 2, lockup.getBounds().getCentreY() }));
    panel.addChildComponent (notice);
    help.setInterceptsMouseClicks (true, false);
    panel.addChildComponent (help);
    help.setBounds (0, 0, kW, kH);
    help.onClosed = [this] { if (proc.isStandalone()) grabKeyboardFocus(); };

    // the camera's controls: over the panel, outside the camera (added after the panel, so above it), hidden until CAMERA
    camPanel = std::make_unique<CameraPanel> (camera, [this] { return cameraPlaces(); },
                                              [this] () -> std::pair<juce::String, juce::Rectangle<int>>
                                              {
                                                  const auto r = openDoorRect();
                                                  if (r.isEmpty()) return { {}, {} };
                                                  return { bay.isOpenOrOpening() ? "PATCH" : seqDoor && seqDoor->isOpenOrOpening() ? "SEQ" : drumDoor && drumDoor->isOpenOrOpening() ? "DRUM"
                                                           : labDoor && labDoor->isOpenOrOpening() ? "LAB" : scoreRoom && scoreRoom->isOpenOrOpening() ? "SCORE" : "FX RACK", r };
                                              });
    camPanel->onClose = [this] { showCameraPanel (false); };
    camPanel->onRec = [this] { toggleRecording(); };
    camPanel->isRecording = [this] { return proc.recorder.isRecording(); };
    camPanel->recStatus = [this] { return recordingStatus(); };
    camPanel->onReveal = [this] { if (const auto f = proc.recorder.lastFile(); f.existsAsFile()) f.revealToUser(); };
    camPanel->setTopLeftPosition (kW - CameraPanel::kPanelW - 6, 14);
    addChildComponent (*camPanel);
    panel.addMouseListener (&touchWatcher, true);
    {   // as the last window left it (a DAW opens a new editor every time the window opens)
        const auto& m = proc.cameraMemory;
        if (m.w > 0.0f) camera.moveTo (Camera::Rect (m.x, m.y, m.w, m.w * (float) kH / (float) kW));
        camera.setMode ((Camera::Mode) juce::jlimit (0, 2, m.mode));
        if (m.px >= 0) camPanel->setTopLeftPosition (juce::jlimit (0, kW - CameraPanel::kPanelW, m.px), juce::jlimit (0, kH - CameraPanel::kPanelH, m.py));
        if (m.shown) showCameraPanel (true);
    }

    // the licence gate: above the panel and the camera's controls, outside the camera (scaled with the window only)
    signInScreen = std::make_unique<SignInScreen> (proc);
    addChildComponent (*signInScreen);
    followGate();

    // in a DAW every key belongs to the DAW: JING FANG takes no computer keys and asks for no focus (RU-8 rule 4)
    setWantsKeyboardFocus (proc.isStandalone());
    setResizable (true, true);
    if (auto* c = getConstrainer())
    {
        c->setFixedAspectRatio ((double) kW / (double) kH);
        c->setSizeLimits (juce::roundToInt (kW * 0.7), juce::roundToInt (kH * 0.7), juce::roundToInt (kW * 1.6), juce::roundToInt (kH * 1.6));
    }
    // open at full size when the screen has room, else scaled down to fit (measured 18 Oct on the owner's 1920 x 1080: the
    // menu bar is 30 px, so 1024 + 28 title bar + 30 left the window 2 px past the bottom)
    float fit = 1.0f;
    if (auto* d = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay())
        fit = jfui::fitScale (d->userArea.getWidth(), d->userArea.getHeight());
    setSize (juce::roundToInt (kW * fit), juce::roundToInt (kH * fit));
    startTimerHz (30);
    if (proc.isStandalone()) juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<JingFangEditor> (this)]
                                                              { if (safe != nullptr && safe->isShowing()) safe->grabKeyboardFocus(); });
}

JingFangEditor::~JingFangEditor()
{
    stopTimer();
    if (proc.recorder.isRecording()) proc.recorder.stop();   // the pictures come from this window: the recording ends with it
    panel.removeMouseListener (&touchWatcher);
    {
        auto& m = proc.cameraMemory;
        const auto v = camera.target();
        m.x = v.getX(); m.y = v.getY(); m.w = camera.mode() == Camera::Mode::whole ? 0.0f : v.getWidth();
        m.mode = (int) camera.mode(); m.shown = camPanel->isVisible(); m.px = camPanel->getX(); m.py = camPanel->getY();
    }
    keyboard.releaseAllComputerKeys();
}

//==============================================================================
// the camera
void JingFangEditor::applyCamera()
{
    const float s = (float) getWidth() / (float) kW;
    panel.setTransform (camera.transform (s));
}

void JingFangEditor::showCameraPanel (bool show)
{
    if (camPanel->isVisible() == show) return;
    camPanel->setVisible (show);
    if (show) camPanel->toFront (false);
    camBtn.repaint();
}

juce::Rectangle<int> JingFangEditor::openDoorRect() const
{
    if (bay.isOpenOrOpening()) return R (bay.getX(), bay.getY(), PatchBay::kFullW, PatchBay::kFullH);
    if ((seqDoor && seqDoor->isOpenOrOpening()) || (drumDoor && drumDoor->isOpenOrOpening()) || (labDoor && labDoor->isOpenOrOpening()) || (fxDoor && fxDoor->isOpenOrOpening())
        || (scoreRoom && scoreRoom->isOpenOrOpening()))
        return doorArea;
    return {};
}

std::vector<jfui::CameraPanel::Place> JingFangEditor::cameraPlaces() const
{
    // the modules, the deck (PLAY and the keyboard as one), the preset synthesizer across the top
    std::vector<CameraPanel::Place> v;
    R deck;
    for (auto& s : sections)
    {
        if (s.title == "PLAY") { deck = s.r.getUnion (keyboard.getBounds()); continue; }
        v.push_back ({ s.title, s.r });
    }
    if (! deck.isEmpty()) v.push_back ({ "KEYBOARD", deck });
    const auto& L = panelLayout();
    if (auto* a = L["synth"].getArray(); a != nullptr && a->size() == 4)
        v.push_back ({ "PRESETS", R (juce::roundToInt ((double) (*a)[0]), juce::roundToInt ((double) (*a)[1]), juce::roundToInt ((double) (*a)[2]), juce::roundToInt ((double) (*a)[3])) });
    return v;
}

void JingFangEditor::noteTouch (const juce::MouseEvent& e, bool down)
{
    // FOLLOW: the module under the last press (a door, when open, is framed instead; the help overlay is not a touch). The camera
    // moves on the release, not the press: a knob dragged while the panel glides under the hand would jump
    if (! down) { touchHeld = false; lastTouched = pendingTouch; return; }
    if (help.isOpen() || e.eventComponent == nullptr || e.eventComponent == &help) return;
    const auto p = e.getEventRelativeTo (&panel).getPosition();
    pendingTouch = {};
    for (auto& pl : cameraPlaces()) if (pl.r.contains (p)) { pendingTouch = pl.r; break; }
    touchHeld = true;
}

void JingFangEditor::followPointer()
{
    // asked on every tick, not on a mouse move: a turned or automated knob keeps its value on the line, a door that opens under a
    // resting pointer changes it, and a pointer that left the window clears it
    if (hoverTest != nullptr) { hover.show (hoverTest, hoverTestAt); return; }
    const auto mouse = juce::Desktop::getInstance().getMainMouseSource();
    auto* c = mouse.isTouch() ? nullptr : mouse.getComponentUnderMouse();
    if (c == nullptr || ! isParentOf (c)) { hover.show (nullptr, {}); return; }
    hover.show (c, c->getLocalPoint (nullptr, mouse.getScreenPosition()).toInt());
}

void JingFangEditor::touchAt (juce::Point<int> p)
{
    R hit;
    for (auto& pl : cameraPlaces()) if (pl.r.contains (p)) { hit = pl.r; break; }
    lastTouched = pendingTouch = hit;
}

jfui::Knob& JingFangEditor::addKnob (const juce::String& id, const juce::String& label, R cell, juce::Component* parent)
{
    knobs.push_back (std::make_unique<Knob> (proc, id, label));
    auto& k = *knobs.back();
    (parent != nullptr ? parent : (juce::Component*) &panel)->addAndMakeVisible (k);
    k.setBounds (cell);
    return k;
}

void JingFangEditor::addScope (jfui::Scope* sc, R r)
{
    others.emplace_back (sc);
    scopes.push_back (sc);
    panel.addAndMakeVisible (sc);
    sc->setBounds (r);
}

void JingFangEditor::build()
{
    auto addOther = [this] (juce::Component* c, R r) { others.emplace_back (c); panel.addAndMakeVisible (c); c->setBounds (r); return c; };
    // every position comes from the layout the front is drawn from (tools/panel_v5/make_layout.py -> layout_v5.json, compiled
    // in), so the controls, their labels and their modules sit together by construction
    const auto& L = panelLayout();
    auto num = [] (const juce::var& v) { return juce::roundToInt ((double) v); };
    auto rectOf = [num] (const juce::var& a) { return R (num (a[0]), num (a[1]), num (a[2]), num (a[3])); };
    auto list = [&L] (const char* k) -> const juce::Array<juce::var>& { static const juce::Array<juce::var> none; auto* a = L[k].getArray(); return a != nullptr ? *a : none; };
    auto btn = [&] (const juce::String& id) { for (auto& b : list ("buttons")) if (b["id"].toString() == id) return rectOf (b["rect"]); return R(); };

    // ---- header: preset browser and the keys beside it
    panel.addAndMakeVisible (prevBtn); prevBtn.arrow = -1; prevBtn.setBounds (btn ("prev")); prevBtn.onClick = [this] { proc.stepPreset (-1); };
    panel.addAndMakeVisible (presetFace); presetFace.setBounds (rectOf (L["synth_lcd"]));
    panel.addAndMakeVisible (bpmFace); bpmFace.setBounds (rectOf (L["bpm_lcd"]));
    // the preset synthesizer's slots, one per panel
    if (auto* sl = L["slots"].getArray())
        for (int i = 0; i < juce::jmin (sl->size(), JingFangProcessor::kNumSections); ++i)
        {
            slotCells.push_back (std::make_unique<SlotCell> (proc, i));
            panel.addAndMakeVisible (*slotCells.back());
            slotCells.back()->setBounds (rectOf ((*sl)[i]));
        }
    panel.addAndMakeVisible (nextBtn); nextBtn.arrow = 1; nextBtn.setBounds (btn ("next")); nextBtn.onClick = [this] { proc.stepPreset (1); };
    panel.addAndMakeVisible (saveBtn); saveBtn.setBounds (btn ("save")); saveBtn.onClick = [this] { savePreset(); };
    prevBtn.setTooltip ("PRESET: the one before"); nextBtn.setTooltip ("PRESET: the next one"); saveBtn.setTooltip ("SAVE: keeps the sound, pattern, kit and tuning as your own preset");
    panel.addAndMakeVisible (patchBtn); patchBtn.setBounds (btn ("patch")); patchBtn.setTooltip ("PATCH: opens the cables and the three LFOs");
    patchBtn.isOn = [this] { return bay.isOpenOrOpening(); };
    patchBtn.onClick = [this] { openDoor (bay.isOpenOrOpening() ? 0 : 1); };
    panel.addAndMakeVisible (seqBtn); seqBtn.setBounds (btn ("seq")); seqBtn.setTooltip ("SEQ: opens the arpeggiator and the step sequencer");
    seqBtn.isOn = [this] { return (seqDoor != nullptr && seqDoor->isOpenOrOpening()) || proc.live().seqStep >= 0; };   // lit: open, or a sequence plays
    seqBtn.onClick = [this] { openDoor (seqDoor != nullptr && seqDoor->isOpenOrOpening() ? 0 : 2); };
    panel.addAndMakeVisible (drumBtn); drumBtn.setBounds (btn ("drum")); drumBtn.setTooltip ("DRUM: opens the drum machine; lit while a beat plays");
    drumBtn.isOn = [this] { return (drumDoor != nullptr && drumDoor->isOpenOrOpening()) || proc.drumStep() >= 0; };   // lit: open, or a beat plays
    drumBtn.onClick = [this] { openDoor (drumDoor != nullptr && drumDoor->isOpenOrOpening() ? 0 : 4); };
    panel.addAndMakeVisible (scoreBtn); scoreBtn.setBounds (btn ("score")); scoreBtn.setTooltip ("SCORE: what you play, or the pattern, as notes; red while REC is on");
    scoreBtn.isOn = [this] { return (scoreRoom != nullptr && scoreRoom->isOpenOrOpening()) || proc.scoreArmed(); };     // lit: open, or REC is on (red)
    scoreBtn.onClick = [this] { openDoor (scoreRoom != nullptr && scoreRoom->isOpenOrOpening() ? 0 : 6); };
    for (auto* k : { &patchBtn, &seqBtn, &drumBtn, &scoreBtn }) k->fontPx = 9.6f;
    panel.addChildComponent (closeBtn);
    closeBtn.setTooltip ("CLOSE: back to the panel (Esc)");
    closeBtn.onClick = [this] { openDoor (0); };
    panel.addAndMakeVisible (helpBtn); helpBtn.setBounds (btn ("help")); helpBtn.fontPx = 14.0f; helpBtn.setTooltip ("HELP: a number beside each part explains it");
    helpBtn.isOn = [this] { return help.isOpen(); };
    helpBtn.onClick = [this]
    {
        if (help.isOpen()) help.close();
        else
        {
            if (! camera.isWhole()) camera.whole();            // the popovers are laid out on the whole panel: under the camera one could lie outside the window
            help.setCovered (anyDoorOpen() ? doorArea : R()); help.open();
        }
        helpBtn.repaint();
    };
    // CAMERA: on the device's title band, right of the title (the header strip has no room left); lit while the controls show
    // or the view is not the whole panel
    panel.addAndMakeVisible (camBtn);
    camBtn.setBounds (rectOf (L["camera"]));
    camBtn.fontPx = 9.5f;
    camBtn.setTooltip ("CAMERA: brings the view closer, for a recording or a lesson");
    camBtn.isOn = [this] { return camPanel != nullptr && (camPanel->isVisible() || ! camera.isWhole()); };
    camBtn.onClick = [this] { showCameraPanel (! camPanel->isVisible()); };

    // ---- modules, knobs (photoreal, their labels drawn by the panel), selectors, screens
    for (auto& s : list ("sections")) sections.push_back ({ s["title"].toString(), rectOf (s["rect"]) });
    for (auto& k : list ("knobs"))
    {
        const float cx = (float) (double) k["c"][0], cy = (float) (double) k["c"][1], d = (float) (double) k["d"];
        const int box = juce::roundToInt (d + 8.0f);
        addKnob (k["id"].toString(), k["label"].toString(), R (juce::roundToInt (cx - box * 0.5f), juce::roundToInt (cy - box * 0.5f), box, box));
    }
    for (auto& st : list ("steppers")) addOther (new TypeStepper (proc, st["id"].toString()), rectOf (st["rect"]));
    for (auto& sg : list ("segments"))
    {
        juce::StringArray labels;
        if (auto* a = sg["labels"].getArray()) for (auto& l : *a) labels.add (l.toString());
        addOther (new Segments (proc, sg["id"].toString(), labels), rectOf (sg["rect"]));
    }
    for (auto& sc : list ("scopes"))
    {
        const auto id = sc["id"].toString(); const auto r = rectOf (sc["rect"]);
        if (id.startsWith ("osc")) addScope (new OscScope (proc, id.getTrailingIntValue() - 1), r);
        else if (id == "filter") addScope (new FilterScope (proc), r);
        else if (id == "amp_env" || id == "filter_env") addScope (new EnvScope (proc, id + "."), r);
        else if (id == "pitch") addScope (new PitchScope (proc), r);
    }

    // ---- keyboard deck. NORMAL and MICRO are gone (owner 27 Dec 2026, "2"): every MIDI key plays its piano pitch, the outer rows on
    // the screen and the wheel give the commas. The two keys stay as hidden members (the demo film's script still names them);
    // LAB takes MICRO's middle place in PLAY
    panel.addChildComponent (normalBtn); normalBtn.setBounds (btn ("normal"));
    panel.addChildComponent (microBtn); microBtn.setBounds (btn ("micro"));
    panel.addAndMakeVisible (labBtn); labBtn.setBounds (btn ("micro"));
    labBtn.isOn = [this] { return labDoor != nullptr && labDoor->isOpenOrOpening(); };
    labBtn.onClick = [this] { openDoor (labDoor != nullptr && labDoor->isOpenOrOpening() ? 0 : 3); };
    labBtn.setTooltip (JingFangProcessor::labUnlocked() ? "LAB: tunings to load, learn from a recording and morph" : "LAB: the Tuning Lab (locked in this version)");
    normalBtn.isOn = [this] { return proc.exactValue (svl::TUNE_MODE) < 0.5f; };
    microBtn.isOn = [this] { return proc.exactValue (svl::TUNE_MODE) > 0.5f; };
    normalBtn.setTooltip ("NORMAL: every key plays its usual note");
    microBtn.setTooltip ("MICRO: every note plays on its own row, low, middle or high");
    auto* mode = proc.apvts.getParameter ("tuning.mode");
    normalBtn.onClick = [this, mode] { setParamGesture (mode, 0.0f); keyboard.releaseAllComputerKeys(); };
    microBtn.onClick = [this, mode] { setParamGesture (mode, 1.0f); keyboard.releaseAllComputerKeys(); };
    panel.addAndMakeVisible (keyboard);
    keyboard.setBounds (rectOf (L["keyboard"]));
    {   // the bend strip in the keyboard's left column, beside the three manuals (owner 8 Dec: in place of the row arrows)
        keyboard.addAndMakeVisible (bendStrip);
        const auto top = keyboard.manualRect (2), bottom = keyboard.manualRect (0);
        bendStrip.setBounds (juce::Rectangle<float> (2.0f, top.getY(), jfui::Keyboard3::kLabelW - 4.0f, bottom.getBottom() - top.getY()).toNearestInt());
        keyboard.onShiftNote = [this] { bendStrip.sharpUsedShift(); const auto mk = juce::ModifierKeys::getCurrentModifiers(); bendStrip.setKeys (false, mk.isCtrlDown(), mk.isAltDown()); };
    }
    panel.addAndMakeVisible (lockup);
    lockup.setBounds (rectOf (L["lockup"]));
    // the dragon over everything below the cable compartment and the help (click-through)
    panel.addAndMakeVisible (dragon);
    dragon.setBounds (0, 0, kW, kH);
        // (the big renders are drawn through drawScaledCached: buffering the whole panel left ghosts of the doors)
    // the cable compartment: a door that rolls down over the modules
    panel.addChildComponent (bay);
    {   // the same place as the other doors (doors.json "origin": the modules' area)
        const auto& o = jfui::doorsLayout()["origin"];
        bay.setTopLeftPosition ((int) o[0], (int) o[1]);
    }
    bay.snapOpen (false);
    // the SEQ door: over all the modules (rows A..D)
    {
        R area;
        for (auto& sct : sections) if (sct.title != "PLAY") area = area.isEmpty() ? sct.r : area.getUnion (sct.r);
        auto maker = [this] (const juce::String& id, const juce::String& l, juce::Rectangle<int> r, juce::Component* parent) -> jfui::Knob&
                     { return addKnob (id, l, r, parent); };
        doorArea = area.expanded (4);
        seqDoor = std::make_unique<jfui::AnalogDoor> (proc, maker, area.expanded (4), "seq", [this] { return proc.live().seqStep; });
        panel.addChildComponent (*seqDoor);
        seqDoor->snapOpen (false);
        drumDoor = std::make_unique<jfui::AnalogDoor> (proc, maker, area.expanded (4), "drum", [this] { return proc.drumStep(); });
        panel.addChildComponent (*drumDoor);
        drumDoor->snapOpen (false);
        // the Tuning Lab door: the same place
        labDoor = std::make_unique<jfui::LabDoor> (proc, area.expanded (4));
        panel.addChildComponent (*labDoor);
        labDoor->snapOpen (false);
        // the FX rack door: the same place; its key sits in the REVERB module's title bar (the panel's FX row)
        fxDoor = std::make_unique<jfui::FxDoor> (proc, maker, area.expanded (4));
        panel.addChildComponent (*fxDoor);
        fxDoor->snapOpen (false);
        scoreRoom = std::make_unique<svlscore::ui::ScoreRoom> (proc, area.expanded (4));
        panel.addChildComponent (*scoreRoom);
        scoreRoom->snapOpen (false);
        for (auto& sct : sections)
            if (sct.title == "REVERB")
                fxBtn.setBounds (R (sct.r.getRight() - 93, sct.r.getY() + 4, 84, 19));
        panel.addAndMakeVisible (fxBtn);
        fxBtn.toBehind (&bay);                                 // under every door (they roll down over the REVERB module)
        fxBtn.fontPx = 9.5f;
        fxBtn.setTooltip ("FX RACK: opens EQ, compressor, chorus / flanger / phaser, echo types");
        fxBtn.isOn = [this] { return fxDoor != nullptr && fxDoor->isOpenOrOpening(); };
        fxBtn.onClick = [this] { openDoor (fxDoor != nullptr && fxDoor->isOpenOrOpening() ? 0 : 5); };
    }

    // ---- help: one popover per section
    auto sec = [this] (const juce::String& t) { for (auto& s : sections) if (s.title == t) return s.r; return R(); };
    // the number sits on the module's left edge, at the height of its title: clear of the title and of every key beside it
    auto mark = [&] (const juce::String& t) { const auto r = sec (t); return juce::Point<int> (r.getX(), r.getY() + 13); };
    auto over = [] (const PanelKey& k) { return juce::Point<int> (k.getBounds().getCentreX(), k.getY() - 10); };   // above its key
    help.setEntries ({
        { "Preset synthesizer", "The arrows load a whole preset; every slot below then shows its name. Each slot is one panel of the "
                     "synth: give it another preset and only that panel takes that preset's settings - OSC 1 from 5, OSC 2 from 9, the "
                     "amp envelope from 17. Click the left or right of a slot to step, the middle for the list, or use the wheel. SAVE "
                     "keeps the mix as your own preset, with where each panel came from. Double-click a knob: back to its slot's value.", presetFace.getBounds(), { saveBtn.getX() - 22, saveBtn.getBounds().getCentreY() } },
        { "Oscillators", "Three oscillators: saw, square (PW sets the width), triangle, sine, white or pink noise, and string (a plucked "
                         "string; RING is how long it rings, BRIGHT how bright). OCT, SEMI and FINE tune each one; DECAY fades it on "
                         "its own after the note starts (0 = no fade). UNISON stacks up to 8 copies of a saw / square / triangle / sine, "
                         "DETUNE spreads their pitch and SPREAD their place left to right.", sec ("OSC 1"), mark ("OSC 1") },
        { "Filter", "LP, BP, HP or notch. KEY makes the cutoff follow the key; ENV moves it with the filter envelope and VEL with "
                    "velocity, both in octaves. DRIVE saturates the signal before the filter.", sec ("FILTER"), mark ("FILTER") },
        { "Envelopes", "Attack, decay, sustain and release of the level and of the filter. The three curve knobs bend the attack, decay "
                       "and release stages.", sec ("AMP ENVELOPE"), mark ("AMP ENVELOPE") },
        { "Pitch, click, drum", "PITCH adds a falling pitch at the start of every note (kicks, 808s, toms); its DECAY is how fast it falls. "
                                "CLICK is a short noise burst, TONE its high-pass. The DRUM switch plays every key at the DRUM knob's pitch, KEY "
                                "brings the key back in; 1SHOT plays each note to its end. CHOKE: above 0, a new note cuts every note still sounding.", sec ("PITCH  CLICK  DRUM"), mark ("PITCH  CLICK  DRUM") },
        { "Drift and floor", "Slow random movement of pitch and level per voice, the life inside a held note. FLOOR puts quiet pink noise "
                             "under the note.", sec ("DRIFT  FLOOR"), mark ("DRIFT  FLOOR") },
        { "Voice", "POLY plays chords; MONO and LEGATO play one note (LEGATO does not restart the envelopes). GLIDE slides between "
                   "notes. VOICES: how many can sound at once. VEL: how much velocity changes the level. BEND: pitch-wheel range in "
                   "semitones. LEVEL: how loud the synth is, before the effects.", sec ("VOICE  OUTPUT"), mark ("VOICE  OUTPUT") },
        { "Tuning", "GRID divides the octave into equal steps (53: one step is 22.64 cents). HIGH ROW and LOW ROW: how many steps the "
                    "high and low rows on the screen are away. A4: the reference pitch.", sec ("TUNING"), mark ("TUNING") },
        { "Keys", "Every key plays its piano pitch, from any MIDI keyboard, the host or the computer keys. The middle row on the screen is the key as it is; "
                  "the high and low rows play it a grid step above or below. The wheel's STEP bends to the next step. LAB opens the Tuning Lab.", sec ("PLAY"), mark ("PLAY") },
        { "Tuning Lab", "A guide: the Lab's tuning marks its notes on the keys (the others pale) and the wheel's STEP bends to its pitches; every key still plays its piano pitch. Two tunings, A and B. LOAD reads Scala files (.scl, .kbm); LEARN listens to a recording of a solo line and "
                        "finds its steps, and when a step sounds lower on the way down than on the way up, it keeps both; EXPORT "
                        "writes them back as Scala files. MORPH moves every key from A to B. DIRECTION plays a step's falling value "
                        "when the melody comes down onto it. ADAPTIVE lets each new note settle on the simple ratio nearest its "
                        "tuned pitch (within the WINDOW); HOME PULL keeps chords from drifting away. WHAT SOUNDS lists each interval "
                        "you hold: its cents, the nearest ratio, how far off it is and how fast it beats.", labBtn.getBounds(), { labBtn.getX() - 11, labBtn.getBounds().getCentreY() } },
        { "Bender", "The lever at the left of the keys. Drag it right and the held notes bend up, drag it left and they bend down, push it up and a "
                    "vibrato comes in; let go and a spring takes it back. The word under it is a switch, click it: with STEP a note lands on the "
                    "next key of the tuning that plays, however far that is; with SEMI it bends by the BEND knob's semitones. The pitch wheel of "
                    "your MIDI keyboard moves it too, and so do the computer keys: Shift up, Ctrl down, Alt vibrato.",
                    bendStrip.getBounds() + keyboard.getPosition(), { keyboard.getX() + 14, keyboard.getY() + 12 } },
        { "The three rows", "Top = high row, middle = the usual keys, bottom = low row. Click to play: the middle row is the key at its piano pitch, "
                            "the outer rows sound one grid step away. Computer keys as in Live: A W S E D F T G Y H U J K, Z / X octave. "
                            "A MIDI keyboard always plays the piano's pitch; the wheel's STEP bends to the next step.", keyboard.getBounds(), { keyboard.getX() + 64, keyboard.getY() + 12 } },
        { "Effects", "DRIVE warms and pushes the sound (TONE darkens or brightens it). ECHO repeats it in time with the song: TIME is the "
                     "note length, FEEDBACK how many repeats, DAMP darkens each repeat. REVERB puts it in a room or a hall: SIZE, DECAY, "
                     "PRE (the gap before the room answers), DAMP. MIX sets how much of each you hear. FX RACK opens the rest of the rack, in "
                     "the order the sound passes: EQ (LOW and HIGH shelves, MID at its FREQ, the curve shows the result), COMP (THRESHOLD, "
                     "RATIO, ATTACK, RELEASE, MAKEUP; GR shows how much it turns down), then DRIVE, MOD (chorus, flanger or phaser: RATE, "
                     "DEPTH, FEEDBACK, MIX), ECHO (ping-pong, stereo, mono or tape) and REVERB. The FX slot of the preset synthesizer takes "
                     "all of these from one preset.", sec ("DRIVE"), mark ("DRIVE") },
        { "FM", "Oscillator 2 bends the phase of oscillator 1, 3 or both: a bell, a tine, a growl. Turn oscillator 2's level down to "
                "hear only what it does to the others.", sec ("FM"), mark ("FM") },
        { "Patch, sequencer, drums", "PATCH opens the cable compartment: three LFOs, the sources (top row) and the destinations. Drag "
                   "from a source to a destination to lay a cable; pull it out to move it, drop it anywhere else to remove it. SEQ opens "
                   "the arpeggiator and the 16-step sequencer, drawn as a piano roll: click a note to select its step (its NOTE, VEL, GATE, PROB "
                   "and RATCH knobs and ROW, SLIDE and ACC switches appear on the right), click an empty place to add a note, drag to move it, "
                   "double-click to remove it, shift-click to add a chord note; the selector at the left sets the order: forward, reverse, bounce or "
                   "random; the sequencer follows the key you hold (HOLD) or runs on its own (FREE; PLAY starts it, again stops it). GENERATE writes "
                   "a pattern for the loaded sound (ROLL: all new, RHYTHM: new rhythm, NOTES: new notes; DENSITY, COMPLEX, MUTATE, RANGE; the "
                   "arrows step through your recent rolls). DRUM opens the drum "
                   "machine: eight tracks, each playing a drum sound you pick, with 16 steps (click: on, again: accent; right-click: off); hold a "
                   "key to play the beat, or PLAY to run it on its own; ROLL writes a new beat for the kit. CLEAR "
                   "on either door wipes its steps. Arps, sequences "
                   "and beats are part of a preset: SAVE keeps yours, and the SEQ and DRUMS slots take them from any preset.", seqBtn.getBounds(), over (seqBtn) },
        { "Score", "What you play, or what a pattern plays, as notes on a staff. LIVE holds what you played while REC was on: every REC starts "
                   "a new take, with OVERDUB it plays on top of the one that is there, CLEAR empties it; a pattern that runs with PLAY is never "
                   "written there. SEQ shows the pattern of the sequencer or the arp, GENERATE the last roll. FOLLOW turns the page to what you "
                   "touched last; a source key keeps it. When the notes leave the twelve equal steps, gold signs show how many commas each one is "
                   "raised or lowered. MUSICXML is for notation programs, MIDI for your DAW (commas as pitch bends): a click saves the "
                   "file in Music / JING FANG / Score, a drag hands it over. A LIVE take is not saved with your project: it is gone when the plug-in "
                   "closes, so keep the ones you want as a file.", scoreBtn.getBounds(), over (scoreBtn) },
        { "Camera", "The view of the panel, for a recording, a stream or a lesson: the window shows a part of the device, closer. "
                    "WHOLE shows all of it; FOLLOW moves to the open page, else to the module you touch. On the map, click a module "
                    "to go there, drag the gold frame to move, use the wheel to zoom; - and + step the zoom. Drag the title of the "
                    "controls to put them anywhere, x hides them (the view stays). Only the view moves: every control keeps working "
                    "where it is, and the sound does not change.", camBtn.getBounds(), { camBtn.getX() - 22, camBtn.getBounds().getCentreY() } } });
}

void JingFangEditor::openDoor (int which)
{
    if (labDoor && labDoor->learnOpen() && which != 3) return;   // LEARN works on its own page: no other page until it is done

    // SEQ on an instrument preset (no sequence, no arp) starts from an empty grid; on a Sequence / Arp preset it edits that
    // preset's pattern (owner 18 Oct: "seçilen enstrüman bir sequencer ya da arpejleyici ise düzenleme modu açılmalı, bir
    // enstrüman seçildiyse sıfırdan bir şey sequence ediliyor demektir")
    // only for an instrument preset as it was loaded (no unit on, steps untouched), once per loaded preset: a pattern the user
    // wrote and switched off is never wiped (bug sweep round 2)
    if (which == 2 && seqDoor && ! seqDoor->isOpenOrOpening())
    {
        const juce::String loadedId = proc.currentFamily() + "/" + proc.currentName();
        bool untouched = proc.loadedValue ("seq.on") < 0.5f && proc.loadedValue ("arp.on") < 0.5f
                      && proc.exactValue (svl::SEQ_ON) < 0.5f && proc.exactValue (svl::ARP_ON) < 0.5f && loadedId != seqScratchFor;
        for (int st = 1; st <= 16 && untouched; ++st)
        {
            const auto id = "seq.s" + juce::String (st) + ".on";
            untouched = std::abs (proc.apvts.getRawParameterValue (id)->load() - proc.loadedValue (id)) < 0.5f;
        }
        if (untouched)
        {
            seqScratchFor = loadedId;
            proc.armGlide();
            for (int st = 1; st <= 16; ++st)
                if (auto* p = proc.apvts.getParameter ("seq.s" + juce::String (st) + ".on")) setParamGesture (p, 0.0f);
        }
    }
    bay.setOpen (which == 1);
    if (seqDoor) seqDoor->setOpen (which == 2);
    if (labDoor) labDoor->setOpen (which == 3);
    if (drumDoor) drumDoor->setOpen (which == 4);
    if (fxDoor) fxDoor->setOpen (which == 5);
    if (scoreRoom) scoreRoom->setOpen (which == 6);
    patchBtn.repaint(); seqBtn.repaint(); labBtn.repaint(); drumBtn.repaint(); fxBtn.repaint(); scoreBtn.repaint();
}

std::vector<std::pair<juce::String, juce::Rectangle<int>>> JingFangEditor::sectionsForTest() const
{
    std::vector<std::pair<juce::String, juce::Rectangle<int>>> v;
    for (auto& s : sections) v.push_back ({ s.title, s.r });
    return v;
}

juce::String JingFangEditor::layoutJson() const
{
    auto rect = [] (juce::Rectangle<int> r) { return "[" + juce::String (r.getX()) + "," + juce::String (r.getY()) + "," + juce::String (r.getWidth()) + "," + juce::String (r.getHeight()) + "]"; };
    juce::String j = "{\n \"size\": [" + juce::String (kW) + "," + juce::String (kH) + "],\n \"sections\": [";
    for (size_t i = 0; i < sections.size(); ++i) j << (i ? "," : "") << "\n  {\"title\": \"" << sections[i].title << "\", \"rect\": " << rect (sections[i].r) << "}";
    j << "\n ],\n \"knobs\": [";
    bool first = true;
    for (auto& k : knobs)
        if (k->getParentComponent() == &panel) { j << (first ? "" : ",") << "\n  {\"id\": \"" << k->paramId() << "\", \"rect\": " << rect (k->getBounds()) << "}"; first = false; }
    j << "\n ],\n \"displays\": [";
    for (size_t i = 0; i < scopes.size(); ++i) j << (i ? "," : "") << "\n  " << rect (scopes[i]->getBounds());
    j << "\n ],\n \"keyboard\": " << rect (keyboard.getBounds()) << ",\n \"preset\": " << rect (presetFace.getBounds())
      << ",\n \"keys\": [" << rect (prevBtn.getBounds()) << "," << rect (nextBtn.getBounds()) << "," << rect (saveBtn.getBounds()) << ","
      << rect (patchBtn.getBounds()) << "," << rect (helpBtn.getBounds()) << "," << rect (normalBtn.getBounds()) << "," << rect (microBtn.getBounds()) << "],"
      << "\n \"lockup\": " << rect (lockup.getBounds()) << "\n}\n";
    return j;
}

Knob* JingFangEditor::knob (const juce::String& id) const
{
    for (auto& k : knobs) if (k->paramId() == id) return k.get();
    return nullptr;
}

void JingFangEditor::resized()
{
    const float s = (float) getWidth() / (float) kW;
    panel.setBounds (0, 0, kW, kH);
    applyCamera();                                             // the window scale times the camera
    if (camPanel != nullptr) camPanel->setTransform (juce::AffineTransform::scale (s));   // the controls scale with the window, not with the camera
    if (signInScreen != nullptr) { signInScreen->setBounds (0, 0, kW, kH); signInScreen->setTransform (juce::AffineTransform::scale (s)); }
}

void JingFangEditor::paint (juce::Graphics& g) { g.fillAll (Pal::ground); }

//==============================================================================
// the camera's REC
void JingFangEditor::toggleRecording()
{
    auto& rec = proc.recorder;
    if (rec.isRecording())
    {
        rec.stop();
        const auto f = rec.lastFile();
        recNote = f.existsAsFile() ? "Saved: " + f.getFileName() + "  (click to show)" : "Not saved: " + rec.lastError();
    }
    else
    {
        const int w = 1920, h = 2 * juce::roundToInt (960.0 * (double) getHeight() / (double) juce::jmax (1, getWidth()));
        juce::String err;
        recNote = rec.start (jfrec::Recorder::nextFile(), w, h, proc.getSampleRate(), err) ? juce::String() : "Not recording: " + err;
    }
    if (camPanel != nullptr) camPanel->repaint();
    repaint();
}

juce::String JingFangEditor::recordingStatus() const
{
    const auto& rec = proc.recorder;
    if (rec.isRecording())
    {
        const int t = (int) rec.seconds();
        return "REC " + juce::String (t / 60).paddedLeft ('0', 2) + ":" + juce::String (t % 60).paddedLeft ('0', 2) + "  " + jfui::kVideoFolder;
    }
    return recNote;
}

void JingFangEditor::captureFrame()
{
    // the window as it is, without the camera's controls and the REC badge: what the viewer of the video should see
    capturing = true;
    const bool controls = camPanel != nullptr && camPanel->isVisible();
    if (controls) camPanel->setVisible (false);
    // 1920 wide: ~11.6 ms a picture on an M2 (rec_check, 8 Dec), the lit knobs come from their cache (Ui.cpp litKnob)
    const float sc = (float) proc.recorder.width() / (float) juce::jmax (1, getWidth());
    const auto img = createComponentSnapshot (getLocalBounds(), true, sc);
    if (controls) camPanel->setVisible (true);
    capturing = false;
    proc.recorder.pushFrame (img);
}

void JingFangEditor::paintOverChildren (juce::Graphics& g)
{
    if (capturing || ! proc.recorder.isRecording() || (camPanel != nullptr && camPanel->isVisible())) return;
    // recording with the camera's controls hidden: a small REC badge, top left (never in the video)
    const auto b = juce::Rectangle<float> (10.0f, 10.0f, 96.0f, 22.0f);
    g.setColour (juce::Colours::black.withAlpha (0.7f)); g.fillRoundedRectangle (b, 4.0f);
    const bool lit = (juce::Time::getMillisecondCounter() / 500) % 2 == 0;
    g.setColour (lit ? juce::Colour (0xffE0241A) : juce::Colour (0xff5a1410));
    g.fillEllipse (juce::Rectangle<float> (9.0f, 9.0f).withCentre ({ b.getX() + 12.0f, b.getCentreY() }));
    g.setColour (juce::Colour (0xffE0241A)); g.setFont (heros (10.0f, true));
    const int t = (int) proc.recorder.seconds();
    g.drawText ("REC " + juce::String (t / 60).paddedLeft ('0', 2) + ":" + juce::String (t % 60).paddedLeft ('0', 2),
                b.withTrimmedLeft (22.0f), juce::Justification::centredLeft, false);
}


bool JingFangEditor::oscOn (int osc) const
{
    auto* t = proc.apvts.getRawParameterValue ("osc" + juce::String (osc + 1) + ".type");
    return t == nullptr || t->load() > 0.5f;
}

//==============================================================================
void JingFangEditor::DragonLayer::paint (juce::Graphics& g)
{
    static const juce::Image img = juce::ImageFileFormat::loadFrom (BinaryData::dragon_overlay_png, (size_t) BinaryData::dragon_overlay_pngSize);
    if (! img.isValid()) return;
    drawScaledCached (g, img, getLocalBounds().toFloat());
}

//==============================================================================
/** the preset most of the panels come from: the base of the sound (-1: none) */
static int baseSlot (const JingFangProcessor& p)
{
    int base = -1, most = 0;
    for (int i = 0; i < JingFangProcessor::kNumSections; ++i)
    {
        const int mine = p.sectionSlot (i);
        int n = 0;
        for (int j = 0; j < JingFangProcessor::kNumSections; ++j) n += p.sectionSlot (j) == mine ? 1 : 0;
        if (n > most) { most = n; base = mine; }
    }
    return base;
}

void JingFangEditor::SlotCell::paint (juce::Graphics& g)
{
    // owner 17 Oct: names, not numbers. The panel's name small on top, the preset's name below; < > in the lower corners. A panel that
    // follows the base preset is quiet, one that comes from another preset is lit (2.0)
    const auto b = getLocalBounds().toFloat().reduced (2.0f, 2.0f);
    if (hover) { g.setColour (kLed.withAlpha (0.10f)); g.fillRoundedRectangle (b, 3.0f); g.setColour (kLed.withAlpha (0.5f)); g.drawRoundedRectangle (b, 3.0f, 1.0f); }
    const int idx = proc.sectionSlot (section);
    const auto& list = proc.presets();
    // 14 cells share the strip: the cell carries a short name (the full name is in the tooltip and the help)
    static const char* const kShort[] = { "OSC 1", "OSC 2", "OSC 3", "FILTER", "AMP ENV", "FLT ENV", "PITCH", "DRIFT", "VOICE", "FM",
                                          "TUNING", "FX", "SEQ", "DRUMS" };
    const juce::String nm (section >= 0 && section < (int) std::size (kShort) ? kShort[section] : JingFangProcessor::sectionName (section));
    const bool own = idx >= 0 && idx != baseSlot (proc);       // this panel plays another preset's settings than the rest
    if (own)
    {
        g.setColour (kLed.withAlpha (0.13f)); g.fillRoundedRectangle (b.reduced (0.0f, 1.0f), 4.0f);
        g.setColour (kLed); g.fillRect (b.getX() + 10.0f, b.getBottom() - 3.5f, b.getWidth() - 20.0f, 2.0f);
    }
    float px = 8.4f;
    while (px > 7.4f && trackedWidth (nm, heros (px, true), 0.06f) > b.getWidth() - 3.0f) px -= 0.1f;
    g.setColour (own ? Pal::cream : Modern::label.withAlpha (0.82f));
    drawTracked (g, nm, b.withTrimmedTop (3.0f).withHeight (13.0f), heros (px, true), 0.06f, juce::Justification::centred);
    const auto arrow = kKeyTextDim.withAlpha (hover ? 1.0f : 0.45f);
    {   // in the lower corners: beside the name they left 35 px for it, and 50 of the 369 names were cut off, "Kalimba" among them (22 Dec)
        juce::Path l, r; const float cy = b.getBottom() - 6.0f, lx = b.getX() + 6.0f, rx = b.getRight() - 6.0f;
        l.addTriangle (lx - 2.5f, cy, lx + 2.0f, cy - 3.5f, lx + 2.0f, cy + 3.5f);
        r.addTriangle (rx + 2.5f, cy, rx - 2.0f, cy - 3.5f, rx - 2.0f, cy + 3.5f);
        g.setColour (arrow); g.fillPath (l); g.fillPath (r);
    }
    const juce::String txt = idx >= 0 && idx < (int) list.size() ? list[(size_t) idx].name : juce::String ("-");
    g.setColour (own ? kLed : Modern::labelDim);
    const auto nameBox = b.withTrimmedTop (16.5f).withTrimmedBottom (9.5f).reduced (1.0f, 0.0f);
    struct Piece { juce::String text; bool glued; };            // a word, or what stands before / behind a hyphen in it (glued: no space before it)
    std::vector<Piece> pieces;
    for (auto& word : juce::StringArray::fromTokens (txt, " ", {}))
        for (int from = 0; from < word.length();)
        {
            const int hyphen = word.indexOfChar (from, '-'), to = hyphen < 0 ? word.length() : hyphen + 1;
            pieces.push_back ({ word.substring (from, to), from > 0 });
            from = to;
        }
    auto onLines = [&] (float px)                               // the pieces on up to three lines; none when they do not fit at this size
    {
        juce::StringArray lines; juce::String line;
        for (auto& [word, glued] : pieces)
        {
            const auto longer = line.isEmpty() ? word : line + (glued ? "" : " ") + word;
            if (juce::GlyphArrangement::getStringWidth (heros (px, true), longer) <= nameBox.getWidth()) { line = longer; continue; }
            if (line.isNotEmpty()) lines.add (line);
            line = word;
            if (juce::GlyphArrangement::getStringWidth (heros (px, true), word) > nameBox.getWidth()) return juce::StringArray();
        }
        lines.add (line);
        return lines.size() <= 3 ? lines : juce::StringArray();
    };
    float fs = 11.0f;                                           // as large as fits
    auto lines = onLines (fs);
    while (lines.isEmpty() && fs > 7.0f) lines = onLines (fs -= 0.25f);
    g.setFont (heros (fs, true));
    if (lines.isEmpty()) g.drawFittedText (txt, nameBox.toNearestInt(), juce::Justification::centred, 3, 0.8f);   // one very long word of a buyer's own name
    const float pitch = juce::jmin (fs * 1.14f, nameBox.getHeight() / (float) juce::jmax (1, lines.size()));
    float ly = nameBox.getCentreY() - 0.5f * pitch * (float) lines.size();
    for (auto& l : lines) { g.drawText (l, juce::Rectangle<float> (b.getX(), ly, b.getWidth(), pitch), juce::Justification::centred, false); ly += pitch; }
}

juce::String JingFangEditor::SlotCell::hoverText (juce::Point<int> at) const
{
    const int idx = proc.sectionSlot (section);
    const bool left = at.x < getWidth() / 3, right = at.x > getWidth() * 2 / 3;
    return juce::String (JingFangProcessor::sectionName (section)) + "  " + (idx >= 0 && idx < (int) proc.presets().size() ? proc.presets()[(size_t) idx].name : juce::String ("-"))
         + ": the preset this panel comes from; a click: " + (left ? "one back" : right ? "one on" : "the list");
}

void JingFangEditor::SlotCell::mouseUp (const juce::MouseEvent& e)
{
    if (! contains (e.getPosition())) return;
    const float w = (float) getWidth();
    if (e.position.x < w / 3.0f) { proc.stepSection (section, -1); return; }
    if (e.position.x > w * 2.0f / 3.0f) { proc.stepSection (section, 1); return; }
    juce::Component::SafePointer<SlotCell> safe (this);
    list().showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this), [safe] (int r)
    {
        if (safe != nullptr && r > 0) safe->proc.loadSection (safe->section, r - 1);
    });
}

juce::PopupMenu JingFangEditor::SlotCell::list()
{
    juce::PopupMenu m;
    // category -> family -> preset, as the preset menu
    juce::String cat, fam; juce::PopupMenu catMenu, sub;
    const auto& all = proc.presets();
    auto closeFamily = [&] { if (fam.isNotEmpty()) catMenu.addSubMenu (fam, sub); sub = juce::PopupMenu(); };
    auto closeCategory = [&] { closeFamily(); if (cat.isNotEmpty()) m.addSubMenu (cat, catMenu); catMenu = juce::PopupMenu(); };
    for (int i = 0; i < (int) all.size(); ++i)
    {
        const auto c = JingFangProcessor::categoryOf (all[(size_t) i].group);
        if (c != cat) { closeCategory(); cat = c; fam = {}; }
        if (all[(size_t) i].group != fam) { closeFamily(); fam = all[(size_t) i].group; }
        sub.addItem (i + 1, juce::String (i + 1).paddedLeft ('0', 3) + "  " + all[(size_t) i].name, true, i == proc.sectionSlot (section));
    }
    closeCategory();
    m.setLookAndFeel (&look.get());
    return m;
}

//==============================================================================
void JingFangEditor::PresetFace::paint (juce::Graphics& g)
{
    const auto b = getLocalBounds().toFloat().reduced (0.5f);
    g.setColour (kLed);
    // centred: family over name, like the screen sits centred on the unit
    drawTracked (g, proc.shownFamily().toUpperCase(), { b.getX() + 14.0f, b.getY() + 5.0f, b.getWidth() - 28.0f, 13.0f }, heros (9.6f, true), 0.22f,
                 juce::Justification::centred);
    g.setColour (kKeyText);
    g.setFont (heros (22.0f, true));
    g.drawFittedText (proc.currentName(), juce::Rectangle<int> (juce::roundToInt (b.getX()) + 16, juce::roundToInt (b.getY()) + 18, juce::roundToInt (b.getWidth()) - 32, 28),
                      juce::Justification::centred, 1, 0.75f);
    if (proc.isModified()) { g.setColour (Pal::gold); g.fillEllipse (b.getRight() - 12.0f, b.getY() + 6.0f, 6.0f, 6.0f); }
}

juce::String JingFangEditor::Readout::shownText() const
{
    return (proc.tempoFromHost() ? "HOST " : "") + juce::String (juce::roundToInt (proc.tempoBpm()));
}

void JingFangEditor::Readout::paint (juce::Graphics& g)
{
    const auto b = getLocalBounds().toFloat().reduced (0.5f);
    const bool host = proc.tempoFromHost();
    g.setColour (kLed.withAlpha (0.85f));
    drawTracked (g, host ? "HOST BPM" : "BPM", { b.getX(), b.getY() + 3.0f, b.getWidth(), 13.0f }, heros (9.6f, true), 0.22f, juce::Justification::centred);
    if (host)
    {   // a small lock: the DAW sets the tempo (RU-8 rule 1)
        const float cx = b.getCentreX() + 31.0f, cy = b.getY() + 9.0f;
        g.drawRoundedRectangle (cx - 3.0f, cy - 1.0f, 6.0f, 5.0f, 1.0f, 1.0f);
        juce::Path arc; arc.addCentredArc (cx, cy - 1.0f, 2.0f, 2.2f, 0.0f, -juce::MathConstants<float>::halfPi, juce::MathConstants<float>::halfPi, true);
        g.strokePath (arc, juce::PathStrokeType (1.0f));
    }
    g.setColour (kKeyText);
    g.setFont (heros (18.0f, true));
    g.drawFittedText (juce::String (juce::roundToInt (proc.tempoBpm())), juce::Rectangle<int> (4, 18, getWidth() - 8, getHeight() - 21), juce::Justification::centred, 1, 0.75f);
}

void JingFangEditor::Readout::mouseDown (const juce::MouseEvent&) { dragFrom = proc.userTempo(); }

void JingFangEditor::Readout::mouseDrag (const juce::MouseEvent& e)
{
    if (proc.tempoFromHost()) return;
    proc.setUserBpm (juce::jlimit (40.0f, 240.0f, std::round (dragFrom - (float) e.getDistanceFromDragStartY() / 3.0f)));
    repaint();
}

void JingFangEditor::Readout::mouseDoubleClick (const juce::MouseEvent&)
{
    if (proc.tempoFromHost()) return;
    proc.setUserBpm (120.0f); repaint();
}

void JingFangEditor::Readout::mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails& w)
{
    if (proc.tempoFromHost()) return;
    proc.setUserBpm (juce::jlimit (40.0f, 240.0f, proc.userTempo() + (w.deltaY > 0 ? 1.0f : -1.0f)));
    repaint();
}

void JingFangEditor::Readout::mouseUp (const juce::MouseEvent&) {}

static constexpr int kDelete = 100000, kUnhide = 100001;         // the list's two items that are no preset
void JingFangEditor::PresetFace::mouseUp (const juce::MouseEvent& e)
{
    if (! getLocalBounds().contains (e.getPosition())) return;
    const int cur = proc.currentPresetIndex();
    juce::Component::SafePointer<PresetFace> safe (this);
    list().showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this), [safe, cur] (int r)
    {
        if (safe == nullptr || r <= 0) return;
        if (r == kUnhide) { safe->proc.showHiddenPresets(); safe->repaint(); return; }
        if (r != kDelete) { safe->proc.loadPresetIndex (r - 1); return; }
        if (auto* ed = safe->findParentComponentOfClass<JingFangEditor>()) ed->askDelete (cur);
    });
}

juce::PopupMenu JingFangEditor::PresetFace::list()
{
    juce::PopupMenu menu;
    const auto& all = proc.presets();
    // category -> family -> preset; a category with one family lists its presets directly
    for (const auto& cat : proc.categories())
    {
        juce::StringArray fams;
        for (const auto& fam : proc.families()) if (JingFangProcessor::categoryOf (fam) == cat) fams.add (fam);
        auto items = [&] (juce::PopupMenu& sub, const juce::String& fam)
        {
            for (size_t i = 0; i < all.size(); ++i)
                if (all[i].group == fam) sub.addItem ((int) i + 1, all[i].name + (all[i].factory ? "" : "  (yours)"), true, (int) i == proc.currentPresetIndex());
        };
        const bool here = JingFangProcessor::categoryOf (proc.currentGroup()) == cat;
        if (fams.size() == 1 && cat == "Init") { items (menu, fams[0]); continue; }
        juce::PopupMenu catMenu;
        if (fams.size() == 1) items (catMenu, fams[0]);
        else
            for (const auto& fam : fams)
            {
                juce::PopupMenu sub;
                items (sub, fam);
                catMenu.addSubMenu (fam, sub, true, nullptr, fam == proc.currentFamily());
            }
        menu.addSubMenu (cat, catMenu, true, nullptr, here);
    }
    // owner 18 Oct: every preset can be deleted, factory ones included, and they do not come back
    const int cur = proc.currentPresetIndex();
    menu.addSeparator();
    if (cur >= 0) menu.addItem (kDelete, "Delete \"" + all[(size_t) cur].name + "\"...");
    if (! JingFangProcessor::hiddenPresetNames().isEmpty()) menu.addItem (kUnhide, "Show hidden factory presets");
    menu.setLookAndFeel (&look.get());
    return menu;
}

JingFangEditor::SaveTarget JingFangEditor::saveTarget() const
{
    // the door that is open decides where a preset goes (owner 18 Oct: "drum'dan başka bir kaydetme seçeneği olmamalı, yanlış
    // kaydetme yolu kapatılmalı"): DRUM -> Drum Machine, SEQ -> Sequence / Arp (yours), otherwise any family
    juce::String fixedFamily;
    if (drumDoor && drumDoor->isOpenOrOpening()) fixedFamily = "Drum Machine";
    else if (seqDoor && seqDoor->isOpenOrOpening())
        fixedFamily = proc.exactValue (svl::SEQ_ON) < 0.5f && proc.exactValue (svl::ARP_ON) > 0.5f ? "Arp - Mine" : "Sequence - Mine";
    const auto curFamily = proc.shownFamily();
    const bool sameKind = fixedFamily.isEmpty() || curFamily == fixedFamily
                          || (fixedFamily.startsWith ("Sequence") && curFamily.startsWith ("Sequence"))
                          || (fixedFamily.startsWith ("Arp") && curFamily.startsWith ("Arp"));
    // the suggested name never repeats a factory preset's in that family (the demo player found "Boom Bap" saved next to the
    // factory "Boom Bap": two presets the list cannot tell apart); saving over your own preset of that name stays allowed
    auto unique = [this] (const juce::String& family, const juce::String& name)
    {
        auto factoryHas = [&] (const juce::String& n) { for (auto& e : proc.presets()) if (e.factory && (e.family == family || e.group == family) && e.name == n) return true; return false; };
        auto anyHas = [&] (const juce::String& n) { for (auto& e : proc.presets()) if ((e.family == family || e.group == family) && e.name == n) return true; return false; };
        if (! factoryHas (name)) return name;
        for (int i = 2;; ++i) if (! anyHas (name + " " + juce::String (i))) return name + " " + juce::String (i);
    };
    if (fixedFamily.isEmpty()) return { curFamily, unique (curFamily, proc.currentName()), false };
    const juce::String defaultName = sameKind && proc.currentName() != "Mix" ? proc.currentName()
                                   : (fixedFamily == "Drum Machine" ? juce::String ("My Beat") : fixedFamily.startsWith ("Arp") ? juce::String ("My Arp") : juce::String ("My Sequence"));
    return { fixedFamily, unique (fixedFamily, defaultName), true };
}

std::unique_ptr<juce::AlertWindow> JingFangEditor::window (const juce::String& title, const juce::String& message)
{
    auto w = std::make_unique<juce::AlertWindow> (title, message, juce::MessageBoxIconType::NoIcon, this);
    w->setLookAndFeel (&frontLook.get());                   // before the fields: they take their font when they are made
    return w;
}

std::unique_ptr<juce::AlertWindow> JingFangEditor::saveDialog (const juce::String& typedFamily, const juce::String& typedName)
{
    const auto target = saveTarget();
    auto w = window (target.fixed ? "Save to " + target.family : juce::String ("Save preset"), "Your own presets are kept in " + JingFangProcessor::userPresetFolder().getFullPathName());
    w->addTextEditor ("name", typedName.isNotEmpty() ? typedName : target.name, "Name");
    if (! target.fixed) w->addTextEditor ("family", typedFamily.isNotEmpty() ? typedFamily : target.family, "Family");
    w->addButton ("Save", 1, juce::KeyPress (juce::KeyPress::returnKey));
    w->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
    return w;
}

std::unique_ptr<juce::AlertWindow> JingFangEditor::replaceDialog (const juce::String& family, const juce::String& name)
{
    auto w = window ("Replace \"" + name + "\"?", "You already have a preset with this name in " + family + ". Replacing it cannot be undone.");
    w->addButton ("Replace", 1, juce::KeyPress (juce::KeyPress::returnKey));
    w->addButton ("Back", 0, juce::KeyPress (juce::KeyPress::escapeKey));
    return w;
}

std::unique_ptr<juce::AlertWindow> JingFangEditor::deleteDialog (const juce::String& name, bool factory)
{
    auto w = window ("Delete \"" + name + "\"?", factory ? juce::String ("This factory preset is hidden and will not appear again (\"Show hidden factory presets\" brings it back).")
                                                          : juce::String ("Your preset file goes to the bin."));
    w->addButton ("Delete", 1, juce::KeyPress (juce::KeyPress::returnKey));
    w->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
    return w;
}

void JingFangEditor::askDelete (int index)
{
    if (index < 0 || index >= (int) proc.presets().size()) return;
    const auto& pe = proc.presets()[(size_t) index];
    saveWindow = deleteDialog (pe.name, pe.factory);
    juce::Component::SafePointer<JingFangEditor> safe (this);
    saveWindow->enterModalState (true, juce::ModalCallbackFunction::create ([safe, index] (int r)
    {
        if (safe == nullptr || safe->saveWindow == nullptr) return;
        safe->saveWindow.reset();
        if (r == 1) { safe->proc.deletePreset (index); safe->presetFace.repaint(); }
    }), false);
}

void JingFangEditor::savePreset (const juce::String& typedFamily, const juce::String& typedName)
{
    const auto target = saveTarget();
    const juce::String fixedFamily = target.fixed ? target.family : juce::String();
    saveWindow = saveDialog (typedFamily, typedName);
    juce::Component::SafePointer<JingFangEditor> safe (this);
    saveWindow->enterModalState (true, juce::ModalCallbackFunction::create ([safe, fixedFamily] (int r)
    {
        if (safe == nullptr || safe->saveWindow == nullptr) return;
        const auto family = fixedFamily.isNotEmpty() ? fixedFamily : safe->saveWindow->getTextEditorContents ("family"), name = safe->saveWindow->getTextEditorContents ("name");
        safe->saveWindow.reset();
        if (r == 1) safe->saveOrAsk (family, name);
    }), false);
}

void JingFangEditor::saveOrAsk (const juce::String& family, const juce::String& name)
{
    if (! JingFangProcessor::userPresetFile (family, name).existsAsFile()) { proc.saveUserPreset (family, name); presetFace.repaint(); return; }
    saveWindow = replaceDialog (family, name);
    juce::Component::SafePointer<JingFangEditor> safe (this);
    saveWindow->enterModalState (true, juce::ModalCallbackFunction::create ([safe, family, name] (int r)
    {
        if (safe == nullptr || safe->saveWindow == nullptr) return;
        safe->saveWindow.reset();
        if (r == 1) { safe->proc.saveUserPreset (family, name); safe->presetFace.repaint(); }
        else safe->savePreset (family, name);                  // back to the name, as it was typed
    }), false);
}

//==============================================================================
void JingFangEditor::followGate()
{
    proc.updateRights();                                       // a sign-in that just finished opens the panel at once
    const bool locked = ! proc.unlocked();
    if (signInScreen->isVisible() != locked)
    {
        if (locked)
        {
            if (help.isOpen()) help.close();
            keyboard.releaseAllComputerKeys();
            proc.uiAllNotesOff();
        }
        signInScreen->setVisible (locked);
        if (locked) signInScreen->toFront (false);
    }
    if (locked) signInScreen->tick();
}

bool JingFangEditor::keyPressed (const juce::KeyPress& k)
{
    if (signInShown()) return false;                           // locked: the computer keys play nothing, the host / app keeps them
    if (help.isOpen() && k == juce::KeyPress::escapeKey) { help.close(); helpBtn.repaint(); return true; }
    if (k == juce::KeyPress::escapeKey && labDoor && labDoor->learnOpen()) return true;    // LEARN open: Esc does not leave the page
    if (k == juce::KeyPress::escapeKey && anyDoorOpen()) { openDoor (0); return true; }   // Esc: back to the panel
    if (k == juce::KeyPress::escapeKey) { stopEverything(); return true; }                 // Esc on the panel: stop all that plays
    if (k.getKeyCode() == juce::KeyPress::tabKey) return true;   // Tab would move the focus off the editor (to Options)
    if (k.getModifiers().isCommandDown() && juce::CharacterFunctions::toUpperCase ((juce::juce_wchar) k.getKeyCode()) == 'K')
    { showCameraPanel (! camPanel->isVisible()); return true; }  // Cmd / Ctrl + K: the camera controls
    return keyboard.keyPressed (k);
}

void JingFangEditor::stopEverything()
{
    // a sequence or a beat running on its own clock goes back to waiting for a key, and every note stops (owner 18 Oct: "bir
    // saattir aynı nota çalıp duruyor": a free-running sequence with no visible way to stop it)
    for (auto id : { "seq.mode", "drums.mode" })
        if (auto* p = proc.apvts.getParameter (id)) setParamGesture (p, 0.0f);   // hold
    if (auto* p = proc.apvts.getParameter ("arp.latch")) setParamGesture (p, 0.0f);
    keyboard.releaseAllComputerKeys();
    proc.uiAllNotesOff();
    bendStrip.setKeys (false, false);
}

bool JingFangEditor::anyDoorOpen() const
{
    return bay.isOpenOrOpening() || (seqDoor && seqDoor->isOpenOrOpening()) || (drumDoor && drumDoor->isOpenOrOpening())
        || (labDoor && labDoor->isOpenOrOpening()) || (fxDoor && fxDoor->isOpenOrOpening()) || (scoreRoom && scoreRoom->isOpenOrOpening());
}

bool JingFangEditor::keyStateChanged (bool down) { return signInShown() ? false : keyboard.keyStateChanged (down); }

void JingFangEditor::modifierKeysChanged (const juce::ModifierKeys& m)
{
    if (signInShown()) return;
    bendStrip.setKeys (m.isShiftDown(), m.isCtrlDown(), m.isAltDown());
}

void JingFangEditor::timerCallback()
{
    if (proc.recorder.isRecording())
    {
        captureFrame();
        if (camPanel == nullptr || ! camPanel->isVisible()) repaint (10, 10, 96, 22);
    }
    // the probe (JF_PROBE=1 in the environment, development only): once a second the editor writes its own picture and the
    // sequencer / drum state to /tmp/jf_probe, so the real app can be checked without a screen capture (CLAUDE.md screen rule)
    static const bool probe = juce::SystemStats::getEnvironmentVariable ("JF_PROBE", {}) == "1";
    if (probe)
    {   // the UI thread's own rhythm: the gap between two ticks of this 30 Hz timer (a long gap = a visible stall)
        const double nowT = juce::Time::getMillisecondCounterHiRes();
        if (probeLastTick > 0)
        {
            const double gap = nowT - probeLastTick;
            probeGapMax = juce::jmax (probeGapMax, gap); probeGapSum += gap; ++probeGaps;
            if (gap > 50.0) ++probeStalls;
        }
        probeLastTick = nowT;
    }
    if (probe && ++probeTick % 30 == 0)
    {
        const auto dir = juce::File ("/tmp/jf_probe");
        dir.createDirectory();
        // the picture only on request (touch /tmp/jf_probe/snap): encoding a PNG here stalled the UI for a moment every second
        if (dir.getChildFile ("snap").existsAsFile())
        {
            dir.getChildFile ("snap").deleteFile();
            juce::PNGImageFormat png;
            const auto img = createComponentSnapshot (getLocalBounds(), true, 1.0f);
            const auto f = dir.getChildFile ("editor.png");
            f.deleteFile();
            if (auto os = std::unique_ptr<juce::FileOutputStream> (f.createOutputStream())) png.writeImageToStream (img, *os);
        }
        const auto& eng = proc.engineForTest();
        float scope[JingFangProcessor::kScopeLen]; proc.copyScope (scope);
        float outPeak = 0; for (float v : scope) outPeak = juce::jmax (outPeak, std::abs (v));   // the last 2048 output samples
        juce::String j;
        j << "{\"t\": " << (juce::int64) juce::Time::currentTimeMillis()
          << ", \"seq_on\": " << proc.exactValue (svl::SEQ_ON) << ", \"seq_mode\": " << proc.exactValue (svl::SEQ_MODE)
          << ", \"arp_on\": " << proc.exactValue (svl::ARP_ON) << ", \"daw_seq\": " << proc.exactValue (svl::SEQ_SOURCE)
          << ", \"seq_running\": " << (int) eng.noteGen().isRunning() << ", \"seq_step\": " << eng.noteGen().currentStep()
          << ", \"drums_on\": " << proc.exactValue (svl::DRUMS_ON) << ", \"drums_mode\": " << proc.exactValue (svl::DRUMS_MODE)
          << ", \"daw_drums\": " << proc.exactValue (svl::DRUMS_SOURCE)
          << ", \"drums_running\": " << (int) (eng.drumMachine() != nullptr && eng.drumMachine()->isRunning()) << ", \"drum_step\": " << eng.drumStep()
          << ", \"level\": " << proc.live().level << ", \"voices\": " << proc.live().voices << ", \"out_peak\": " << outPeak
          << ", \"light_on_ms\": " << (keyboard.delayStats.on ? keyboard.delayStats.onSum / keyboard.delayStats.on : -1.0) << ", \"light_on_max\": " << keyboard.delayStats.onMax
          << ", \"light_off_ms\": " << (keyboard.delayStats.off ? keyboard.delayStats.offSum / keyboard.delayStats.off : -1.0) << ", \"light_off_max\": " << keyboard.delayStats.offMax
          << ", \"lights\": " << keyboard.delayStats.on << ", \"kb_paint_ms\": " << (keyboard.delayStats.paints ? keyboard.delayStats.paintSum / keyboard.delayStats.paints : -1.0)
          << ", \"kb_paint_max\": " << keyboard.delayStats.paintMax
          << ", \"tick_gap_avg\": " << (probeGaps ? probeGapSum / probeGaps : -1.0) << ", \"tick_gap_max\": " << probeGapMax
          << ", \"ticks\": " << probeGaps << ", \"stalls_over_50ms\": " << probeStalls
          << ", \"in_host\": " << (int) proc.inHost() << ", \"bpm\": " << proc.tempoBpm() << ", \"preset\": " << juce::JSON::toString (proc.currentFamily() + " / " + proc.currentName())
          << ", \"seq_door\": " << (int) (seqDoor && seqDoor->isOpenOrOpening()) << ", \"drum_door\": " << (int) (drumDoor && drumDoor->isOpenOrOpening()) << ", \"score_door\": " << (int) (scoreRoom && scoreRoom->isOpenOrOpening()) << ", \"rec\": " << (int) proc.scoreArmed() << "}";
        dir.getChildFile ("state.json").replaceWithText (j);
    }
    followGate();
    if (signInShown()) return;                                 // locked: the panel underneath waits (nothing to draw or follow)
    // the computer keys play the keyboard: the editor keeps the keyboard focus (owner 18 Oct: the keys went dead after picking
    // a preset, and "in some situations completely"). Panel parts never want the focus; whenever it sits on one of them, on
    // the Standalone's own window or its Options button, or nowhere, it comes back here. A popup menu or a dialog (their own
    // windows, incl. the audio settings) keeps it while it is open.
    {
        static std::function<void (juce::Component&)> noFocus = [] (juce::Component& c)
        { c.setWantsKeyboardFocus (false); for (auto* ch : c.getChildren()) noFocus (*ch); };
        if (++focusTick % 15 == 0) for (auto* ch : getChildren()) noFocus (*ch);   // twice a second: doors and menus add children
        auto* f = juce::Component::getCurrentlyFocusedComponent();
        auto* top = getTopLevelComponent();
        const bool ours = f == nullptr || f == this || isParentOf (f) || f == top || (top != nullptr && top->isParentOf (f));
        const bool modal = juce::Component::getCurrentlyModalComponent() != nullptr;   // open popup menus are modal components
        if (proc.isStandalone() && ours && ! modal && f != this && isShowing() && getPeer() != nullptr && getPeer()->isFocused() && saveWindow == nullptr)
            grabKeyboardFocus();
        // a key released while a menu had the keys (the menu swallows the key-up): release it now
        keyboard.keyStateChanged (false);
    }
    // while LEARN is open the page keys only name their pages: dimmed, a click does nothing (openDoor refuses too)
    {
        const bool learnOpen = labDoor && labDoor->learnOpen();
        for (auto* k : { &patchBtn, &seqBtn, &drumBtn, &scoreBtn, &labBtn, &closeBtn, &fxBtn })
            if (k->isEnabled() == learnOpen)
            {
                k->setEnabled (! learnOpen);
                k->setAlpha (learnOpen ? 0.35f : 1.0f);
            }
    }
    // the CLOSE key sits on the open door's bottom edge (owner 18 Oct: no way back from PATCH / SEQ / DRUM to the panel)
    {
        juce::Component* door = bay.isOpenOrOpening() && bay.isVisible() ? static_cast<juce::Component*> (&bay)
                              : seqDoor && seqDoor->isOpenOrOpening() && seqDoor->isVisible() ? static_cast<juce::Component*> (seqDoor.get())
                              : drumDoor && drumDoor->isOpenOrOpening() && drumDoor->isVisible() ? static_cast<juce::Component*> (drumDoor.get())
                              : labDoor && labDoor->isOpenOrOpening() && labDoor->isVisible() ? static_cast<juce::Component*> (labDoor.get())
                              : fxDoor && fxDoor->isOpenOrOpening() && fxDoor->isVisible() ? static_cast<juce::Component*> (fxDoor.get())
                              : scoreRoom && scoreRoom->isOpenOrOpening() && scoreRoom->isVisible() ? static_cast<juce::Component*> (scoreRoom.get()) : nullptr;
        if (door != nullptr)
        {
            const auto b = door->getBounds();
            const auto r = juce::Rectangle<int> (110, 26).withCentre ({ b.getCentreX(), b.getBottom() - 1 });
            if (closeBtn.getBounds() != r) closeBtn.setBounds (r);
            if (! closeBtn.isVisible()) { closeBtn.setVisible (true); closeBtn.toFront (false); }
        }
        else if (closeBtn.isVisible()) closeBtn.setVisible (false);
    }
    // the camera: FOLLOW frames the open door, else the module last touched; the glide moves the panel's transform
    if (camera.mode() == Camera::Mode::follow)
    {
        const auto door = openDoorRect();
        camera.follow ((door.isEmpty() ? lastTouched : door).toFloat());
    }
    if (! touchHeld && camera.tick()) { applyCamera(); camBtn.repaint(); }   // a held control holds the camera too
    setFastDraw (camera.gliding() && ! touchHeld);
    if (camPanel->isVisible()) camPanel->tick();
    followPointer();
    for (auto& k : knobs) k->tick();
    for (auto* sc : scopes) sc->tick();
    keyboard.tick();
    bendStrip.tick();
    const bool wasOpen = bay.isVisible();
    bay.tick();
    if (seqDoor) { const bool was = seqDoor->isVisible(); seqDoor->tick(); if (was != seqDoor->isVisible()) seqBtn.repaint(); }
    if (labDoor) { const bool was = labDoor->isVisible(); labDoor->tick(); if (was != labDoor->isVisible()) labBtn.repaint(); }
    if (drumDoor) { const bool was = drumDoor->isVisible(); drumDoor->tick(); if (was != drumDoor->isVisible()) drumBtn.repaint(); }
    if (fxDoor) { const bool was = fxDoor->isVisible(); fxDoor->tick(); if (was != fxDoor->isVisible()) fxBtn.repaint(); }
    if (scoreRoom) { const bool was = scoreRoom->isVisible(); scoreRoom->tick(); if (was != scoreRoom->isVisible()) scoreBtn.repaint(); }
    if (const bool rec = proc.scoreArmed(); rec != recWasOn) { recWasOn = rec; scoreBtn.lit = rec ? juce::Colour (0xffE0241A) : kLed; scoreBtn.repaint(); }
    {
        const bool seqNow = proc.live().seqStep >= 0, drumNow = proc.drumStep() >= 0;
        if (seqNow != seqWasRunning) { seqWasRunning = seqNow; seqBtn.repaint(); }
        if (drumNow != drumWasRunning) { drumWasRunning = drumNow; drumBtn.repaint(); }
    }
    if (wasOpen != bay.isVisible()) patchBtn.repaint();
    juce::String sl;
    for (int i = 0; i < JingFangProcessor::kNumSections; ++i) sl << proc.sectionSlot (i) << ",";
    if (sl != lastSlots) { lastSlots = sl; for (auto& c : slotCells) c->repaint(); }
    const juce::String face = proc.currentFamily() + "|" + proc.currentName() + "|" + (proc.isModified() ? "*" : "");
    if (face != lastFace) { lastFace = face; presetFace.repaint(); }
    const juce::String readouts = bpmFace.shownText();
    if (readouts != lastReadouts) { lastReadouts = readouts; bpmFace.repaint(); }
    {
        const int on = (oscOn (0) ? 1 : 0) | (oscOn (1) ? 2 : 0) | (oscOn (2) ? 4 : 0);
        if (on != lastOscOn)
        {
            for (int o = 0; o < 3; ++o)
                if (lastOscOn < 0 || ((on ^ lastOscOn) >> o & 1) != 0)
                    for (auto& s : sections) if (s.title == "OSC " + juce::String (o + 1)) panel.repaint (s.r);
            lastOscOn = on;
        }
    }
    juce::String t;
    t << proc.exactValue (svl::TUNE_EDO) << proc.exactValue (svl::ROW_UP) << proc.exactValue (svl::ROW_DOWN) << proc.exactValue (svl::TUNE_MODE)
      << keyboard.computerOctave();
    if (t != lastTuning)
    {
        lastTuning = t;
        const auto& tl = panelLayout()["tuning_lcd"];
        panel.repaint (juce::roundToInt ((double) tl[0]) - 2, juce::roundToInt ((double) tl[1]) - 2, juce::roundToInt ((double) tl[2]) + 4, juce::roundToInt ((double) tl[3]) + 4);
        normalBtn.repaint(); microBtn.repaint();
    }
}
