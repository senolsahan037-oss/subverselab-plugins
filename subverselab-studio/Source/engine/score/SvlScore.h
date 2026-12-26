// SCORE layer of the studio engine (FARABI's SCORE room, 8 Dec 2026): notes -> beat grid -> bars, ties, rests, beams-ready events ->
// pitch spelling (12-equal sharps / flats, or the 53 commas of the Turkish makam system) -> MusicXML and a MIDI clip.
// Plain C++17, no JUCE, no allocation on any audio thread (this runs on the message thread).
//
// Ported from KALEM's score layer (01_Products/subverselab-kalem/app/Source/Engine: Score.cpp quantise / beatGrids, Notation.cpp
// readable / voices / layoutScore / spellPitch, MusicXml.cpp). What changed:
//   * the input is the engine's notes: start / length in BEATS and a pitch in fractional MIDI semitones (69 = A4 = 440 Hz, the unit
//     of jflab::Tuning::table()), not audio seconds; there is no tempo / phase estimation, the engine's beat grid is the grid;
//   * a note's "pitch" in the grid is an id: Edo::E12 = the MIDI key (what KALEM does), Edo::E53 = the 53-EDO step counted from
//     C-1 with C4 = 4 x 53 = 212 and A4 = 252 (A4 = 440 Hz sits on a step, the way the built-in makam tunings are laid out);
//   * 53-EDO spelling follows the Arel-Ezgi-Uzdilek staff: natural notes C D E F G A B at 0 9 18 22 31 40 49 commas, accidentals
//     of 1 (koma), 4 (bakiye), 5 (kucuk mucenneb), 8 (buyuk mucenneb) and 9 (tanini) commas, flat and sharp. The letter is the one
//     the pitch is closest to; a step that has no AEU accidental (2, 3, 6, 7 commas from a letter) is written with the nearest
//     one plus a one-comma residual mark, and MusicXML <alter> always carries the exact value (commas x 1200/53 ct / 100);
//   * no tab, no guitar tuning; treble clef or bass clef written at sounding pitch.
// Time: quantised times are integers in twelfths of a quarter note (1/16 = 3, eighth triplet = 4), KALEM's exact form.
#pragma once
#include <array>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace svlscore
{
constexpr int kUnitsPerQuarter = 12;
constexpr int kMeasure = 4 * kUnitsPerQuarter;     // 4/4 in twelfths of a quarter; MusicXML <divisions> = 12
constexpr int kEdoSteps = 53;
constexpr int kA4Step = 4 * kEdoSteps + 40;        // 252: A4 = 40 commas above C4

enum class Edo { E12, E53 };

// One played note as the engine knows it
struct InNote
{
    double start = 0, dur = 0;     // beats
    double pitch = 69;             // MIDI semitones, fractional (69 = A4 = 440 Hz)
    int vel = 90;                  // 1..127
};

struct QNote { int on = 0, dur = 0, pitch = 0, vel = 0; };   // on / dur in twelfths of a quarter; pitch = id (see Edo)

// ---- pitch ids
int pitchToStep53 (double midiPitch);                  // nearest 53-EDO step (A4 = 252)
double step53ToPitch (int step);                       // exact MIDI semitones of a step
int pitchId (double midiPitch, Edo);
double idToPitch (int id, Edo);
double centsFromStep (double midiPitch);               // how far a pitch is from its nearest 53-EDO step, in cents

// ---- key (12-equal only: a makam piece carries no key signature)
struct Key { int tonic = 0; bool minor = false; double r = 0.0; };
Key estimateKey (const std::vector<InNote>& notes);    // Krumhansl profiles weighted by length, as KALEM
int keyFifths (const Key&);

// ---- the beat grid
std::vector<QNote> quantise (const std::vector<InNote>& notes, Edo);

// ---- spelling
struct Spelled
{
    char step = 'C';
    int octave = 4;
    int acc = 0;          // E12: -1, 0, 1.  E53: signed commas from the natural letter
    double alter = 0.0;   // MusicXML <alter>: semitones (E12 integers, E53 commas x 12 / 53)
};
Spelled spell (int id, Edo, bool flats);
int diatonicIndex (char step, int octave);             // C4 = 4 * 7, D4 = 4 * 7 + 1 ...
// The AEU accidental drawn for a number of commas: kind is 0 or one of +-1 +-4 +-5 +-8 +-9 (negative = flat); residual is a
// leftover of -1 / 0 / +1 comma for the steps AEU has no sign for (2, 3, 6, 7)
struct AccGlyph { int kind = 0; int residual = 0; };
AccGlyph accGlyph (int commas);
const char* accName (int kind);                        // "koma", "bakiye", "kucuk mucenneb", "buyuk mucenneb", "tanini" (+ " sharp" / " flat")

// ---- written layout
struct Value { int units; const char* type; int dots; bool triplet; };
struct Event
{
    int t = 0;
    const Value* v = nullptr;
    std::vector<int> pitches;      // ids, ascending; empty = rest
    bool tieStart = false, tieStop = false;
};
struct Layout
{
    int nMeasures = 1;
    int fifths = 0;                // key signature, -7..7 (always 0 for Edo::E53)
    bool flats = false;
    Edo edo = Edo::E12;
    std::vector<std::vector<std::vector<Event>>> voices;   // [voice][measure] -> events in time order
};
Layout layoutScore (const std::vector<QNote>& q, Edo, const Key& key, bool restsByBeat = true);   // false: KALEM's order of rests, the longest first (the check against its golden file)

// ---- a whole piece, ready to draw or export
struct Piece
{
    Edo edo = Edo::E12;
    double bpm = 120;
    Key key;
    bool bass = false;             // bass clef (else treble)
    std::string title = "JING FANG";
    std::string tuningName;        // shown in the file and the room ("Ussak (53)"); may be empty
    // concert pitch of A4 (tuning.reference, 415..466 Hz). The spelling stays in commas against the tuning (A4 = 440 units);
    // the MIDI clip bends every note by the offset, the MusicXML names it (a words direction + an identification field)
    double referenceHz = 440.0;
    std::vector<QNote> q;
    Layout layout;
    int numNotes = 0;
};
Piece makePiece (const std::vector<InNote>& notes, double bpm, Edo, const std::string& title, const std::string& tuningName = {});

// ---- export
double referenceSemis (const Piece&);                  // 12 x log2 (referenceHz / 440): what every sounding pitch is moved by
std::string musicXml (const Piece&);                   // MusicXML 4.0 partwise, <alter> in decimal semitones
// Standard MIDI file type 0, 480 PPQ, notes on the grid. Edo::E53: every note on its own MPE member channel with the pitch bend
// that lands it on its comma (bend range 48 semitones, as the SEQ clip does); Edo::E12: plain notes on channel 1. A reference other
// than 440 Hz moves every note by its offset, so a 12-equal piece then also goes out as MPE with a bend per note.
std::vector<uint8_t> midiFile (const Piece&);
} // namespace svlscore
