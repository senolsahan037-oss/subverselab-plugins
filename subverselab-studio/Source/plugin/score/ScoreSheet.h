// Engraving of a svlscore::Piece in JUCE paths (no font glyphs, no library): clefs, key signature, noteheads, stems, beams, flags,
// ties, rests, tuplet numbers, bar lines, line breaking, and the accidentals of both systems: sharp / flat / natural for 12-equal and
// the Turkish makam (Arel-Ezgi-Uzdilek) set for the 53 commas: koma, bakiye, kucuk mucenneb, buyuk mucenneb and tanini, flat and sharp.
// Ported from KALEM's Sheet (01_Products/subverselab-kalem/app/Source/App/Sheet.cpp) without the tab staff, the PDF and the editing hit
// tests; the text (clef 8, tempo, time signature, bar numbers) is drawn with the embedded TeX Gyre Heros through jfui::heros.
#pragma once
#include <JuceHeader.h>
#include "SvlScore.h"

namespace svlscore::ui
{
struct SheetStyle
{
    // on the room's dark well: notes in cream, the staff behind them quieter, the comma signs in the panel's gold
    juce::Colour ink { 0xffF2EFE7 }, line { 0xff827e78 }, faint { 0xffA39F98 }, accent { 0xffD8B46A };
};

class Sheet
{
public:
    explicit Sheet (const Piece&);

    /** Break the piece into systems for a content width, with staff space `sp`; returns the total height. */
    float layout (float width, float sp);
    float height() const noexcept { return totalHeight; }
    int numSystems() const noexcept { return (int) systems.size(); }
    /** Draws the systems that meet `clip` (all when empty); origin = top left of the content area, both in the coordinates of g. */
    void draw (juce::Graphics&, juce::Point<float> origin, const SheetStyle&, juce::Rectangle<float> clip = {}) const;

    // what was written (tests, the legend)
    struct Stats { int heads = 0, accidentals = 0, naturals = 0, residuals = 0, rests = 0, ties = 0, beams = 0; std::vector<int> glyphKinds; };
    Stats stats() const;

    /** the shortest stem of a beamed group, in staff spaces, for its number of beams */
    static float shortestStem (int beams) { return 3.0f + 0.25f * (float) std::max (0, beams - 1); }
    /** per beam (tests): up, the number of beams, the shortest and longest stem in staff spaces (stem side head to the beam),
        and the beam's ends against the staff (staff spaces below the top line, positive = down) */
    struct BeamInfo { bool up = true; int levels = 1; float shortest = 0, longest = 0, yFirst = 0, yLast = 0; };
    std::vector<BeamInfo> beamInfo() const;

    /** One accidental drawn on its own (the legend, the tests' close-up): kind 0 natural, +-1 +-4 +-5 +-8 +-9 (negative = flat), centre x, staff-line y. */
    static void drawAccidental (juce::Graphics&, int kind, int residual, float cx, float y, float sp);

private:
    struct Head { int pos = 0; int id = 0; int acc = 0; int accShown = 99; bool shifted = false; };   // accShown 99 = none
    struct Ev
    {
        Event e;
        int voice = 0, measure = 0, slot = 0, prev = -1, next = -1;
        float x = 0;
        std::vector<Head> heads;
        bool stemUp = true;
        int beam = -1, level = 0;
        float stemEnd = 0;
        bool note() const { return ! heads.empty(); }
    };
    struct Beam { std::vector<int> evs; bool up = true, triplet = false; float y0 = 0, slope = 0, x0 = 0; };
    struct Measure
    {
        std::vector<int> evs, slotT;
        std::vector<float> slotW, slotPad;
        float x = 0, w = 0;
        float natural (float sp) const;
    };
    struct System { int first = 0, last = 0; float header = 0, top = 0, width = 0; bool showTime = false; };

    void buildEvents();
    void placeSystem (System&, float width, bool lastSystem);
    void computeStems (int firstMeasure, int lastMeasure);
    void drawSystem (juce::Graphics&, const System&, juce::Point<float> o, const SheetStyle&, bool firstOfPiece) const;
    float staffY (int pos) const { return 4.0f * sp - (float) pos * sp * 0.5f; }   // pos 0 = bottom line, relative to the staff top
    float headW() const { return 1.18f * sp; }
    float stemX (const Ev& v) const { return v.stemUp ? v.x + headW() - 0.06f * sp : v.x + 0.06f * sp; }
    float headX (const Ev& v, const Head& h) const { return v.x + (h.shifted ? (v.stemUp ? headW() - 0.12f * sp : -headW() + 0.12f * sp) : 0.0f); }

    const Piece& piece;
    Layout L;
    bool bass = false;
    int refIndex = 0;                // diatonic index of the bottom staff line
    int minPos = 0, maxPos = 8;      // lowest / highest staff position of any head (ledger room above / below)
    std::vector<Ev> evs;
    std::vector<Beam> beams;
    std::vector<Measure> measures;
    std::vector<int> voicesIn, systemOf;
    std::vector<System> systems;
    float sp = 8.0f, totalHeight = 0, systemH = 0, staffTop = 0;
};
} // namespace svlscore::ui
