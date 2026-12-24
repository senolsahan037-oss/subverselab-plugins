#pragma once

#include <JuceHeader.h>
#include "PluginProcessor.h"
#include "PanelParts.h"
#include "Theme.h"
#include "SvlMarkLink.h"
#if SVL_LICENSING
#include "../../subverselab-plugin-common/Licensing/LicenseOverlay.h"
#endif

/*  The face of KASET 2 (owner, Dec 2026): four cassettes side by side, each with its own
    head and lamp, one set of keys under them. The plate, keys, lamps and heads are one 3D scene (docs/panel_v7/decks_v11.py) rendered in layers; tools/build_panel_atlas.py turns the layers into
    Assets/panel_base.jpg, Assets/panel_parts.png and PanelParts.h. What moves is drawn here: pointers, screen, reels.
    All positions are panel units, 1100 x 640. */

/** The two pictures of the panel, shared by every open editor. */
struct PanelArt
{
    juce::Image base, atlas, mark, hub;
    PanelArt();
    void draw (juce::Graphics&, const int (&at)[2], const parts::Part&, juce::Point<int> origin) const;   // origin: the component's own place on the panel
};

class KasetLookAndFeel : public juce::LookAndFeel_V4
{
public:
    KasetLookAndFeel();
    void drawRotarySlider (juce::Graphics&, int x, int y, int w, int h, float pos, float startAngle, float endAngle, juce::Slider&) override;

private:
    juce::SharedResourcePointer<Theme::Faces> faces;   // the embedded panel typefaces
};

/** A knob whose pointer glides to any value the product sets; a move by hand is followed at once. */
class GlideKnob : public juce::Slider
{
public:
    void tick (bool visible);        // 30 Hz
    float drawn() const { return shown; }
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;

private:
    float target() { return (float) valueToProportionOfLength (getValue()); }
    float shown = -1.0f;
    bool returning = false, byHand = false;
};

/** A key cut from the render, with its lamp: up or down, dark or lit. */
class PanelKey : public juce::Button
{
public:
    PanelKey (const juce::String& name, const parts::Part& p, bool hasLamp) : juce::Button (name), part (p), lamp (hasLamp) { setBounds (p.x, p.y, p.w, p.h); }
    void paintButton (juce::Graphics&, bool over, bool down) override;

private:
    const parts::Part& part;
    bool lamp;
    juce::SharedResourcePointer<PanelArt> art;
};

/** The screen: the measured response of the tape in use, and the tape selector under it. */
class ResponseScreen : public juce::Component
{
public:
    explicit ResponseScreen (KasetProcessor& p) : proc (p) {}
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    int tabAt (juce::Point<int>) const;   // 0..2, -1 = none
    void sync();

private:
    KasetProcessor& proc;
    int seen = -1;
};

/** Four keys, one per copy. A click sets that many copies; a click on the last lit one takes it off again (down to the MASTER). */
class CopyKeys : public juce::Component
{
public:
    explicit CopyKeys (KasetProcessor& p) : proc (p) {}
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void sync();

private:
    KasetProcessor& proc;
    int seen = -1;
    juce::SharedResourcePointer<PanelArt> art;
};

/** One key of the row under the cassettes. PLAY stays down while the tape runs, REW and F.FWD while they wind, STOP, TANGLE, FLIP, HALF and CRINKLE only while held. */
class DeckKeyButton : public juce::Component
{
public:
    DeckKeyButton (KasetProcessor& p, KasetProcessor::DeckKey k);
    ~DeckKeyButton() override { release(); }
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override { release(); }
    void sync();            // UI clock: follow the deck
    bool isDown() const;

private:
    void release();
    KasetProcessor& proc;
    KasetProcessor::DeckKey key;
    bool held = false, shown = false;
    juce::SharedResourcePointer<PanelArt> art;
};

