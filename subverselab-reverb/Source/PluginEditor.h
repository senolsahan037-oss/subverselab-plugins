#pragma once

#include <JuceHeader.h>
#include "PluginProcessor.h"
#include "Theme.h"
#include "SvlMarkLink.h"
#if SVL_LICENSING
#include "../../subverselab-plugin-common/Licensing/LicenseOverlay.h"
#endif

/*  The face of a reverb unit as it would have left the factory in 1979:
    brand new, not worn. The hardware (dark green anodized plate, machined
    aluminium knobs, push buttons, screen frames, bat-handle switches) is one
    picture drawn in 3D (Assets/Panel, tools/panel_assets.py). What moves or
    speaks is drawn here: silkscreen, pointers, the phosphor CRT with the
    measured decay, the VFD, the needle.
*/

class KubbeLookAndFeel : public juce::LookAndFeel_V4
{
public:
    KubbeLookAndFeel();

private:
    juce::SharedResourcePointer<Theme::Faces> faces;   // the embedded panel typefaces
};

/** A knob whose body is in the picture; only its pointer turns. It is seen travelling to a value the product sets
    (UI signature 1), and a double-click returns it to the default (2). */
class Knob : public juce::Slider
{
public:
    Knob (KubbeProcessor&, const char* paramId, const char* name, const char* what, float centreX);
    void paint (juce::Graphics&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void glide();                       // 30 times a second
    void settle();
    double shownPosition() const { return shown; }
    float angleOf (double proportion) const;

    const juce::String id, name, what;
    const float cx;
    const bool stepped;
    bool glideHidden = false;           // tests: no window, but the glide is wanted

private:
    KubbeProcessor& proc;
    double shown = 0.0;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attachment;
};

/** A click area over something the picture shows; the editor draws its lit state. */
class Spot : public juce::Button
{
public:
    Spot (const juce::String& n, const juce::String& w) : juce::Button (n), what (w) { setMouseCursor (juce::MouseCursor::PointingHandCursor); }
    void paintButton (juce::Graphics&, bool, bool) override {}
    const juce::String what;
};

/** Phosphor CRT: the energy decay of the current settings, measured on an impulse, away from the message thread. */
class CrtDisplay : public juce::Component
{
public:
    explicit CrtDisplay (KubbeProcessor& p) : proc (p) {}
    void paint (juce::Graphics&) override;
    void refresh (bool wait = false);     // true when it matters that the curve is there on return (opening, tests)
    float measuredT60() const { return shown.t60; }
    static constexpr float binSeconds = 0.02f;

private:
    struct Curve { std::vector<float> envDb, edcDb; float t60 = 0.0f; };
    static Curve measure (int place, svrb::Controls, bool second);

    KubbeProcessor& proc;
    Curve shown, ready;
    bool fresh = false;
    juce::CriticalSection lock;           // ready, fresh
    std::atomic<bool> busy { false };
    juce::String lastKey;
    juce::ThreadPool pool { 1 };          // last member: goes first, and takes a running measurement with it
};

/** Four 7-segment VFD digits and a line of text under them. */
class VfdReadout : public juce::Component
{
public:
    void show (const juce::String& digits, const juce::String& caption);
    void paint (juce::Graphics&) override;

private:
    juce::String digits, caption;
};

/** Needle meter for how far the tail is ducked, 0 to -24 dB. */
class DuckMeter : public juce::Component
{
public:
    void setDb (float db);
    void paint (juce::Graphics&) override;

private:
    float needleDb = 0.0f;
};

class KubbeEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit KubbeEditor (KubbeProcessor&);
    ~KubbeEditor() override;

    void paint (juce::Graphics&) override;
    void paintOverChildren (juce::Graphics&) override;
    void resized() override;
    bool keyPressed (const juce::KeyPress&) override;   // Cmd+Z / Cmd+Shift+Z, Escape closes the help
    void mouseDown (const juce::MouseEvent&) override;  // takes the keyboard focus (knobs too, via addMouseListener)
    void mouseEnter (const juce::MouseEvent& e) override { hover (e.eventComponent); }
    void mouseExit (const juce::MouseEvent&) override    { hover (nullptr); }
    static juce::Rectangle<float> markArea();            // the SubverseLab icon, bottom right (panel units)

    // For the snapshot tool.
    void settle();
    void setHelp (bool on) { help = on; repaint(); }
    void hover (juce::Component*);
    void tickForTest() { timerCallback(); }
    Knob* knob (const juce::String& id) const { for (auto& k : knobs) if (k->id == id) return k.get(); return nullptr; }
    const std::vector<std::unique_ptr<Knob>>& allKnobs() const { return knobs; }
    juce::Button* spot (const juce::String& id, int i = 0) { return id == "place" ? places[(size_t) i].get() : id == "freeze" ? &freeze : id == "help" ? &helpSpot : &echoSync; }
    juce::String valueText (const Knob&) const;

private:
    void timerCallback() override;
    void paintScale (juce::Graphics&, const Knob&) const;
    std::pair<juce::String, juce::String> readout (const Knob&) const;
    float param (const char* id) const { return proc.apvts.getRawParameterValue (id)->load(); }

    KubbeProcessor& proc;
    KubbeLookAndFeel lnf;
    CrtDisplay crt;
    VfdReadout vfd;
    DuckMeter meter;
    std::vector<std::unique_ptr<Knob>> knobs;
    std::vector<std::unique_ptr<Spot>> places;
    Spot freeze { "FREEZE", "Holds the sound that is ringing now, for as long as it is on." };
    Spot echoSync { "ECHO SYNC", "The far slopes of the Valley answer on the beat. Works in VALLEY only." };
    Spot helpSpot { "HELP", "Shows what each part of the panel does." };

    juce::Image panel, panelOn, scaledOff, scaledOn, mark;
    float scaledFor = 0.0f;
    // UI signature 3 (owner 14 Nov 2026): the SubverseLab icon, bottom right, opens this product's manual.
    svl::MarkLink markLink { "https://subverselab.com/plugins/kubbe/manual" };
    svl::connect::NoticeLine notice;   // SvlConnect: crash / update line, bottom centre, only when there is something to say
    juce::Component* hovered = nullptr;
    bool help = false;
    int touched = -1;
    double touchedAt = 0.0;
    std::vector<float> lastValues;
    juce::String lastLook, lastValuesText;

#if SVL_LICENSING
    juce::TextButton licenseButton { "LICENSE" };
    svl::LicenseOverlay licenseOverlay;
#endif

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (KubbeEditor)
};
