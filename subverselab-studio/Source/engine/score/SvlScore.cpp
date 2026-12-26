#include "SvlScore.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <iomanip>
#include <iterator>
#include <map>
#include <set>
#include <sstream>
#include <tuple>

namespace svlscore
{
static int pyRoundInt (double v) { return (int) std::nearbyint (v); }      // Python round(): halves to even (as KALEM)
static int floorDiv (int a, int b) { int q = a / b; if ((a % b != 0) && ((a < 0) != (b < 0))) --q; return q; }
static int modPos (int a, int b) { int r = a % b; return r < 0 ? r + b : r; }

// ---------------------------------------------------------------------------------------------------------- pitch ids
int pitchToStep53 (double p) { return kA4Step + (int) std::floor ((p - 69.0) * kEdoSteps / 12.0 + 0.5); }
double step53ToPitch (int s) { return 69.0 + (double) (s - kA4Step) * 12.0 / kEdoSteps; }
int pitchId (double p, Edo e) { return e == Edo::E53 ? pitchToStep53 (p) : (int) std::floor (p + 0.5); }
double idToPitch (int id, Edo e) { return e == Edo::E53 ? step53ToPitch (id) : (double) id; }
double centsFromStep (double p) { return (p - step53ToPitch (pitchToStep53 (p))) * 100.0; }

// ---------------------------------------------------------------------------------------------------------- key
Key estimateKey (const std::vector<InNote>& notes)
{
    static const double major[12] = { 6.35, 2.23, 3.48, 2.33, 4.38, 4.09, 2.52, 5.19, 2.39, 3.66, 2.29, 2.88 };
    static const double minor[12] = { 6.33, 2.68, 3.52, 5.38, 2.60, 3.53, 2.54, 4.75, 3.98, 2.69, 3.34, 3.17 };
    double h[12] = {};
    for (auto& n : notes) h[modPos (pyRoundInt (n.pitch), 12)] += std::max (n.dur, 0.1);
    double sum = 0; for (double v : h) sum += v;
    if (sum == 0) return {};
    auto corr = [] (const double* a, const double* b)
    {
        double ma = 0, mb = 0; for (int i = 0; i < 12; ++i) { ma += a[i]; mb += b[i]; }
        ma /= 12; mb /= 12;
        double sab = 0, saa = 0, sbb = 0;
        for (int i = 0; i < 12; ++i) { sab += (a[i] - ma) * (b[i] - mb); saa += (a[i] - ma) * (a[i] - ma); sbb += (b[i] - mb) * (b[i] - mb); }
        return sab / std::sqrt (saa * sbb);
    };
    Key best; double bestR = -2;
    for (int tonic = 0; tonic < 12; ++tonic)
        for (int m = 0; m < 2; ++m)
        {
            double prof[12];
            for (int i = 0; i < 12; ++i) prof[i] = (m ? minor : major)[modPos (i - tonic, 12)];
            const double r = corr (h, prof);
            if (r > bestR) { bestR = r; best = { tonic, m == 1, r }; }
        }
    return best;
}

int keyFifths (const Key& k)
{
    static const int maj[12] = { 0, 7, 2, -3, 4, -1, 6, 1, -4, 3, -2, 5 };       // spelled as KALEM (C#, E-, F#, A-, B-)
    static const int min[12] = { -3, 4, -1, -6, 1, -4, 3, -2, -7, 0, -5, 2 };
    return k.minor ? min[k.tonic] : maj[k.tonic];
}

// ---------------------------------------------------------------------------------------------------------- the beat grid
// KALEM score._beat_grids (5 Dec 2026): per beat one grid. Onsets are bucketed by beat (within half a 1/16 before a beat belongs to
// that beat); a beat takes the eighth-triplet grid (4 units) only if at least two of its onsets sit nearer a triplet-only position
// and its summed triplet error is under half its 1/16 error; otherwise the 1/16 grid (3 units).
static int beatOf (double tq) { return (int) std::floor (tq + 0.125); }

static std::map<int, int> beatGrids (const std::vector<double>& tqs)
{
    struct Acc { double e16 = 0, e3 = 0; int trip = 0; };
    std::map<int, Acc> acc;
    for (double t : tqs)
    {
        const double e16 = std::abs (t * 4 - pyRoundInt (t * 4)) / 4.0;
        const double e3 = std::abs (t * 3 - pyRoundInt (t * 3)) / 3.0;
        const int k3 = modPos (pyRoundInt (t * 3), 3);
        auto& x = acc[beatOf (t)];
        x.e16 += e16; x.e3 += e3; x.trip += (k3 != 0 && e3 < e16) ? 1 : 0;
    }
    std::map<int, int> g;
    for (auto& [b, x] : acc) g[b] = (x.trip >= 2 && x.e3 < 0.5 * x.e16) ? 4 : 3;
    return g;
}

static int snapTo (double tq, int g) { return pyRoundInt (tq / (g / (double) kUnitsPerQuarter)) * g; }

std::vector<QNote> quantise (const std::vector<InNote>& notes, Edo edo)
{
    std::vector<double> ons;
    for (auto& n : notes) ons.push_back (n.start);
    const auto grids = beatGrids (ons);
    auto gridAt = [&grids] (double tq) { auto it = grids.find (beatOf (tq)); return it == grids.end() ? 3 : it->second; };
    std::vector<QNote> q;
    for (size_t i = 0; i < notes.size(); ++i)
    {
        const double ton = ons[i], toff = notes[i].start + notes[i].dur;
        int a = snapTo (ton, gridAt (ton)), b = snapTo (toff, gridAt (toff));
        if (a < 0) a = 0;
        if (b <= a) b = a + 3;
        q.push_back ({ a, b - a, pitchId (notes[i].pitch, edo), std::max (1, std::min (127, notes[i].vel)) });
    }
    std::stable_sort (q.begin(), q.end(), [] (const QNote& x, const QNote& y) { return std::tie (x.on, x.pitch) < std::tie (y.on, y.pitch); });
    return q;
}

// ---------------------------------------------------------------------------------------------------------- spelling
int diatonicIndex (char step, int octave)
{
    static const char* letters = "CDEFGAB";
    int i = 0;
    while (letters[i] != step) ++i;
    return octave * 7 + i;
}

Spelled spell (int id, Edo edo, bool flats)
{
    Spelled s;
    if (edo == Edo::E12)
    {
        static const char sharpStep[12] = { 'C', 'C', 'D', 'D', 'E', 'F', 'F', 'G', 'G', 'A', 'A', 'B' };
        static const int sharpAlt[12] = { 0, 1, 0, 1, 0, 0, 1, 0, 1, 0, 1, 0 };
        static const char flatStep[12] = { 'C', 'D', 'D', 'E', 'E', 'F', 'G', 'G', 'A', 'A', 'B', 'B' };
        static const int flatAlt[12] = { 0, -1, 0, -1, 0, 0, -1, 0, -1, 0, -1, 0 };
        const int pc = modPos (id, 12);
        s.step = flats ? flatStep[pc] : sharpStep[pc];
        s.acc = flats ? flatAlt[pc] : sharpAlt[pc];
        s.alter = s.acc;
        s.octave = floorDiv (id, 12) - 1;
        return s;
    }
    // 53 commas: the letter with the fewest commas between it and the pitch (C D E F G A B at 0 9 18 22 31 40 49, the next C at 53)
    static const int nat[8] = { 0, 9, 18, 22, 31, 40, 49, 53 };
    static const char letter[8] = { 'C', 'D', 'E', 'F', 'G', 'A', 'B', 'C' };
    const int oct = floorDiv (id, kEdoSteps), pc = modPos (id, kEdoSteps);
    int best = 0, bestAbs = 1 << 20;
    for (int i = 0; i < 8; ++i)
    {
        const int d = std::abs (pc - nat[i]);
        if (d < bestAbs) { bestAbs = d; best = i; }
    }
    s.step = letter[best];
    s.octave = oct + (best == 7 ? 1 : 0);
    s.acc = pc - nat[best];
    s.alter = (double) s.acc * 12.0 / kEdoSteps;
    return s;
}

AccGlyph accGlyph (int c)
{
    static const int allowed[6] = { 0, 1, 4, 5, 8, 9 };
    const int a = std::abs (c);
    int pick = 0, bestD = 1 << 20;
    for (int v : allowed)
        if (std::abs (a - v) < bestD) { bestD = std::abs (a - v); pick = v; }
    const int kind = c < 0 ? -pick : pick;
    return { kind, c - kind };
}

const char* accName (int k)
{
    switch (k)
    {
        case 1: return "koma sharp";               case -1: return "koma flat";
        case 4: return "bakiye sharp";             case -4: return "bakiye flat";
        case 5: return "kucuk mucenneb sharp";    case -5: return "kucuk mucenneb flat";
        case 8: return "buyuk mucenneb sharp";    case -8: return "buyuk mucenneb flat";
        case 9: return "tanini sharp";             case -9: return "tanini flat";
        default: return "natural";
    }
}

// ---------------------------------------------------------------------------------------------------------- written layout (KALEM Notation.cpp)
static const Value kValues[] = {
    { 48, "whole", 0, false }, { 36, "half", 1, false }, { 24, "half", 0, false }, { 18, "quarter", 1, false },
    { 12, "quarter", 0, false }, { 9, "eighth", 1, false }, { 8, "quarter", 0, true }, { 6, "eighth", 0, false },
    { 4, "eighth", 0, true }, { 3, "16th", 0, false }, { 2, "16th", 0, true }, { 1, "32nd", 0, true },
};

// Split [start, start+dur) into written values that never cross a barline; longer values first.
static std::vector<std::pair<int, const Value*>> spellDuration (int start, int dur)
{
    std::vector<std::pair<int, const Value*>> out;
    int t = start, left = dur;
    while (left > 0)
    {
        const int toBar = kMeasure - (t % kMeasure);
        const int room = std::min (left, toBar);
        const Value* pick = &kValues[std::size (kValues) - 1];
        for (auto& v : kValues)
            if (v.units <= room) { pick = &v; break; }
        out.push_back ({ t, pick });
        t += pick->units; left -= pick->units;
    }
    return out;
}

// The same for a rest (2.0), in the order it is read: the beat is finished first (a 16th, then an 8th), then come whole beats (a half rest only on
// beats 1 and 3, a whole one for an empty bar), then the start of the last beat. No dotted rest, and none that hides a beat.
static std::vector<std::pair<int, const Value*>> spellRest (int start, int dur)
{
    auto plain = [] (int most) { for (auto& v : kValues) if (v.units <= most && v.dots == 0) return &v; return &kValues[std::size (kValues) - 1]; };
    std::vector<std::pair<int, const Value*>> out;
    int t = start, left = dur;
    while (left > 0)
    {
        const int beat = t % kUnitsPerQuarter, bar = t % kMeasure;
        const Value* pick;
        if (beat == 0 && left >= kUnitsPerQuarter)
            pick = plain (bar == 0 && left >= kMeasure ? kMeasure : bar % (kMeasure / 2) == 0 && left >= kMeasure / 2 ? kMeasure / 2 : kUnitsPerQuarter);
        else
        {
            const int room = std::min (left, kUnitsPerQuarter - beat);
            const bool sixteenths = beat % 3 == 0 && room % 3 == 0;                 // else the triplets' grid: the largest value that fits
            pick = plain (sixteenths ? (beat % 6 == 0 && room >= 6 ? 6 : 3) : room);
        }
        out.push_back ({ t, pick });
        t += pick->units; left -= pick->units;
    }
    return out;
}

struct Group { int on, dur; std::vector<int> pitches; };

static std::vector<std::vector<Group>> voices (const std::vector<QNote>& q)
{
    std::map<std::pair<int, int>, std::set<int>> by;
    for (auto& d : q) by[{ d.on, d.dur }].insert (d.pitch);
    std::vector<Group> groups;
    for (auto& [k, m] : by) groups.push_back ({ k.first, k.second, std::vector<int> (m.begin(), m.end()) });
    std::stable_sort (groups.begin(), groups.end(), [] (const Group& a, const Group& b) { return std::make_tuple (a.on, -a.dur) < std::make_tuple (b.on, -b.dur); });
    std::vector<std::vector<Group>> vs; std::vector<int> ends;
    for (auto& g : groups)
    {
        bool placed = false;
        for (size_t i = 0; i < ends.size(); ++i)
            if (ends[i] <= g.on) { vs[i].push_back (g); ends[i] = g.on + g.dur; placed = true; break; }
        if (! placed) { vs.push_back ({ g }); ends.push_back (g.on + g.dur); }
    }
    return vs;
}

// Written form of the played notes (KALEM readable()): 1. per beat one grid; 2. one chord per onset (every note of an onset gets
// the same length); 3. a note lasts until the next onset (legato) and a gap shorter than a 16th is closed, rests remain only for
// real silences; 4. a note ends on the grid its beat is written in. The MIDI export keeps the grid times; this only decides how
// the score is written.
static std::vector<QNote> readable (const std::vector<QNote>& in)
{
    std::vector<QNote> q = in;
    std::map<int, std::set<int>> perBeat;
    for (auto& d : q) perBeat[d.on / kUnitsPerQuarter].insert (d.on % kUnitsPerQuarter);
    for (auto& d : q)
    {
        const auto& s = perBeat[d.on / kUnitsPerQuarter];
        const bool mixed = (s.count (4) || s.count (8)) && (s.count (3) || s.count (9));
        const int o = d.on % kUnitsPerQuarter;
        if (mixed && (o == 4 || o == 8))
        {
            const int end = d.on + d.dur;
            d.on += o == 4 ? -1 : 1;
            d.dur = std::max (1, end - d.on);
        }
    }
    std::map<int, std::vector<size_t>> byOn;
    for (size_t i = 0; i < q.size(); ++i) byOn[q[i].on].push_back (i);
    std::vector<QNote> out;
    for (auto it = byOn.begin(); it != byOn.end(); ++it)
    {
        auto nx = std::next (it);
        int end = 0;
        std::set<int> seen;
        for (size_t i : it->second) end = std::max (end, q[i].on + q[i].dur);
        if (nx != byOn.end() && (end > nx->first || nx->first - end < 3)) end = nx->first;
        for (size_t i : it->second)
            if (seen.insert (q[i].pitch).second) out.push_back ({ it->first, std::max (1, end - it->first), q[i].pitch, q[i].vel });
    }
    std::map<int, std::set<int>> onsets;
    for (auto& d : out) onsets[d.on / kUnitsPerQuarter].insert (d.on % kUnitsPerQuarter);
    for (auto& d : out)
    {
        const int e = d.on + d.dur, b = e / kUnitsPerQuarter, o = e % kUnitsPerQuarter;
        const auto& s = onsets[b];
        const bool trip = s.count (4) || s.count (8), six = s.count (3) || s.count (9);
        int ne = e;
        if ((o == 3 || o == 9) && trip && ! six) ne = e + (o == 3 ? 1 : -1);
        else if ((o == 4 || o == 8) && ! trip) ne = e + (o == 4 ? -1 : 1);
        else if (o % 3 != 0 && o % 4 != 0) ne = b * kUnitsPerQuarter + ((o + 1) / 3) * 3;
        if (ne > d.on) d.dur = ne - d.on;
    }
    std::vector<int> ons;
    for (auto& d : out) ons.push_back (d.on);
    std::sort (ons.begin(), ons.end());
    ons.erase (std::unique (ons.begin(), ons.end()), ons.end());
    for (auto& d : out)
    {
        auto nx = std::upper_bound (ons.begin(), ons.end(), d.on);
        if (nx != ons.end() && (d.on + d.dur > *nx || *nx - (d.on + d.dur) < 3)) d.dur = *nx - d.on;
    }
    return out;
}

Layout layoutScore (const std::vector<QNote>& played, Edo edo, const Key& key, bool restsByBeat)
{
    Layout L;
    L.edo = edo;
    const auto q = readable (played);
    L.fifths = edo == Edo::E12 ? keyFifths (key) : 0;
    L.flats = L.fifths < 0;
    auto vs = voices (q);
    int end = 0;
    for (auto& d : q) end = std::max (end, d.on + d.dur);
    const int nMeasures = L.nMeasures = std::max (1, (end + kMeasure - 1) / kMeasure);
    auto& perVoice = L.voices;
    perVoice.assign (vs.size(), std::vector<std::vector<Event>> ((size_t) nMeasures));
    for (size_t vi = 0; vi < vs.size(); ++vi)
    {
        int cursor = 0;
        auto emit = [&] (int start, int dur, const std::vector<int>& pitches)
        {
            auto parts = pitches.empty() && restsByBeat ? spellRest (start, dur) : spellDuration (start, dur);
            for (size_t i = 0; i < parts.size(); ++i)
            {
                const bool isNote = ! pitches.empty();
                Event e; e.t = parts[i].first; e.v = parts[i].second; e.pitches = pitches;
                e.tieStart = isNote && i + 1 < parts.size(); e.tieStop = isNote && i > 0;
                perVoice[vi][(size_t) (parts[i].first / kMeasure)].push_back (std::move (e));
            }
        };
        for (auto& g : vs[vi])
        {
            if (g.on > cursor) emit (cursor, g.on - cursor, {});
            emit (g.on, g.dur, g.pitches);
            cursor = g.on + g.dur;
        }
        if (cursor < nMeasures * kMeasure) emit (cursor, nMeasures * kMeasure - cursor, {});
    }
    return L;
}

Piece makePiece (const std::vector<InNote>& notes, double bpm, Edo edo, const std::string& title, const std::string& tuningName)
{
    Piece p;
    p.edo = edo; p.bpm = bpm; p.title = title; p.tuningName = tuningName;
    p.key = edo == Edo::E12 ? estimateKey (notes) : Key {};
    p.q = quantise (notes, edo);
    p.numNotes = (int) p.q.size();
    if (! notes.empty())
    {
        std::vector<double> ps;
        for (auto& n : notes) ps.push_back (n.pitch);
        std::nth_element (ps.begin(), ps.begin() + (long) ps.size() / 2, ps.end());
        p.bass = ps[ps.size() / 2] < 58.0;       // the middle of the notes sits below the treble staff: bass clef
    }
    p.layout = layoutScore (p.q, edo, p.key);
    return p;
}

// ---------------------------------------------------------------------------------------------------------- MusicXML
static std::string esc (const std::string& s)
{
    std::string o;
    for (char c : s) { if (c == '&') o += "&amp;"; else if (c == '<') o += "&lt;"; else if (c == '>') o += "&gt;"; else o += c; }
    return o;
}

static std::string alterText (double a)
{
    std::ostringstream o;
    o << std::fixed << std::setprecision (4) << a;
    std::string s = o.str();
    while (s.size() > 1 && s.back() == '0') s.pop_back();
    if (! s.empty() && s.back() == '.') s.pop_back();
    return s;
}

double referenceSemis (const Piece& P)
{
    const double hz = P.referenceHz > 1.0 ? P.referenceHz : 440.0;
    return 12.0 * std::log2 (hz / 440.0);
}

static bool nonStandardReference (const Piece& P) { return std::abs (referenceSemis (P)) > 1.0e-6; }

std::string musicXml (const Piece& P)
{
    const auto& L = P.layout;
    const bool e53 = P.edo == Edo::E53;
    std::ostringstream x;
    x << "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
      << "<!DOCTYPE score-partwise PUBLIC \"-//Recordare//DTD MusicXML 4.0 Partwise//EN\" \"http://www.musicxml.org/dtds/partwise.dtd\">\n"
      << "<score-partwise version=\"4.0\">\n"
      << "  <work><work-title>" << esc (P.title) << "</work-title></work>\n"
      << "  <identification><encoding><software>JING FANG by SubverseLab</software></encoding>";
    if (nonStandardReference (P))   // MusicXML has no element for concert pitch: a named field a program can read, and words on the page
        x << "<miscellaneous><miscellaneous-field name=\"reference-a4-hz\">" << alterText (P.referenceHz) << "</miscellaneous-field></miscellaneous>";
    x << "</identification>\n"
      << "  <part-list><score-part id=\"P1\"><part-name>Score</part-name></score-part></part-list>\n"
      << "  <part id=\"P1\">\n";
    for (int m = 0; m < L.nMeasures; ++m)
    {
        x << "    <measure number=\"" << (m + 1) << "\">\n";
        if (m == 0)
        {
            x << "      <attributes><divisions>" << kUnitsPerQuarter << "</divisions>"
              << "<key><fifths>" << L.fifths << "</fifths>";
            if (! e53) x << "<mode>" << (P.key.minor ? "minor" : "major") << "</mode>";
            x << "</key><time><beats>4</beats><beat-type>4</beat-type></time>"
              << (P.bass ? "<clef><sign>F</sign><line>4</line></clef>" : "<clef><sign>G</sign><line>2</line></clef>")
              << "</attributes>\n";
            x << "      <direction placement=\"above\">";
            if (e53 || ! P.tuningName.empty())
                x << "<direction-type><words>"
                  << esc (e53 ? "53-EDO, Arel-Ezgi-Uzdilek commas" + (P.tuningName.empty() ? std::string() : ", " + P.tuningName) : P.tuningName)
                  << "</words></direction-type>";
            if (nonStandardReference (P))
                x << "<direction-type><words>A4 = " << alterText (P.referenceHz) << " Hz</words></direction-type>";
            x << "<direction-type><metronome><beat-unit>quarter</beat-unit><per-minute>" << (int) std::lround (P.bpm) << "</per-minute></metronome></direction-type>"
              << "<sound tempo=\"" << alterText (P.bpm) << "\"/></direction>\n";
        }
        for (size_t vi = 0; vi < L.voices.size(); ++vi)
        {
            if (vi > 0) x << "      <backup><duration>" << kMeasure << "</duration></backup>\n";
            for (auto& e : L.voices[vi][(size_t) m])
            {
                const size_t n = e.pitches.empty() ? 1 : e.pitches.size();
                for (size_t k = 0; k < n; ++k)
                {
                    x << "      <note>";
                    if (k > 0) x << "<chord/>";
                    if (e.pitches.empty()) x << "<rest/>";
                    else
                    {
                        const auto sp = spell (e.pitches[k], P.edo, L.flats);
                        x << "<pitch><step>" << sp.step << "</step>";
                        if (sp.acc != 0) x << "<alter>" << alterText (sp.alter) << "</alter>";
                        x << "<octave>" << sp.octave << "</octave></pitch>";
                    }
                    x << "<duration>" << e.v->units << "</duration>";
                    if (e.tieStop) x << "<tie type=\"stop\"/>";
                    if (e.tieStart) x << "<tie type=\"start\"/>";
                    x << "<voice>" << (vi + 1) << "</voice><type>" << e.v->type << "</type>";
                    for (int d = 0; d < e.v->dots; ++d) x << "<dot/>";
                    if (e.v->triplet) x << "<time-modification><actual-notes>3</actual-notes><normal-notes>2</normal-notes></time-modification>";
                    if (e.tieStart || e.tieStop)
                    {
                        x << "<notations>";
                        if (e.tieStop) x << "<tied type=\"stop\"/>";
                        if (e.tieStart) x << "<tied type=\"start\"/>";
                        x << "</notations>";
                    }
                    x << "</note>\n";
                }
            }
        }
        if (m == L.nMeasures - 1) x << "      <barline location=\"right\"><bar-style>light-heavy</bar-style></barline>\n";
        x << "    </measure>\n";
    }
    x << "  </part>\n</score-partwise>\n";
    return x.str();
}

// ---------------------------------------------------------------------------------------------------------- MIDI
static void putVlq (std::vector<uint8_t>& b, uint32_t v)
{
    uint8_t tmp[5]; int n = 0;
    tmp[n++] = v & 0x7f;
    while ((v >>= 7) != 0) tmp[n++] = (uint8_t) (0x80 | (v & 0x7f));
    while (n > 0) b.push_back (tmp[--n]);
}
static void put32 (std::vector<uint8_t>& b, uint32_t v) { for (int s = 24; s >= 0; s -= 8) b.push_back ((uint8_t) (v >> s)); }

std::vector<uint8_t> midiFile (const Piece& P)
{
    constexpr int kPpq = 480, kPerUnit = kPpq / kUnitsPerQuarter;
    constexpr double kRange = 48.0;
    struct Ev { int tick, order; std::vector<uint8_t> b; };
    std::vector<Ev> ev;
    auto add = [&] (int tick, int order, std::initializer_list<uint8_t> b) { ev.push_back ({ tick, order, std::vector<uint8_t> (b) }); };
    const int usq = (int) std::lround (60000000.0 / std::max (20.0, std::min (300.0, P.bpm)));
    add (0, 0, { 0xFF, 0x51, 0x03, (uint8_t) (usq >> 16), (uint8_t) (usq >> 8), (uint8_t) usq });
    add (0, 0, { 0xFF, 0x58, 0x04, 4, 2, 24, 8 });
    {
        const size_t len = std::min<size_t> (P.title.size(), 100);
        std::vector<uint8_t> name { 0xFF, 0x03, (uint8_t) len };
        for (size_t i = 0; i < len; ++i) name.push_back ((uint8_t) P.title[i]);
        ev.push_back ({ 0, 0, name });
    }
    const double refSemis = referenceSemis (P);
    const bool e53 = P.edo == Edo::E53 || nonStandardReference (P);   // a bend per note: the commas, or the reference offset
    if (e53)
    {   // MPE: lower zone, members 2..16, bend range 48 on every member (the same set-up as the SEQ clip)
        auto cc = [&] (int ch, int c, int v) { add (0, 1, { (uint8_t) (0xB0 | (ch - 1)), (uint8_t) c, (uint8_t) v }); };
        cc (1, 101, 0); cc (1, 100, 6); cc (1, 6, 15);
        for (int c = 2; c <= 16; ++c) { cc (c, 101, 0); cc (c, 100, 0); cc (c, 6, (int) kRange); cc (c, 38, 0); cc (c, 101, 127); cc (c, 100, 127); }
    }
    std::array<int, 17> freeAt; freeAt.fill (-1);
    int rr = 0, lastTick = 0;
    auto notes = P.q;
    std::stable_sort (notes.begin(), notes.end(), [] (const QNote& a, const QNote& b) { return std::tie (a.on, a.pitch) < std::tie (b.on, b.pitch); });
    for (auto& n : notes)
    {
        const double pitch = idToPitch (n.pitch, P.edo) + refSemis;   // sounding pitch: the reference moves every note
        const int key = (int) std::floor (pitch + 0.5);
        if (key < 0 || key > 127) continue;
        const int a = n.on * kPerUnit, b = std::max (a + 1, (n.on + n.dur) * kPerUnit);
        const uint8_t vel = (uint8_t) std::max (1, std::min (127, n.vel));
        int ch = 1;
        if (e53)
        {
            int chosen = -1;
            for (int i = 0; i < 15 && chosen < 0; ++i) { const int c = 2 + (rr + i) % 15; if (freeAt[(size_t) c] <= a) chosen = c; }
            if (chosen < 0) { chosen = 2; for (int c = 3; c <= 16; ++c) if (freeAt[(size_t) c] < freeAt[(size_t) chosen]) chosen = c; }
            rr = (chosen - 2 + 1) % 15;
            freeAt[(size_t) chosen] = b + 1;
            ch = chosen;
            const int bend = std::max (0, std::min (16383, 8192 + (int) std::lround ((pitch - key) / kRange * 8192.0)));
            add (a, 3, { (uint8_t) (0xE0 | (ch - 1)), (uint8_t) (bend & 0x7f), (uint8_t) (bend >> 7) });
        }
        add (a, 4, { (uint8_t) (0x90 | (ch - 1)), (uint8_t) key, vel });
        add (b, 2, { (uint8_t) (0x80 | (ch - 1)), (uint8_t) key, 0 });
        lastTick = std::max (lastTick, b);
    }
    std::stable_sort (ev.begin(), ev.end(), [] (const Ev& x, const Ev& y) { return std::tie (x.tick, x.order) < std::tie (y.tick, y.order); });
    std::vector<uint8_t> trk;
    int prev = 0;
    for (auto& e : ev) { putVlq (trk, (uint32_t) (e.tick - prev)); prev = e.tick; trk.insert (trk.end(), e.b.begin(), e.b.end()); }
    putVlq (trk, (uint32_t) std::max (0, lastTick - prev));
    trk.push_back (0xFF); trk.push_back (0x2F); trk.push_back (0x00);
    std::vector<uint8_t> f { 'M', 'T', 'h', 'd' };
    put32 (f, 6); f.push_back (0); f.push_back (0); f.push_back (0); f.push_back (1); f.push_back ((uint8_t) (kPpq >> 8)); f.push_back ((uint8_t) kPpq);
    f.push_back ('M'); f.push_back ('T'); f.push_back ('r'); f.push_back ('k');
    put32 (f, (uint32_t) trk.size());
    f.insert (f.end(), trk.begin(), trk.end());
    return f;
}
} // namespace svlscore
