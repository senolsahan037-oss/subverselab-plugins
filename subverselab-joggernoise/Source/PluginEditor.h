#pragma once

#include <JuceHeader.h>
#include "PluginProcessor.h"
#include "Theme.h"
#include "CrtScreen.h"
#include "Moulding.h"
#include "TubeShow.h"

/** A knurled rubber knob in its well (Moulding.h draws it as a lit solid), body-yellow value arc round it; name and value
    underneath. The big one (DRIVE) has a yellow cap. Vertical drag; the editor keeps it in step with its parameter and makes it glide. */
class RubberKnob : public juce::Slider
{
public:
    RubberKnob (const juce::String& name, float radius, bool bipolar) : label (name), r (radius), centred (bipolar)
    {
        setSliderStyle (juce::Slider::RotaryVerticalDrag);
        setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
        setRotaryParameters (juce::degreesToRadians (-135.0f), juce::degreesToRadians (135.0f), true);
        setMouseDragSensitivity (r > 24 ? 300 : 240);
        setVelocityBasedMode (false);
    }
    void paint (juce::Graphics&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override { if (onDoubleClick) onDoubleClick(); }

    std::function<void()> onDoubleClick;
    std::function<juce::String (double)> valueText;
    juce::String label;
    bool animating = false;
    double animTarget = 0.0;
    float radius() const { return r; }
    bool main() const { return r > 24; }
    bool capped() const { return r > 40; }

private:
    float r;
    bool centred;
    juce::Image cap;
    float capAngle = 1.0e6f, capScale = 0.0f;
};

class JoggerEditor : public juce::AudioProcessorEditor,
                     private juce::Timer
{
public:
    static constexpr int kW = 1000, kH = 560;

    explicit JoggerEditor (JoggerProcessor&);
    ~JoggerEditor() override = default;

    void paint (juce::Graphics&) override;
    void paintOverChildren (juce::Graphics&) override;
    void resized() override;
    bool keyPressed (const juce::KeyPress&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;

    /** One 30 Hz step of everything the timer does; ui_snapshot calls it too. */
    void advance (float dt);
    void setHelpOpen (bool open) { helpOpen = open; cover(); }
    bool isListOpen() const { return listOpen; }
    void settleForSnapshot() { syncControls (false); advance (0.0f); }
    void setHoverForSnapshot (const juce::String& id) { hover = id; }
    void forceNoticeForSnapshot (svl::connect::Connect::Line l, const juce::String& version) { notice.forceForSnapshot (l, version); }
    double drawnValue (const juce::String& id) const;
    void doubleClick (const juce::String& id);
    juce::String hoverText (const juce::String& id) const;
    /** ui_snapshot --check: click as a user would. */
    void clickAt (juce::Point<float> p);
    juce::Point<float> wordCentre (const juce::String& id) const;
    static const juce::StringArray& knobIds();
    static float stationX (int preset);                    // where a preset sits on the dial
    float needleX() const { return needle; }
    float snowNow() const { return snow; }
    float goneNow() const { return gone; }
    double dirtToCleanDb() const { return dirtToClean; }
    void energies (double& i, double& d, double& c) const { i = lastEi; d = lastEd; c = lastEc; }
    const TubeShow& programme() const { return show; }
    juce::String shownPreset() const { return presetName; }
    const CrtScreen& crt() const { return screen; }
    int tubeWidth() const { return screen.picture().getWidth(); }
    /** A machine too slow for the tube at the display's own sharpness gets a coarser one: judged by the quickest of 90 frames (3 s), so a busy moment does not count. */
    void easeTube()
    {
        quickest = std::min (quickest, tubeMs);
        if (++judged < 90) return;
        if (quickest > slowMs && tubeCap > 1.0f) { tubeCap = tubeCap > 1.5f ? 1.5f : 1.0f; screen.setScale (std::min (tubeCap, std::max (2.0f, panelScale))); }
        quickest = 1.0e9; judged = 0;
    }
    double tubeMs = 0.0, quickest = 1.0e9, slowMs = 12.0; int judged = 0; float tubeCap = 3.0f;

private:
    void timerCallback() override { advance (1.0f / 30.0f); easeTube(); }

    struct Bound { RubberKnob* knob; juce::RangedAudioParameter* param; bool held = false; };
    void bind (RubberKnob&, const char* id);
    void syncControls (bool glide);

    struct Word { juce::String text, id; juce::Rectangle<float> box; };
    std::vector<Word> words() const;
    juce::String hitId (juce::Point<float> p) const;

    juce::Image buildPanel (float scale);
    void paintTrack (juce::Graphics&);
    void paintHelp (juce::Graphics&);
    void paintList (juce::Graphics&);
    void cover();

    JoggerProcessor& proc;
    RubberKnob drive { "DRIVE", 64.0f, false }, bias { "BIAS", 22.0f, false },
               trace { "TRACE", 40.0f, false }, tone { "TONE", 18.0f, false }, pinch { "PINCH", 18.0f, false }, crackle { "CRACKLE", 18.0f, false },
               grit { "GRIT", 32.0f, false }, freq { "FREQ", 18.0f, false },
               crush { "CRUSH", 32.0f, false }, down { "DOWN", 18.0f, false }, bits { "BITS", 18.0f, false }, jitter { "JITTER", 18.0f, false },
               jog { "JOG", 32.0f, false }, shape { "SHAPE", 18.0f, false }, swing { "SWING", 18.0f, false },
               mix { "MIX", 32.0f, false }, out { "OUT", 18.0f, true };
    std::vector<Bound> bound;

    JoggerProcessor::Display disp;
    std::vector<float> kept;            // the clean part of the output, for the snow
    double dirtToClean = -120.0;        // dB, the damage: what did not arrive whole against what did
    double lastEi = 0, lastEd = 0, lastEc = 0;
    float gone = 0.0f;                  // how much of the picture the snow has eaten (0 .. 1)
    long lastStep = LONG_MIN; float thrown = 0.0f;   // JOG's step, and how far the picture was thrown at the last one
    double slowI = 0, slowD = 0, slowC = 0, slowDamage = -120.0;   // the energies over the last second or so, for 'gone'
    bool helpOpen = false, listOpen = false, inOn = true;
    juce::String hover;
    juce::Image mark, panel;
    float panelScale = 0.0f;
    int tick = 0, shown = -1, station = -1;
    juce::String presetName;
    float needle = -1.0f, snow = 0.0f;
    TubeShow show;
    std::vector<float> heard;
    CrtScreen::Print print;
    CrtScreen screen;
    std::vector<float> feed;
    svl::connect::NoticeLine notice;    // the crash report / update line, bottom centre (CONNECT.md)

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (JoggerEditor)
};
