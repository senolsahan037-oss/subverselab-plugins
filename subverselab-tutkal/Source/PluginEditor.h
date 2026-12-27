#pragma once

#include <JuceHeader.h>
#include "PluginProcessor.h"
#include "Theme.h"
#include "Scheme.h"
#include "SvlMarkLink.h"

/*  TUTKAL 1.1.0: one face, no rear plate. The hardware (plate, knobs, keys, switches, frames) is one picture in the family's 3D
    drawing (Assets/Panel, tools/panel_assets.py); what moves or speaks is drawn here: silkscreen, pointers, the needle with its
    falling petal, the screen with the last seconds. Drawn at 1120 x 440 units and scaled as one piece, 800 - 2400 wide.
    The eight knobs stay where they are; in PUMP four of them take another job. What does nothing in a voicing stands dim.
*/

class TutkalLookAndFeel : public juce::LookAndFeel_V4
{
public:
    TutkalLookAndFeel();

private:
    juce::SharedResourcePointer<Theme::Faces> faces;   // the embedded typefaces stay loaded while an editor is open
};

/** A knob whose body is in the picture; only its pointer turns. It is seen travelling to a value the product sets; a double-click,
    Option-click or Cmd-click returns it to the default (one undo step); Shift-drag is five times finer. */
class Knob : public juce::Slider
{
public:
    Knob (TutkalAudioProcessor&, int slot, int layout, const char* paramId, const char* name, const char* what, float centreX);
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override { resetToDefault(); }
    void resetToDefault();
    void glide();                       // 30 times a second
    void settle();
    float angleOf (double proportion) const;
    juce::String valueText() const;

    const int slot, layout;             // layout -1: in every voicing
    const juce::String id, name, what;
    const float cx;
    const bool stepped;

private:
    TutkalAudioProcessor& proc;
    double shown = 0.0;
    bool swallow = false;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attachment;
};

/** The value under a knob. A double-click opens a text field: Enter sets it (one undo step), Esc or a click elsewhere leaves it. */
class ValueBox : public juce::Component
{
public:
    ValueBox (TutkalAudioProcessor& p, Knob& k) : proc (p), knob (k) { setMouseCursor (juce::MouseCursor::IBeamCursor); }
    void paint (juce::Graphics&) override;
    void resized() override { if (field != nullptr) field->setBounds (getLocalBounds()); }
    void mouseDoubleClick (const juce::MouseEvent&) override { beginEdit(); }
    void beginEdit();
    void endEdit (bool commit);
    bool commitText (const juce::String&);
    bool isEditing() const { return field != nullptr && field->isVisible(); }
    Knob& owner() { return knob; }

private:
    TutkalAudioProcessor& proc;
    Knob& knob;
    std::unique_ptr<juce::TextEditor> field;
    bool closing = false;
};

/** A click area over something the picture shows; the panel draws its state. */
class Spot : public juce::Button
{
public:
    Spot (const juce::String& n, const juce::String& w) : juce::Button (n), what (w) { setMouseCursor (juce::MouseCursor::PointingHandCursor); }
    void paintButton (juce::Graphics&, bool, bool) override {}
    juce::String what;
};

/** A picture drawn once at the size of this screen and copied from then on. */
struct Layer
{
    void draw (juce::Graphics&, juce::Rectangle<float> where);
    juce::Image source, fitted;
};

/** The dial, built like the instrument it shows: card deep in the frame, hands over it, shield and glass in front (tools/meter_assets.py).
    Black hand: gain reduction 0 .. 20 dB, most of the room below 10, 300 ms. Brass hand: what stays down between the hits.
    The peak is held by a tulip petal that floats down when it lets go (owner's pick). */
class GrDial : public juce::Component
{
public:
    explicit GrDial (TutkalAudioProcessor&);
    void tick();
    void paint (juce::Graphics&) override;
    float needleDb() const { return needle; }
    float peakDb() const { return peak; }
    void setSnapshotClock (double ms) { snapshotClockMs = ms; }

private:
    void movePetal (float gr, double now);
    Layer card, front;
    TutkalAudioProcessor& proc;
    float needle = 0.0f, held = 0.0f, drawnHeld = -1.0f, peak = 0.0f, drawnNeedle = -1.0f, drawnPeak = -1.0f, fallFrom = 0.0f;
    double snapshotClockMs = -1.0, holdUntilMs = 0.0, fallStartMs = 0.0, settleStartMs = 0.0, lastNowMs = -1.0;
    int state = 0;                      // 0 hold, 1 fall, 2 settle
    struct Pose { float sway = 0, bob = 0, rock = 0, alpha = 1, width = 1, nudge = 1; } pose;
};