/** One cassette with its head and lamp. It runs with the tape while COPIES has it playing; else it stands and its head rests off the tape. */
class CassetteWell : public juce::Component
{
public:
    CassetteWell (KasetProcessor& p, int number);
    void paint (juce::Graphics&) override;
    void advance (float seconds);
    bool plays() const;          // COPIES has this cassette in use
    bool headOnTape() const;     // it plays: not stopped, not winding
    float reelAngle() const { return angle; }

private:
    KasetProcessor& proc;
    int index;
    float angle = 0.0f;
    double tapeSeconds = 0.0;    // where this cassette stands: frozen while it does not play
    int seen = -1;
    juce::SharedResourcePointer<PanelArt> art;
};

/** The "?" notes, opened in place over the panel. A click anywhere closes them. */
class HelpNotes : public juce::Component
{
public:
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override { setVisible (false); }
};

class KasetEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit KasetEditor (KasetProcessor&);
    ~KasetEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;
    bool keyPressed (const juce::KeyPress&) override;   // Cmd+Z / Cmd+Shift+Z, Esc closes the notes
    void mouseDown (const juce::MouseEvent&) override;  // takes the keyboard focus (knobs too, via addMouseListener)
    static juce::Rectangle<float> markArea();            // the SubverseLab icon, bottom right (panel units)

    /** For the snapshot tool: run the UI clock so meters and reels settle. */
    void settleForSnapshot() { for (int i = 0; i < 30; ++i) timerCallback(); }
    /** For the tests. */
    CassetteWell& cassette (int i) { return *cassettes[(size_t) i]; }
    DeckKeyButton& deckKey (KasetProcessor::DeckKey k) { return *deckKeys[(size_t) k]; }
    GlideKnob& knobFor (int i) { return knobs[(size_t) i]->slider; }
    CopyKeys& copyKeys() { return copies; }
    ResponseScreen& responseScreen() { return screen; }
    void showHelp (bool on) { help.setVisible (on); }
    juce::String hoverAt (juce::Point<int>);             // the line the bottom left corner shows for this point
    void forceHoverForSnapshot (juce::Point<int> p) { hoverLine = hoverAt (p); }
    /** For the snapshot tool: draw the bottom-centre notice line (crash or update) whatever the state is. */
    void forceNoticeForSnapshot (svl::connect::Connect::Line l, juce::String v = {}) { noticeLine.forceForSnapshot (l, std::move (v)); }

private:
    void timerCallback() override;

    struct Knob
    {
        juce::String id, name, what;
        GlideKnob slider;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attachment;
    };

    KasetProcessor& proc;
    KasetLookAndFeel lnf;
    juce::SharedResourcePointer<PanelArt> art;
    ResponseScreen screen;
    CopyKeys copies;
    std::unique_ptr<CassetteWell> cassettes[4];
    std::unique_ptr<DeckKeyButton> deckKeys[8];   // in the order of DeckKey: REW, PLAY, F.FWD, STOP, TANGLE, FLIP, HALF, CRINKLE
    PanelKey tapeKey { "TAPE", parts::tapeKey, true }, bypassKey { "BYPASS", parts::bypassKey, true }, autoKey { "AUTO GAIN", parts::autoKey, true };
    PanelKey trackKey { "TRACK", parts::trackKey, false };   // low-latency head; the window beside it reads the latency in samples
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> autoAttachment, trackAttachment;
    std::vector<std::unique_ptr<Knob>> knobs;
    juce::Component helpButton;
    HelpNotes help;
    juce::String hoverLine;

    // UI signature 3 (owner 14 Nov 2026): the SubverseLab icon, bottom right, opens this product's manual.
    svl::MarkLink markLink { "https://subverselab.com/plugins/kaset/manual" };
    // SvlConnect (owner 16 Dec 2026): crash report / update notice, one line bottom centre, only when there is something to say.
    svl::connect::NoticeLine noticeLine;
    double lastTick = 0.0;
    int lastPlay = -1, lastLatency = -1;   // -1: not synced yet, so the first tick always applies the state

#if SVL_LICENSING
    juce::TextButton licenseButton { "LICENSE" };
    svl::LicenseOverlay licenseOverlay;
#endif

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (KasetEditor)
};
