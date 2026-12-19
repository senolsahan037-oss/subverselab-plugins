#pragma once
#include <JuceHeader.h>
#include "PanelKit.h"
#include "PluginProcessor.h"
#include "SvlMarkLink.h"

namespace sensei_panel
{
constexpr int kW = 1240, kH = 760;
/** STYLE fader snap (proto2 snapPos): a position within 0.12 of a stop is that stop, else three decimals. `maxPos` = styles of the genre - 1. */
double snapPos (double x, double maxPos);
/** The STYLE part of the VFD line: one style, or "TRAP 60 . DRILL 40" (two neighbours with different bar grids do not blend: the nearer one shows). */
juce::String posLabel (int genre, double pos);
/** The genre's style fader labels, their stops (x of the first stop, pitch) as the prototype's faderDom. */
struct FaderGeometry { float xl = 0, xr = 0, pitch = 0; juce::StringArray names; };
FaderGeometry faderGeometry (int genre);
}

class SenseiEditor : public juce::AudioProcessorEditor, private juce::Timer, public panel::Hub
{
public:
    explicit SenseiEditor (SenseiProcessor&);
    ~SenseiEditor() override;
    void paint (juce::Graphics&) override;
    void resized() override;
    bool keyPressed (const juce::KeyPress&) override;
    void mouseDown (const juce::MouseEvent&) override;

    static constexpr int kW = sensei_panel::kW, kH = sensei_panel::kH;
    static constexpr const char* kManualUrl = "https://subverselab.com/plugins/sensei/manual";

    // ---- the panel's services (used by its parts and by the checks) ----
    SenseiProcessor& processor() { return proc; }
    void hover (const juce::String& t) override;
    const juce::String& hoverLine() const { return hoverText; }
    void showGenreGrid (bool on);
    void showKitBrowser (bool on);
    void showHelp (bool on);
    bool genreGridOpen() const;
    bool kitBrowserOpen() const;
    bool helpOpen() const { return helpOn; }
    void play (bool on);
    bool showsPlayKey() const { return playKey != nullptr; }

    // ---- checks ----
    void tickForTest();                                    // one 30 Hz tick of every glide and refresh
    juce::Component* find (const juce::String& name);       // a control by name ("key:generate", "knob:density", "lamps", "fader", ...)
    std::vector<panel::Ctl*> controls();                    // every visible control of the panel (leaves)
    std::vector<juce::Rectangle<int>> helpBoxes() const;    // the popovers as placed (editor coordinates)
    bool hasNoticeLine() const { return true; }
    svl::connect::NoticeLine& noticeLine() { return notice; }
    juce::StringArray faderNames() const;                  // the STYLE fader's labels now
    double faderShown() const;                             // where its cap is drawn (0..n-1)
    bool testLampClick (int row, int idx, bool shift);     // the click a lamp does on mouse up
    bool testLampVelocity (int row, int idx, int v);       // a vertical drag on a hit
    int lampVelocity (int row, int idx) const;             // the velocity the lamp shows (0 = off)
    juce::String lampHover (int row, int idx) const;       // the hover line of a lamp
    int pageCount() const;
    juce::String soundBoxHover (int row) const;
    void clickSoundBox (int row, int dir);
    bool lampAnimationActive() const;                      // the landing animation after GENERATE / MUTATE is running
    double lampAnimationSpanMs() const;                    // its length from the roll to the last lamp settled
    void settleLampAnimation();
    juce::File tileDragFile (int kind);                    // 0 = DRAG TO DAW, 1 = AUDIO, 2 = STEMS: the file a drag would offer now (empty while rendering)
    juce::String tileSubText (int kind) const;             // the line under the tile's name
    juce::String tileHoverText (int kind) const;
    void tileRender (int kind);                            // what the pointer entering the tile does: start the render
    void clickNoteArrow (int voice, int dir, bool shift);  // the CUSTOM editor's arrow

private:
    void timerCallback() override;
    void refreshAll (bool full);
    void buildPanel();
    SenseiProcessor& proc;
    juce::String hoverText;
    bool helpOn = false;
    juce::Image mark;
    juce::Rectangle<float> markArea;
    svl::MarkLink markLink { kManualUrl };
    svl::connect::NoticeLine notice;   // crash report / update line, in the bottom strip
    int tickCount = 0;

    struct Parts;                      // every part of the panel (built in PluginEditor.cpp)
    std::unique_ptr<Parts> parts;
    panel::KeyBtn* playKey = nullptr;
    friend struct PanelAccess;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SenseiEditor)
};
