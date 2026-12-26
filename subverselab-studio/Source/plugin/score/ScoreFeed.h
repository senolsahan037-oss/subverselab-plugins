// What the SCORE room shows (owner 8 Dec 2026: "score portresi ne ile ilgiliyse onu gösterir"): three feeds of engine notes in beats,
// plain C++17 (no JUCE) so tests/score_check.cpp runs it without a window.
//   LIVE      the notes the player plays now: LiveRecorder keeps the last notes with their beat positions (message thread);
//   SEQ       the SEQ / ARP pattern as the offline svl::NoteGen plays it from key 60 (the same run the SEQ MIDI clip makes), each key
//             resolved through the tuning table and the micro rows, plus the step's ROW and the arp octaves (GenNote::add);
//   GENERATE  the same extraction on the parameter set a GENERATE just wrote (the room keeps that snapshot until the next one).
// A feed is a list of InNote (beats, fractional MIDI semitones, 69 = A4 = 440 Hz: the unit of jflab::Tuning::table()).
#pragma once
#include "SvlArpSeq.h"
#include "SvlScore.h"
#include "tuning/TuningLab.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace svlscore::feed
{
enum class Kind { live, seq, generate };

/** what the keys play: 128 pitches in semitones and the name of the tuning (empty: 12-equal or the TUNING panel's rows, no tuning of
    its own). A morph of two tunings is a table like any other. */
struct Scale
{
    std::array<float, 128> table {};
    std::string name;
    Scale() { for (int k = 0; k < 128; ++k) table[(size_t) k] = (float) k; }
    Scale (const jflab::Tuning& t) : table (t.table()), name (t.name) {}
};

struct Feed
{
    Kind kind = Kind::live;
    std::vector<InNote> notes;
    double bpm = 120;
    double lengthBeats = 0;      // the span the notes cover (a pattern's whole bars); 0 for live
    std::string label;           // "SEQ 16 steps 1/16"
    double referenceHz = 440;    // tuning.reference: the notes stay in tuning units (A4 = 440), the export moves them by this
};

inline double cycleBeats (const svl::ParamSet& ps)
{
    if (ps[svl::SEQ_ON] > 0.5f) return std::max (1, std::min (svl::kSeqSteps, (int) std::lround (ps[svl::SEQ_LEN]))) * (double) svl::kStepRateBeats[(int) ps[svl::SEQ_RATE]];
    return -1;       // an arp alone: its length depends on the chord
}

// whole bars that hold whole cycles of the pattern (the SEQ MIDI clip's rule: up to 8 bars, else 4; an arp alone 2)
inline int patternBars (const svl::ParamSet& ps)
{
    const double c = cycleBeats (ps);
    if (c <= 0) return 2;
    for (int b = 1; b <= 8; ++b)
    {
        const double n = 4.0 * b / c;
        if (std::abs (n - std::round (n)) < 1.0e-6) return b;
    }
    return 4;
}

// the pitch a MIDI key plays under the tuning table and the micro rows (SvlEngine::keyPitch, before the reference offset)
inline double keyPitch (int key, const svl::ParamSet& ps, const std::array<float, 128>& table)
{
    double p = table[(size_t) std::max (0, std::min (127, key))];
    if (ps[svl::TUNE_MODE] > 0.5f)
    {
        const int row = (int) ps[svl::TUNE_ROW0 + ((key % 12) + 12) % 12];
        const double steps = row == 0 ? -ps[svl::ROW_DOWN] : (row == 2 ? ps[svl::ROW_UP] : 0.0);
        p += steps * 12.0 / ps[svl::TUNE_EDO];
    }
    return p;
}

// SEQ / GENERATE: runs an offline NoteGen with the values and collects what it plays
inline Feed fromParams (const svl::ParamSet& values, const Scale& scale, double bpm, Kind kind, int rootKey = 60)
{
    Feed f; f.kind = kind; f.bpm = bpm; f.referenceHz = values[svl::TUNE_REF];
    const auto& table = scale.table;
    const int nBars = patternBars (values);
    const double totalBeats = 4.0 * nBars;
    f.lengthBeats = totalBeats;
    const bool arp = values[svl::ARP_ON] > 0.5f, sq = values[svl::SEQ_ON] > 0.5f;
    if (! arp && ! sq) return f;
    constexpr double sr = 48000.0;
    const double spb = sr * 60.0 / bpm;
    auto gp = values;
    gp[svl::SEQ_SOURCE] = 0;
    if (sq && ! arp) gp[svl::SEQ_MODE] = 1;      // free: from the root key, no key needed
    auto gen = std::make_unique<svl::NoteGen>();
    gen->prepare (sr);
    gen->setTempo (bpm);
    gen->setParams (gp);
    gen->setTransport (false, false, 0);
    if (arp) gen->keyOn (1, rootKey, 0, 0.8f);

    struct Open { size_t idx; };
    std::map<int, Open> open;                    // generated id -> index in f.notes
    const int64_t total = (int64_t) std::llround (totalBeats * spb);
    int64_t t = 0;
    for (int guard = 0; t < total && guard < 200000; ++guard)
    {
        svl::GenNote g;
        while (gen->pop (g))
        {
            const double beat = (double) t / spb;
            if (g.kind == svl::GenNote::off)
            {
                auto it = open.find (g.id);
                if (it != open.end()) { f.notes[it->second.idx].dur = std::max (0.0625, beat - f.notes[it->second.idx].start); open.erase (it); }
                continue;
            }
            if (g.kind == svl::GenNote::slide)
            {   // a slide: the earlier note ends where the new one begins (legato)
                auto it = open.find (g.prevId);
                if (it != open.end()) { f.notes[it->second.idx].dur = std::max (0.0625, beat - f.notes[it->second.idx].start); open.erase (it); }
            }
            const double base = g.key >= 0 ? keyPitch (g.key, values, table) : (double) g.pitch;
            InNote n; n.start = beat; n.dur = 0.25; n.pitch = base + (double) g.add; n.vel = std::max (1, std::min (127, (int) std::lround (g.vel * 127.0f)));
            open[g.id] = { f.notes.size() };
            f.notes.push_back (n);
        }
        const int64_t n = std::max<int64_t> (1, std::min<int64_t> (total - t, (int64_t) gen->samplesToNext()));
        gen->advance ((int) std::min<int64_t> (n, 1 << 30));
        t += n;
    }
    for (auto& [id, o] : open) f.notes[o.idx].dur = std::max (0.0625, totalBeats - f.notes[o.idx].start);
    // an arp's chord keys or a seq step's chord notes share an onset: they stay separate notes, the layout makes the chord
    f.notes.erase (std::remove_if (f.notes.begin(), f.notes.end(), [totalBeats] (const InNote& n) { return n.start >= totalBeats - 1.0e-9; }), f.notes.end());
    return f;
}

// LIVE: the notes of a take (ScoreTap hands them over on the message thread). Time is the host's beat while the host plays, else the
// plug-in's own clock in beats.
class LiveRecorder
{
public:
    explicit LiveRecorder (size_t maxNotes = 64) : cap (maxNotes) {}
    /** OVERDUB: new notes join the ones that are there. Off (a take of its own): where the host jumps back and plays again, the new pass
        takes the place of the older one from that note on */
    void setOnTop (bool b) { std::lock_guard<std::mutex> l (m); onTop = b; }
    void noteOn (double beat, double pitch, int vel)
    {
        std::lock_guard<std::mutex> l (m);
        if (! onTop) finished.erase (std::remove_if (finished.begin(), finished.end(), [beat] (const InNote& n) { return n.start > beat + 1.0e-9; }), finished.end());
        // the same pitch again while it is held (a voice retriggered before its note-off arrived): the earlier one ends here, so no
        // note is left hanging and drawn as tied whole notes for hundreds of bars
        for (auto it = held.begin(); it != held.end();)
            if (std::abs (it->pitch - pitch) < 1.0e-3) { InNote n = *it; n.dur = std::max (0.0625, beat - n.start); finished.push_back (n); it = held.erase (it); }
            else ++it;
        held.push_back ({ beat, 0.0, pitch, vel });
    }
    void noteOff (double beat, double pitch)
    {
        std::lock_guard<std::mutex> l (m);
        for (auto it = held.begin(); it != held.end(); ++it)
            if (std::abs (it->pitch - pitch) < 1.0e-3)
            {
                InNote n = *it; n.dur = std::max (0.0625, beat - n.start);
                finished.push_back (n); held.erase (it);
                if (finished.size() > cap) finished.erase (finished.begin(), finished.begin() + (long) (finished.size() - cap));
                break;
            }
    }
    void clear() { std::lock_guard<std::mutex> l (m); finished.clear(); held.clear(); }
    bool empty() const { std::lock_guard<std::mutex> l (m); return finished.empty() && held.empty(); }
    // the notes so far; keys still down count until `nowBeat`. Beats are shifted so the first note sits in bar 1 (on its own beat).
    Feed snapshot (double nowBeat, double bpm) const
    {
        Feed f; f.kind = Kind::live; f.bpm = bpm;
        std::lock_guard<std::mutex> l (m);
        f.notes = finished;
        for (auto n : held) { n.dur = std::max (0.0625, nowBeat - n.start); f.notes.push_back (n); }
        if (f.notes.empty()) return f;
        std::sort (f.notes.begin(), f.notes.end(), [] (const InNote& a, const InNote& b) { return a.start < b.start; });
        // OVERDUB: a note played again at the same place is one note on the staff, the longer of the two
        for (size_t i = 0; i < f.notes.size(); ++i)
            for (size_t j = i + 1; j < f.notes.size() && f.notes[j].start - f.notes[i].start < 0.0625;)
                if (std::abs (f.notes[j].pitch - f.notes[i].pitch) < 5.0e-3)
                { f.notes[i].dur = std::max (f.notes[i].dur, f.notes[j].start + f.notes[j].dur - f.notes[i].start); f.notes.erase (f.notes.begin() + (long) j); }
                else ++j;
        // a long silence between phrases becomes one bar of rest (whole bars are taken out, so each note keeps its beat in the bar)
        double covered = f.notes.front().start, cut = 0;
        for (auto& n : f.notes)
        {
            n.start -= cut;
            const double gap = n.start - covered;
            if (gap > 8.0)
            {
                const double drop = std::floor ((gap - 4.0) / 4.0) * 4.0;
                n.start -= drop; cut += drop;
            }
            covered = std::max (covered, n.start + n.dur);
        }
        double first = f.notes.front().start;
        for (auto& n : f.notes) first = std::min (first, n.start);
        const double shift = std::floor (first / 4.0) * 4.0;
        for (auto& n : f.notes) n.start -= shift;
        double end = 0; for (auto& n : f.notes) end = std::max (end, n.start + n.dur);
        f.lengthBeats = std::ceil (end / 4.0) * 4.0;
        return f;
    }

private:
    mutable std::mutex m;
    size_t cap;
    std::vector<InNote> finished, held;
    bool onTop = false;
};

// 12-equal or makam? Sharps and flats when the tuning is 12-equal and every note sits on a semitone (within 0.5 ct), else the 53 commas
inline Edo chooseEdo (const std::vector<InNote>& notes, const Scale& scale)
{
    const auto& table = scale.table;
    for (int k = 0; k < 128; ++k) if (std::abs ((double) table[(size_t) k] - k) > 0.005) return Edo::E53;
    for (auto& n : notes) if (std::abs (n.pitch - std::round (n.pitch)) > 0.005) return Edo::E53;
    return Edo::E12;
}
} // namespace svlscore::feed
