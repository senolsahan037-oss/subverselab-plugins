#pragma once

#include <JuceHeader.h>
#include "PluginProcessor.h"
#include "Theme.h"
#include "SvlMarkLink.h"

class TabanLookAndFeel : public juce::LookAndFeel_V4
{
public:
    /** Half heights of the draggable marks: a slider's travel then runs exactly between the mark's centre positions. */
    static constexpr int kStopR = 5, kArrowR = 8;

    void drawRotarySlider (juce::Graphics&, int x, int y, int w, int h, float pos,
                           float startAngle, float endAngle, juce::Slider&) override;
    /** The linear controls are the RIDE's gold end stops (LIFT, CUT) and LEVEL's gold TARGET arrow. */
    void drawLinearSlider (juce::Graphics&, int x, int y, int w, int h, float pos,
                           float minPos, float maxPos, const juce::Slider::SliderStyle, juce::Slider&) override;
    int getSliderThumbRadius (juce::Slider&) override;
};

/** UI signature 1: a value the product sets (type-in, undo, a 1.x session opening) is drawn gliding to it;
    the parameter has it at once. A held control, or a move by hand, never glides. */
class GlideSlider : public juce::Slider
{
public:
    enum class Kind { knob, stopUp, stopDown, arrow };
    Kind kind = Kind::knob;
    /** stopDown runs 0 at the top to its maximum at the bottom (CUT hangs below the 0 dB line). */
    double valueToProportionOfLength (double v) override
    { const double p = juce::Slider::valueToProportionOfLength (v); return kind == Kind::stopDown ? 1.0 - p : p; }
    double proportionOfLengthToValue (double p) override
    { return juce::Slider::proportionOfLengthToValue (kind == Kind::stopDown ? 1.0 - p : p); }
    /** A stop or the arrow takes the pointer only on itself, so the track and the moving fader stay free. */
    bool hitTest (int x, int y) override;
    /** One 30 Hz step: 30 % of the remaining distance, at least one grid step. True while it moves. */
    bool tick();
    double shownValue() const { return shown; }
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent& e) override       { juce::Slider::mouseDown (e); snap(); }
    void mouseDrag (const juce::MouseEvent& e) override       { juce::Slider::mouseDrag (e); snap(); }
    void mouseUp (const juce::MouseEvent& e) override         { juce::Slider::mouseUp (e); snap(); }
    void mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w) override { juce::Slider::mouseWheelMove (e, w); snap(); }
    void snap() { shown = getValue(); primed = true; repaint(); }

private:
    double shown = 0.0;
    bool primed = false;
};

/** Draws over the controls and takes no clicks (the RIDE's moving fader cap). */
class PaintLayer : public juce::Component
{
public:
    PaintLayer() { setInterceptsMouseClicks (false, false); }
    std::function<void (juce::Graphics&)> draw;
    void paint (juce::Graphics& g) override { if (draw) draw (g); }
};

class BatToggle : public juce::Button
{
public:
    BatToggle() : juce::Button ({}) { setClickingTogglesState (true); }
    void paintButton (juce::Graphics&, bool over, bool down) override;
};

/** The "?" key: a small engraved disc. */
class HelpKey : public juce::Button
{
public:
    HelpKey() : juce::Button ("help") {}
    void paintButton (juce::Graphics&, bool over, bool down) override;
};

/** UI signature 4: help in place, drawn over the panel; any click or Escape closes it. */
class HelpOverlay : public juce::Component
{
public:
    struct Note { juce::Rectangle<float> box; juce::Point<float> anchor; juce::String text; };
    std::vector<Note> notes;
    std::function<void()> onClose;
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override { if (onClose) onClose(); }
};

class TabanAudioProcessorEditor : public juce::AudioProcessorEditor,
                                  private juce::Timer
{
public:
    static constexpr int kW = 760, kH = 500;

    explicit TabanAudioProcessorEditor (TabanAudioProcessor&);
    ~TabanAudioProcessorEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;
    bool keyPressed (const juce::KeyPress&) override;

    /** Steps the meters and glides by dt seconds (the timer calls it; so does ui_snapshot). */
    void advance (float dt);

    // For ui_snapshot / ui_check.
    void showHelp (bool on);
    bool helpShown() const { return helpOverlay.isVisible(); }
    /** The hover summary for a control by name (target, lift, cut, speed, output, in, gain, help, mark), or the one
        under the pointer when name is empty. Empty when nothing is hovered. */
    juce::String hoverText (const juce::String& name = {}) const;
    /** Pretends the pointer rests on that control (empty: none), so a snapshot can show the hover line. */
    void forceHover (const juce::String& name) { forcedHover = name; repaint(); }
    /** Draws the SvlConnect line (crash or update) whatever the state is, for the snapshot. */
    void forceNotice (svl::connect::Connect::Line l, const juce::String& version = {}) { notice.forceForSnapshot (l, version); }
    GlideSlider* sliderFor (const juce::String& id);

private:
    void timerCallback() override;
    /** y of a ride gain (+24 .. -24 dB) on the RIDE track, and of a level (0 .. -40 dBFS) on the LEVEL meters. */
    static float rideY (float db);
    static float levelY (float db);
    void paintRideCap (juce::Graphics&);
    juce::String hoverName() const;

    struct Control
    {
        juce::String id;
        GlideSlider slider;
        juce::Label typeIn;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attach;
        juce::Rectangle<float> box;
    };
    void setUpControl (Control&, const juce::String& id, GlideSlider::Kind);
    void placeStopLabels();
    juce::String valueText (const Control&) const;

    TabanAudioProcessor& proc;
    TabanLookAndFeel lookAndFeel;

    Control target, lift, cut, speed, output;
    PaintLayer rideLayer;
    BatToggle inToggle;
    HelpKey helpKey;
    HelpOverlay helpOverlay;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> inAttach;

    // Meter ballistics (dB): instant rise, falling at kFallDbPerS. The gain read-out is smoothed lightly.
    float shownIn = -200.0f, shownOut = -200.0f, shownGain = 0.0f, rideMove = 0.0f;
    bool shownHold = false;
    juce::String forcedHover;

    juce::Image plate, mark;
    // UI signature 3 (owner 14 Nov 2026): the SubverseLab icon, bottom right, opens this product's manual.
    svl::MarkLink markLink { "https://subverselab.com/plugins/taban/manual" };
    juce::Rectangle<float> markArea() const;   // where the icon is drawn (editor units)
    // SvlConnect (owner 16 Dec 2026): the crash report / update line, bottom centre, hidden while there is nothing to say.
    svl::connect::NoticeLine notice;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (TabanAudioProcessorEditor)
};
