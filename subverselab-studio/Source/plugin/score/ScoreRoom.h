// The SCORE room (owner 8 Dec 2026: "score portresi ne ile ilgiliyse onu gösterir"; on JING FANG's panel since 2.0): the staff of
// whatever the player works with: LIVE playing, the SEQ pattern, or what GENERATE wrote last. A door like PATCH, SEQ, DRUM, LAB and FX
// (same place, same motion, drawn with the rooms' helpers of Analog.h): notes in cream and comma signs in gold on a dark page.
//
// Owner 20 Dec 2026 ("score panelinin çalınan herşeyi üst üste kaydettiğini görüyorum her tıklamayı her oynatmayı"): LIVE writes only
// while REC is on. Every REC starts a new take, with OVERDUB it plays on top of the one that is there; a pattern that plays by itself
// (PLAY) is never written (ScoreTap.h).
//
// Export: MusicXML (a raised or lowered note carries its 53-comma accidental, <alter> in decimal semitones) and a MIDI clip, by a click
// (saved, never overwriting) or by dragging the key into a notation program or the DAW.
#pragma once
#include "../Ui.h"
#include "ScoreFeed.h"
#include "ScoreSheet.h"

namespace svlscore::ui
{
class ScoreRoom : public juce::Component
{
public:
    using Kind = feed::Kind;
    ScoreRoom (JingFangProcessor&, juce::Rectangle<int> area);

    // ---- the door
    void setOpen (bool o) { target = o ? 1.0f : 0.0f; }
    bool isOpenOrOpening() const noexcept { return target > 0.5f; }
    float openAmount() const noexcept { return amount; }
    void snapOpen (bool o) { target = amount = o ? 1.0f : 0.0f; layoutDoor(); }
    void tick();                                                // 30 Hz, open or closed: FOLLOW has to know what was touched last
    void paint (juce::Graphics&) override;

    // ---- the page
    void show (Kind);                                           // and stay there: FOLLOW goes off
    Kind shown() const noexcept { return shownKind; }
    bool following() const noexcept { return follow; }
    /** what a source holds now (written out if it changed); null: no notes */
    const Piece* piece (Kind k) { build (k, true); return slots[(size_t) k].piece.get(); }
    const Piece* piece() { return piece (shownKind); }

    /** MusicXML / MIDI of the shown source: a temporary file for a drag, or saved to Music/JING FANG/Score. Returns the file or {} */
    juce::File exportFile (bool midi, bool temporary);
    static juce::File& exportFolderOverrideForTests();
    /** what a drag does with the file (empty: hands it to the system's drag and drop) */
    std::function<bool (const juce::StringArray&)> handOver;

    // ---- tests
    jfui::PanelKey* key (const juce::String& word) const;       // LIVE SEQ GENERATE FOLLOW REC OVERDUB CLEAR MUSICXML MIDI
    void press (const juce::String& word) { if (auto* k = key (word); k != nullptr && k->onClick) k->onClick(); }
    juce::String status() const { return fileText; }            // under the EXPORT keys
    juce::String stripText() const;                             // right of the SOURCE keys
    juce::Component& pageView() noexcept { return page; }
    float scroll() const noexcept { return scrollY; }
    float maxScroll() const { return sheet ? juce::jmax (0.0f, sheet->height() - (float) page.getHeight()) : 0.0f; }
    void scrollTo (float y);
    float sheetHeight() const { return sheet ? sheet->height() : 0.0f; }
    Sheet::Stats sheetStats() const { return sheet ? sheet->stats() : Sheet::Stats(); }
    double lastBuildMs() const noexcept { return buildMs; }
    std::vector<std::pair<juce::String, juce::Rectangle<float>>> modulesForTest() const { return { { "SOURCE", source }, { "SCORE", score }, { "ACCIDENTALS", legend }, { "EXPORT", out } }; }

private:
    /** the staff itself: scrolls with the wheel or by its handle */
    struct Page : juce::Component, juce::SettableTooltipClient
    {
        explicit Page (ScoreRoom& r) : room (r) {}
        void paint (juce::Graphics&) override;
        void mouseDown (const juce::MouseEvent&) override;
        void mouseDrag (const juce::MouseEvent&) override;
        void mouseUp (const juce::MouseEvent&) override { held = false; repaint(); }
        void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails& w) override { room.scrollTo (room.scrollY - w.deltaY * 90.0f); }
        juce::Rectangle<float> thumb() const;                   // the handle; empty: everything fits
        ScoreRoom& room;
        bool held = false;
        float from = 0;
    };
    struct Slot { std::unique_ptr<Piece> piece; juce::String name; bool dirty = true; };

    void layoutDoor();
    void watch();                                               // what changed since the last tick, and what the player touched
    void turnTo (Kind);                                         // FOLLOW or a key: the page shows this source
    void build (Kind, bool now = false);
    void setFollow (bool);
    void record();
    void say (const juce::String& line);                        // a passing line in the SOURCE strip
    bool writing() const { return shownKind == Kind::live && proc.scoreArmed(); }
    juce::String emptyText() const;
    juce::String title (Kind) const;
    static juce::String sourceName (Kind k) { return k == Kind::live ? "LIVE" : k == Kind::seq ? "SEQ" : "GENERATE"; }

    JingFangProcessor& proc;
    juce::Rectangle<int> full;
    juce::Rectangle<float> source, score, legend, out, well;
    float amount = 0, target = 0;
    Page page { *this };
    std::vector<std::unique_ptr<jfui::PanelKey>> keys;
    std::array<Slot, 3> slots;
    Kind shownKind = Kind::live;
    bool follow = true, recSeen = false;
    std::unique_ptr<Sheet> sheet;                               // the shown piece, engraved
    float scrollY = 0;
    bool stick = true;                                          // while REC writes the page stays with the newest notes, until it is scrolled back
    juce::String fileText, passing;
    int passingTicks = 0;
    double buildMs = 0, nextLive = 0;

    // watch(): the values the pattern is made of, and the ones it is only written with
    std::vector<int> patternParams, scaleParams;
    juce::uint64 hashOf (const std::vector<int>&) const;
    juce::uint64 patternSeen = 0, patternNow = 0, scaleSeen = 0;
    int patternAge = 0, sinceGenerate = 1000, liveSeen = 0, generateSeen = 0;
};
} // namespace svlscore::ui