/** The small tube. A knob moves: the part of the circuit it belongs to slides in, drawn live, with its value (Scheme.h).
    At rest: the summary of the lit voicing (Scheme::paintRest), and the gain reduction in lit segments. */
class History : public juce::Component
{
public:
    History (TutkalAudioProcessor&, Scheme&);
    void tick();
    void paint (juce::Graphics&) override;

private:
    void paintPart (juce::Graphics&, juce::Rectangle<float>);
    TutkalAudioProcessor& proc;
    Scheme& scheme;
    uint32_t seen = 0xffffffffu;
    Layer front;
    float digits = 0.0f;
    juce::String lastKey;
};

/** The whole circuit in a large tube over the upper half; the knobs stay free under it. A click on it, or Escape, closes it. */
class CircuitTube : public juce::Component
{
public:
    explicit CircuitTube (Scheme&);
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override { setVisible (false); }
    void visibilityChanged() override { if (onChange) onChange(); }
    std::function<void()> onChange;

private:
    Scheme& scheme;
    Layer front;
};

/** The panel in its own 1120 x 440 units. */
class Panel : public juce::Component
{
public:
    explicit Panel (TutkalAudioProcessor&);
    void paint (juce::Graphics&) override;
    void paintOverChildren (juce::Graphics&) override;
    void resized() override;
    void tick();
    void settle();
    void hover (juce::Component*);
    void setHelp (bool shouldShow) { help = shouldShow; repaint(); }
    bool helpOpen() const { return help; }

    Knob* findKnob (const juce::String& id) const;      // the one on the face now
    ValueBox* findBox (const juce::String& id) const;
    Spot& voicingKey (int i) { return *keys[(size_t) i]; }
    Spot& switchAt (int i) { return *switches[(size_t) i]; }
    Spot& helpKey() { return helpSpot; }
    GrDial& dialView() { return dial; }
    Scheme& schemeView() { return scheme; }
    Spot& screenKey() { return screenSpot; }
    void showCircuit (bool shouldShow) { circuit.setVisible (shouldShow); }
    void circuitChanged();                      // what lies under the large tube is not drawn while it is open
    bool circuitOpen() const { return circuit.isVisible(); }
    svl::connect::NoticeLine& noticeLine() { return notice; }
    static juce::Rectangle<float> markArea();
    static constexpr int kW = 1120, kH = 440;

private:
    int voicing() const;                                // 0 GLUE, 1 LA, 2 PUMP, 3 CORE
    int layoutNow() const { const int v = voicing(); return v == 1 || v == 2 ? v : 0; }
    juce::String switchParam (int i) const;
    bool switchWorks (int i) const;
    bool keyLive() const;
    void showLayout();
    void paintScale (juce::Graphics&, const Knob&) const;
    float param (const juce::String& id) const { return proc.apvts.getRawParameterValue (id)->load(); }

    TutkalAudioProcessor& proc;
    Scheme scheme;
    GrDial dial;
    History history;
    CircuitTube circuit;
    std::vector<std::unique_ptr<Knob>> knobs;
    std::vector<std::unique_ptr<ValueBox>> boxes;
    std::vector<std::unique_ptr<Spot>> keys, switches;
    Spot helpSpot { "HELP", "Shows what each part of the panel does." }, screenSpot { "SCREEN", "Draws the part you turn. Click for the whole circuit." };
    juce::Image off, on, scaledOff, scaledOn, mark;
    float scaledFor = 0.0f;
    // UI signature 3 (owner 14 Nov 2026): the SubverseLab icon, bottom right, opens this product's manual.
    svl::MarkLink markLink { "https://subverselab.com/plugins/tutkal/manual" };
    svl::connect::NoticeLine notice;                    // SvlConnect: one line, only when there is something to say
    juce::Component* hovered = nullptr;
    bool help = false;
    int layout = -1;
    juce::String lastLook, lastValues;
};

class TutkalEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit TutkalEditor (TutkalAudioProcessor&);
    ~TutkalEditor() override;
    void paint (juce::Graphics& g) override { g.fillAll (Theme::panelDeep); }
    void resized() override;
    bool keyPressed (const juce::KeyPress&) override;   // Cmd+Z / Cmd+Shift+Z, Escape closes the help
    void mouseDown (const juce::MouseEvent&) override;  // takes the keyboard focus (knobs too, via addMouseListener)
    void mouseEnter (const juce::MouseEvent& e) override { panel.hover (e.eventComponent); }
    void mouseExit (const juce::MouseEvent&) override    { panel.hover (nullptr); }

    void tickForSnapshot() { timerCallback(); }
    Panel& face() { return panel; }

private:
    void timerCallback() override { panel.tick(); }
    TutkalAudioProcessor& proc;
    TutkalLookAndFeel lnf;
    Panel panel;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (TutkalEditor)
};
