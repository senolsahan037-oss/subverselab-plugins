// ALEV 2.0.0 panel: a section of a large-format analog console, brand new (owner, 5 Dec 2026: "yeşil arka plan gitsin, tam
// konsol görünümü"; concept A, docs/v2_concept/strips.png). Five strips on charcoal brushed aluminium:
//   INPUT  : the name, INPUT, the two crossovers, LINK (FREE / LINK / GANG)
//   LOW, MID, HIGH : VU (band level into its saturator), TYPE (CONSOLE / CLASSIC), DRIVE, SOLO, BYPASS, BLEND, LEVEL fader
//   MASTER : the ember (the heat of the three bands), MIX, DYN, OUTPUT, GLUE (2026-12-20), AUTO GAIN
// A rail along the foot: hover summary bottom left, "?" help, the SubverseLab icon bottom right (opens the manual).
// The photographic parts (knob, VU housing, buttons, fader cap, ember glass) are cut from the approved concept by
// tools/concept_v2/cut_parts.py; everything else is drawn here. See SPEC_V2.md.
#pragma once

#include <JuceHeader.h>
#include "PluginProcessor.h"
#include "SvlMarkLink.h"

class KorEditor final : public juce::AudioProcessorEditor,
                        private juce::Timer
{
public:
    static constexpr int kW = 1200, kH = 760;
    static constexpr float kRailH = 46.0f;                       // the foot rail
    static constexpr float kStripH = (float) kH - kRailH;
    static constexpr float kInW = 250.0f, kBandW = 220.0f, kMasterW = 290.0f;
    static float bandX (int b) noexcept { return kInW + kBandW * (float) b; }
    static float bandCx (int b) noexcept { return bandX (b) + kBandW * 0.5f; }
    static constexpr float kMasterX = kInW + 3.0f * kBandW;      // 910
    static constexpr float kMasterCx = kMasterX + kMasterW * 0.5f;

    enum class Kind { bigKnob, smallKnob, fader, toggle, choice };

    struct Control
    {
        juce::String id;                 // parameter id, or "link:<n>" / "type:<band>:<n>" for a choice segment
        juce::String paramId;
        Kind kind;
        juce::Rectangle<float> hit;      // logical px
        juce::Point<float> centre;
        float size = 0;                  // knob diameter, fader travel, button size
        int band = -1;                   // 0..2 for band controls
        int choiceIndex = -1;            // for choice segments
        juce::RangedAudioParameter* param = nullptr;
        double drawn = 0.0;              // normalised 0..1 as drawn (glides)
        bool held = false;
        // Knob only: the turned body times the still room light, kept until the angle or the pixel size changes.
        juce::Image lit;
        double litDrawn = -1.0;
    };

    explicit KorEditor (KorAudioProcessor&);
    ~KorEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    bool keyPressed (const juce::KeyPress&) override;
    void visibilityChanged() override { updateTimer(); }
    void parentHierarchyChanged() override { updateTimer(); }

    /** The 30 Hz tick: meters, ember, knob glide. Public so tests/ui_snapshot.cpp can drive it deterministically. */
    void timerCallback() override;

    // ---- for tests/ui_snapshot.cpp ----
    const std::vector<Control>& controls() const noexcept { return ctrls; }
    int controlIndexAt (juce::Point<float> p) const noexcept;
    const Control* find (const juce::String& id) const noexcept;
    juce::String hoverText (const juce::String& id) const;
    void setHoverForSnapshot (const juce::String& id) { hover = id; repaint(); }
    void setHelpOpen (bool open) { helpOpen = open; repaint(); }
    bool isHelpOpen() const noexcept { return helpOpen; }
    juce::Rectangle<float> helpButton() const noexcept { return { 1104.0f, kStripH + 11.0f, 24.0f, 24.0f }; }
    /** Puts every drawn control on its parameter value (no glide). */
    void settle();
    double drawnValue (const juce::String& id) const { if (auto* c = find (id)) return c->drawn; return -1.0; }
    /** Tests: let the knobs glide although the editor is not on screen (a hidden editor normally jumps). */
    void setGlideWhenHidden (bool b) { glideWhenHidden = b; }
    /** Snapshot tool: draw the SvlConnect line (crash or update) whatever its state. */
    void forceNoticeForSnapshot (svl::connect::Connect::Line l, const juce::String& v = {}) { notice.forceForSnapshot (l, v); }

    /** LINK mode (owner, 8 Oct): the next band in frequency takes 70 % of the move, the one after it 49 %. */
    static float linkShare (int turned, int band) noexcept { return std::pow (kFollow, (float) std::abs (band - turned)); }
    static constexpr float kFollow = 0.7f;

private:
    void updateTimer();
    void buildControls();
    void addControl (const juce::String& id, const juce::String& paramId, Kind k, juce::Point<float> c, float size, int band = -1, int choice = -1);
    void rebuildStatic (float scale);
    void paintStrip (juce::Graphics&, juce::Rectangle<float> r, const juce::Image& face);
    void paintKnobScale (juce::Graphics&, const Control&, bool numbers);
    void paintVuFace (juce::Graphics&, int band);
    void paintKnob (juce::Graphics&, const Control&);
    void paintFader (juce::Graphics&, const Control&);
    void paintToggle (juce::Graphics&, const Control&);
    void paintChoice (juce::Graphics&, const Control&);
    void paintNeedles (juce::Graphics&);
    void paintEmber (juce::Graphics&);
    void paintRail (juce::Graphics&);
    void paintHelp (juce::Graphics&);
    void paintName (juce::Graphics&, juce::Rectangle<float> box, juce::Colour) const;
    void caption (juce::Graphics&, const juce::String&, float cx, float y, float em, juce::Colour, float tracking = 1.6f) const;
    juce::String valueText (const Control&) const;

    double paramNorm (const Control& c) const { return c.param != nullptr ? (double) c.param->getValue() : 0.0; }
    void setNorm (Control& c, double v);
    void beginGesture (int index);
    void endGesture();
    int linkMode() const noexcept;

    KorAudioProcessor& proc;
    std::vector<Control> ctrls;

    float cacheScale = 0.0f;
    juce::Image staticLayer;
    // The knob is two layers (tools/knob_light/split_knob.py): the body turns, the light (amber right and below,
    // silver top left) stays where the room puts it. Owner 2026-12-20: the reflection must not turn with the knob.
    juce::Image imgKnobBody, imgKnobLight, knobLightScaled;
    juce::Image renderKnob (int px, float angle);
    juce::Image imgVu, imgBtnLit, imgBtnOff, imgFader, imgEmber, imgRound, imgScrew, imgFace, imgFaceWide, mark;
    svl::MarkLink markLink { "https://subverselab.com/plugins/alev/manual" };
    svl::connect::NoticeLine notice;   // SvlConnect: crash report / update line, bottom centre of the foot rail

    // Live state.
    float vu[3] { -60.0f, -60.0f, -60.0f };      // needle position in VU (0 VU = -18 dBFS into the stage)
    float glow[3] {}, emberHeat = 0.0f, flicker = 1.0f;
    double clock = 0.0;
    int active = -1;                              // index of the control being dragged
    std::vector<int> moving;                      // drive knobs following a LINK / GANG drag
    std::vector<float> moveShare;
    std::vector<double> dragValue;                // unquantised positions of the moving controls
    float lastY = 0.0f;
    juce::String hover;
    bool helpOpen = false, glideWhenHidden = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (KorEditor)
};
