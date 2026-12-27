/*  score_check: the SCORE layer (Source/engine/score, Source/plugin/score) without a host.

        score_check [outdir] [repo]      (default outdir: out/score, repo: the current folder)

    1 KALEM parity: tests/fixtures/score/cases_12edo.txt through the port == KALEM's own output (golden_kalem_12edo.txt, made by
      tools/score_golden_kalem.sh from KALEM's sources): quantised notes, key, measures, every event (value, dots, triplet, ties, spelling).
    2 Makam phrases (Ussak, Hicaz, Rast on the built-in 53-comma tunings): key -> tuning table -> 53-EDO step, letter, comma accidental.
    3 MusicXML: re-parsed, every <alter> equals commas x 1200/53 ct within 0.01 semitone and every note maps back to its step.
    4 SEQ patterns: a 16-step 1/16 pattern = 1 bar with the expected onsets; a 7-step 1/4 pattern = 7 bars with one tie across a barline.
    5 MIDI: re-read with juce::MidiFile: note count, MPE bends land the notes on their commas.
    6 LIVE's take: written only while REC is on (owner 20 Dec 2026), never from PLAY; OVERDUB; velocities, commas, A4; in a DAW.
    7 The room: its pages and FOLLOW, REC's keys, scrolling, the export keys write both files, snapshots (PNGs in the out folder).
    8 Beams sit at their heads. 9 The reference pitch. 10 Every exported .musicxml validates against the MusicXML 4.0 schema.
*/
#include <JuceHeader.h>
#include "score/ScoreRoom.h"
#include "Ui.h"
#include "PluginProcessor.h"
#include "tuning/TuningBuiltin.h"
#include <cstdio>
#include <fstream>
#include <sstream>

using namespace svlscore;

namespace
{
int gPass = 0, gFail = 0;
void check (bool ok, const std::string& what)
{
    std::printf ("[%s] %s\n", ok ? "PASS" : "FAIL", what.c_str());
    std::fflush (stdout);
    ok ? ++gPass : ++gFail;
}

jflab::Tuning tuningOf (const char* id) { jflab::Tuning t; jflab::builtin::find (id, t); return t; }

struct Want { int key; char step; int commas; int oct; };

// a phrase of MIDI keys under a tuning: every key must land on the expected 53-EDO step and be written as expected.
// The expected step is computed from the AEU comma positions of the table (C 0, D 9, E 18, F 22, G 31, A 40, B 48 / 49 ...), not by the code under test.
void phrase (const char* tun, const std::vector<Want>& w, const std::vector<int>& absStep)
{
    const auto t = tuningOf (tun);
    const auto table = t.table();
    bool allOk = true;
    std::string bad;
    for (size_t i = 0; i < w.size(); ++i)
    {
        const double pitch = table[(size_t) w[i].key];
        const int id = pitchToStep53 (pitch);
        const auto sp = spell (id, Edo::E53, false);
        const bool ok = id == absStep[i] && sp.step == w[i].step && sp.acc == w[i].commas && sp.octave == w[i].oct
                        && std::abs (centsFromStep (pitch)) < 0.01;
        if (! ok)
        {
            allOk = false;
            char b[160]; std::snprintf (b, sizeof b, " [key %d: step %d (want %d) %c%+d@%d (want %c%+d@%d), off %.3f ct]", w[i].key, id, absStep[i], sp.step, sp.acc, sp.octave, w[i].step, w[i].commas, w[i].oct, centsFromStep (pitch));
            bad += b;
        }
    }
    check (allOk, std::string (tun) + " phrase: " + std::to_string (w.size()) + " notes on the expected 53-EDO steps with the expected accidentals" + bad);
}

// 12-equal dump, identical to tools/score_golden_kalem.cpp
std::string dump12 (const std::string& name, const std::vector<InNote>& notes)
{
    const auto q = quantise (notes, Edo::E12);
    const auto key = estimateKey (notes);
    const auto L = layoutScore (q, Edo::E12, key, false);     // KALEM's order of rests
    std::ostringstream o;
    char buf[200];
    o << "case " << name << "\n";
    for (auto& d : q) { std::snprintf (buf, sizeof buf, "q %d %d %d\n", d.on, d.dur, d.pitch); o << buf; }
    std::snprintf (buf, sizeof buf, "key %d %d fifths %d measures %d flats %d\n", key.tonic, key.minor ? 1 : 0, L.fifths, L.nMeasures, L.flats ? 1 : 0);
    o << buf;
    for (size_t vi = 0; vi < L.voices.size(); ++vi)
        for (int m = 0; m < L.nMeasures; ++m)
            for (auto& e : L.voices[vi][(size_t) m])
            {
                std::snprintf (buf, sizeof buf, "e v%zu m%d t%d %s d%d tr%d ts%d te%d :", vi, m, e.t, e.v->type, e.v->dots, e.v->triplet ? 1 : 0, e.tieStart ? 1 : 0, e.tieStop ? 1 : 0);
                o << buf;
                if (e.pitches.empty()) o << " rest";
                for (int id : e.pitches) { const auto s = spell (id, Edo::E12, L.flats); std::snprintf (buf, sizeof buf, " %c%d@%d", s.step, s.acc, s.octave); o << buf; }
                o << "\n";
            }
    return o.str();
}

struct XmlNote { char step = 'C'; double alter = 0; int octave = 4; bool rest = false, chord = false, tieStart = false, tieStop = false; int duration = 0; };
std::vector<XmlNote> parseXml (const std::string& x)
{
    std::vector<XmlNote> out;
    size_t pos = 0;
    auto tag = [] (const std::string& s, const char* t, std::string& v) -> bool
    {
        const std::string o = std::string ("<") + t + ">", c = std::string ("</") + t + ">";
        const auto a = s.find (o); if (a == std::string::npos) return false;
        const auto b = s.find (c, a); if (b == std::string::npos) return false;
        v = s.substr (a + o.size(), b - a - o.size()); return true;
    };
    while ((pos = x.find ("<note>", pos)) != std::string::npos)
    {
        const auto e = x.find ("</note>", pos);
        const auto s = x.substr (pos, e - pos);
        XmlNote n; std::string v;
        n.rest = s.find ("<rest/>") != std::string::npos; n.chord = s.find ("<chord/>") != std::string::npos;
        n.tieStart = s.find ("<tie type=\"start\"/>") != std::string::npos; n.tieStop = s.find ("<tie type=\"stop\"/>") != std::string::npos;
        if (tag (s, "step", v)) n.step = v[0];
        if (tag (s, "alter", v)) n.alter = std::stod (v);
        if (tag (s, "octave", v)) n.octave = std::stoi (v);
        if (tag (s, "duration", v)) n.duration = std::stoi (v);
        out.push_back (n);
        pos = e;
    }
    return out;
}

int natPos (char s) { switch (s) { case 'C': return 0; case 'D': return 9; case 'E': return 18; case 'F': return 22; case 'G': return 31; case 'A': return 40; default: return 49; } }

void snap (juce::Component& c, const juce::File& f, float scale)
{
    const auto img = c.createComponentSnapshot (c.getLocalBounds(), true, scale);
    f.deleteFile();
    juce::FileOutputStream os (f);
    juce::PNGImageFormat().writeImageToStream (img, os);
    std::printf ("  wrote %s (%d x %d)\n", f.getFullPathName().toRawUTF8(), img.getWidth(), img.getHeight());
}

// the plug-in with a pair of hands: without a host (the Standalone) or in a DAW whose transport the check moves
struct Host : juce::AudioPlayHead
{
    double bpm = 120, ppq = 0; bool playing = false;
    juce::Optional<PositionInfo> getPosition() const override { PositionInfo i; i.setBpm (bpm); i.setPpqPosition (ppq); i.setIsPlaying (playing); return i; }
};
struct Player
{
    JingFangProcessor p; Host host; const bool inHost; juce::AudioBuffer<float> buf { 2, 256 }; int voices = 0;
    explicit Player (bool daw) : inHost (daw)
    {
        if (daw) p.setPlayHead (&host);
        p.setRateAndBufferSizeDetails (48000, 256); p.prepareToPlay (48000, 256);
        work();
    }
    ~Player() { p.setPlayHead (nullptr); }
    void block (juce::MidiBuffer m = {})
    {
        p.processBlock (buf, m);
        voices = juce::jmax (voices, p.live().voices);
        if (inHost && host.playing) host.ppq += 256.0 / 48000.0 * host.bpm / 60.0;
    }
    void work() { block(); p.runMessageWorkForTest(); }
    void beats (double b) { for (int n = (int) std::ceil (b * 0.5 * 48000.0 / 256.0); --n >= 0;) block(); p.runMessageWorkForTest(); }   // at 120 BPM
    void down (int k, int vel = 100) { juce::MidiBuffer m; m.addEvent (juce::MidiMessage::noteOn (1, k, (juce::uint8) vel), 0); block (m); }
    void up (int k) { juce::MidiBuffer m; m.addEvent (juce::MidiMessage::noteOff (1, k), 0); block (m); }
    void key (int k, int vel = 100, double held = 0.4, double rest = 0.1) { down (k, vel); beats (held); up (k); beats (rest); }
    void set (const char* id, float plain) { jfui::setParamGesture (p.apvts.getParameter (id), plain); work(); }
    void play (bool on) { if (on) set ("seq.on", 1); set ("seq.mode", on ? 1.0f : 0.0f); if (! on) set ("seq.on", 0); }   // the SEQ room's PLAY key without a host
    void tune (const char* a, const char* b = nullptr, float morph = 0)
    { auto st = p.labState(); st.a = tuningOf (a); if (b) st.b = tuningOf (b); st.morph = morph; st.on = true; p.setLabState (st); work(); beats (0.1); }
    std::vector<InNote> take() { p.runMessageWorkForTest(); return p.scoreLive.snapshot (p.scoreNowBeat(), p.tempoBpm()).notes; }
};
std::string n (size_t v) { return std::to_string (v); }

// a Ussak SEQ: 16 steps, 1/16, a melodic line; two steps one comma high (ROW high), one low, a gap
svl::ParamSet ussakSeq()
{
    using namespace svl;
    ParamSet ps;
    ps[SEQ_ON] = 1; ps[SEQ_RATE] = 3; ps[SEQ_LEN] = 16; ps[SEQ_MODE] = 1;
    ps[ROW_UP] = 1; ps[ROW_DOWN] = 1; ps[TUNE_EDO] = 53;
    const int notes[16] = { 9, 11, 12, 14, 12, 11, 9, 7, 9, 11, 12, 16, 14, 12, 11, 9 };   // keys above C4: A B C D C B A G A B C E D C B A
    for (int s = 0; s < 16; ++s)
    {
        ps[stepParam (s, S_ON)] = 1; ps[stepParam (s, S_NOTE)] = (float) notes[s]; ps[stepParam (s, S_ROW)] = 1;
        ps[stepParam (s, S_VEL)] = 0.8f; ps[stepParam (s, S_GATE)] = 0.6f;
    }
    ps[stepParam (3, S_ON)] = 0; ps[stepParam (7, S_ON)] = 0; ps[stepParam (11, S_ON)] = 0;
    ps[stepParam (2, S_ROW)] = 2; ps[stepParam (10, S_ROW)] = 2; ps[stepParam (9, S_ROW)] = 0;
    return ps;
}
} // namespace

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI gui;
    const auto cwd = juce::File::getCurrentWorkingDirectory();
    const auto out = argc > 1 ? cwd.getChildFile (argv[1]) : cwd.getChildFile ("out/score");
    const auto repo = argc > 2 ? cwd.getChildFile (argv[2]) : cwd;
    out.createDirectory();

    // ------------------------------------------------------------------ 1 KALEM parity (12-equal)
    {
        const auto cases = repo.getChildFile ("tests/fixtures/score/cases_12edo.txt").loadFileAsString().toStdString();
        const auto golden = repo.getChildFile ("tests/fixtures/score/golden_kalem_12edo.txt").loadFileAsString().toStdString();
        std::istringstream in (cases);
        std::string line, name, mine;
        std::vector<InNote> notes;
        bool open = false;
        int nCases = 0;
        while (std::getline (in, line))
        {
            std::istringstream s (line); std::string w; s >> w;
            if (w == "case") { if (open) { mine += dump12 (name, notes); ++nCases; } notes.clear(); s >> name; open = true; }
            else if (w == "n") { double st, du, m; int v; s >> st >> du >> m >> v; InNote n; n.start = st; n.dur = du; n.pitch = m; n.vel = v; notes.push_back (n); }
        }
        if (open) { mine += dump12 (name, notes); ++nCases; }
        check (! golden.empty() && nCases >= 9, "KALEM parity: " + std::to_string (nCases) + " cases and the golden file are there");
        size_t gl = 0, ml = 0;
        { std::istringstream a (golden), b (mine); std::string x; while (std::getline (a, x)) ++gl; while (std::getline (b, x)) ++ml; }
        std::string firstDiff;
        {
            std::istringstream a (golden), b (mine); std::string x, y; int n = 0;
            while (true)
            {
                const bool ga = (bool) std::getline (a, x), gb = (bool) std::getline (b, y);
                ++n;
                if (! ga && ! gb) break;
                if (! ga || ! gb || x != y) { firstDiff = "line " + std::to_string (n) + ": KALEM '" + (ga ? x : "<end>") + "' port '" + (gb ? y : "<end>") + "'"; break; }
            }
        }
        check (mine == golden, "12-equal notation identical to KALEM's: " + std::to_string (ml) + " lines vs " + std::to_string (gl) + (firstDiff.empty() ? "" : " " + firstDiff));
    }

    // ------------------------------------------------------------------ 1b rests in the order they are read (2.0): finish the beat, whole beats, the start of the last one
    {
        auto rests = [] (int start, int end)                    // a note up to `start`, silence up to `end`, then a note (12 units = a quarter)
        {
            std::vector<QNote> q;
            if (start > 0) q.push_back ({ 0, start, 60, 90 });
            q.push_back ({ end, 12, 62, 90 });
            const auto L = layoutScore (q, Edo::E12, {});
            std::vector<Event> r;
            for (auto& m : L.voices[0]) for (auto& e : m) if (e.pitches.empty() && e.t < end) r.push_back (e);
            return r;
        };
        auto said = [&] (int start, int end) { std::string s; for (auto& e : rests (start, end)) s += (s.empty() ? "" : " ") + std::string (e.v->type) + (e.v->dots ? "." : ""); return s; };
        const std::pair<std::string, std::string> asked[] = {
            { said (3, 72), "16th eighth quarter half half" }, { said (12, 48), "quarter half" }, { said (0, 48), "whole" }, { said (0, 36), "half quarter" },
            { said (36, 45), "eighth 16th" }, { said (6, 12), "eighth" }, { said (9, 24), "16th quarter" }, { said (15, 21), "16th 16th" }, { said (24, 96), "half whole" } };
        std::string bad; for (auto& [got, wanted] : asked) if (got != wanted) bad += " [" + got + ", wanted " + wanted + "]";
        check (bad.empty(), "rests as they are read: a bar and a half of silence after a 16th is " + said (3, 72) + bad);
        int cases = 0, wrong = 0;
        for (int a = 0; a <= 96; a += 3) for (int b = a + 3; b <= 144; b += 3)
        {
            int at = a; ++cases; bool ok = true;
            for (auto& e : rests (a, b))
            {
                const int u = e.v->units, beat = e.t % 12, bar = e.t % 48;
                ok = ok && e.t == at && e.v->dots == 0 && ! e.v->triplet && (beat + u <= 12 || beat == 0) && (u != 24 || bar % 24 == 0) && (u != 48 || bar == 0);
                at += u;
            }
            if (! ok || at != b) ++wrong;
        }
        check (wrong == 0, "rests: " + std::to_string (cases) + " silences of a 16th to three bars, " + std::to_string (wrong) + " with a hole, a dot, a rest across a beat or a half rest off beats 1 and 3");
        const auto L = layoutScore ({ { 0, 4, 60, 90 }, { 4, 4, 62, 90 }, { 12, 12, 64, 90 } }, Edo::E12, {});
        std::string tr; for (auto& e : L.voices[0][0]) if (e.pitches.empty() && e.t < 12) tr += std::string (e.v->type) + (e.v->triplet ? " (triplet)" : "");
        check (tr == "eighth (triplet)", "rests: the last third of a triplet beat is an " + tr);
    }

    // ------------------------------------------------------------------ 2 makam phrases
    // absolute steps: 212 (C4) + 53 x (oct - 4) + commas of the perde (A4 = 252)
    phrase ("ussak", { { 69, 'A', 0, 4 }, { 71, 'B', -1, 4 }, { 72, 'C', 0, 5 }, { 74, 'D', 0, 5 }, { 76, 'E', 0, 5 }, { 77, 'F', 0, 5 }, { 76, 'E', 0, 5 }, { 74, 'D', 0, 5 }, { 72, 'C', 0, 5 }, { 71, 'B', -1, 4 }, { 69, 'A', 0, 4 } },
            { 252, 260, 265, 274, 283, 287, 283, 274, 265, 260, 252 });
    phrase ("hicaz", { { 69, 'A', 0, 4 }, { 70, 'B', -4, 4 }, { 73, 'C', 4, 5 }, { 74, 'D', 0, 5 }, { 76, 'E', 0, 5 }, { 77, 'F', 0, 5 }, { 78, 'F', 4, 5 }, { 79, 'G', 0, 5 }, { 81, 'A', 0, 5 } },
            { 252, 257, 269, 274, 283, 287, 291, 296, 305 });
    phrase ("rast", { { 67, 'G', 0, 4 }, { 69, 'A', 0, 4 }, { 71, 'B', -1, 4 }, { 72, 'C', 0, 5 }, { 74, 'D', 0, 5 }, { 76, 'E', 0, 5 }, { 78, 'F', 4, 5 }, { 79, 'G', 0, 5 } },
            { 243, 252, 260, 265, 274, 283, 291, 296 });
    {   // the comma signs: every step 0..52 above C has a letter, a sign and a residual that add up to the step
    bool all = true; std::string bad;
        for (int pc = 0; pc < 53; ++pc)
        {
            const auto sp = spell (4 * 53 + pc, Edo::E53, false);
            const auto gl = accGlyph (sp.acc);
            const int oct = sp.octave - 4;
            if (natPos (sp.step) + sp.acc + 53 * oct != pc || gl.kind + gl.residual != sp.acc || std::abs (sp.acc) > 9 || std::abs (gl.residual) > 1) { all = false; bad += " " + std::to_string (pc); }
        }
        check (all, "all 53 steps of an octave: letter + commas = step, sign + residual = commas, |commas| <= 9, residual <= 1" + bad);
        const int signs[10] = { 1, 4, 5, 8, 9, -1, -4, -5, -8, -9 };
        bool ok = true;
        for (int k : signs) { const auto g = accGlyph (k); ok = ok && g.kind == k && g.residual == 0; }
        check (ok, "AEU signs 1 / 4 / 5 / 8 / 9 commas, sharp and flat, map to themselves (no residual)");
    }

    // ------------------------------------------------------------------ 3 MusicXML
    {
        const auto t = tuningOf ("hicaz");
        const auto table = t.table();
        std::vector<InNote> notes;
        const int keys[] = { 69, 70, 73, 74, 76, 77, 78, 79, 81, 79, 78, 77, 76, 74, 73, 70 };
        for (int i = 0; i < 16; ++i) { InNote n; n.start = i * 0.5; n.dur = 0.5; n.pitch = table[(size_t) keys[i]]; notes.push_back (n); }
        const auto P = makePiece (notes, 100, Edo::E53, "test", "Hicaz (53)");
        const auto xml = musicXml (P);
        const auto parsed = parseXml (xml);
        int noteCount = 0, alterBad = 0, idBad = 0;
        std::vector<int> ids;
        for (auto& q : P.q) ids.push_back (q.pitch);
        std::sort (ids.begin(), ids.end());
        std::vector<int> back;
        for (auto& n : parsed)
        {
            if (n.rest) continue;
            ++noteCount;
            const double commas = n.alter * 53.0 / 12.0;
            if (std::abs (n.alter - std::round (commas) * 12.0 / 53.0) > 0.01 || std::abs (n.alter) > 9.0 * 12.0 / 53.0 + 0.01) ++alterBad;
            back.push_back (4 * 53 + natPos (n.step) + (int) std::lround (commas) + 53 * (n.octave - 4));
        }
        std::sort (back.begin(), back.end());
        idBad = back == ids ? 0 : 1;
        bool hasDecimal = xml.find ("<alter>-0.9057</alter>") != std::string::npos && xml.find ("<alter>0.9057</alter>") != std::string::npos;
        check (noteCount == 16 && alterBad == 0, "MusicXML re-parse: " + std::to_string (noteCount) + " notes, every <alter> = commas x 1200/53 ct within 0.01 semitone (bad " + std::to_string (alterBad) + ")");
        check (idBad == 0, "MusicXML re-parse: every (step, alter, octave) maps back to the note's 53-EDO step");
        check (hasDecimal, "MusicXML: 4 commas written as <alter>0.9057</alter> / -0.9057 (decimal semitones)");
        check (xml.find ("<fifths>0</fifths>") != std::string::npos && xml.find ("53-EDO") != std::string::npos, "MusicXML: no key signature for a makam piece, tuning named in a direction");
        // 12-equal file: integer alters, as KALEM's
        std::vector<InNote> eq; for (int i = 0; i < 4; ++i) { InNote n; n.start = i; n.dur = 1; n.pitch = 61 + 2 * i + (i >= 2 ? 1 : 0); eq.push_back (n); }
        const auto x12 = musicXml (makePiece (eq, 120, Edo::E12, "eq"));
        check (x12.find ("<alter>1</alter>") != std::string::npos || x12.find ("<alter>-1</alter>") != std::string::npos, "MusicXML 12-equal: integer <alter> for sharps / flats");
        const auto f = out.getChildFile ("hicaz_phrase.musicxml"); f.replaceWithText (xml);
        const auto m = out.getChildFile ("hicaz_phrase.mid"); { const auto b = midiFile (P); m.replaceWithData (b.data(), b.size()); }
        std::printf ("  wrote %s, %s\n", f.getFullPathName().toRawUTF8(), m.getFullPathName().toRawUTF8());
    }

    // ------------------------------------------------------------------ 4 SEQ patterns
    const auto ussak = tuningOf ("ussak");
    {
        const auto ps = ussakSeq();
        const auto f = feed::fromParams (ps, ussak, 120, feed::Kind::seq);
        check (feed::patternBars (ps) == 1 && std::abs (f.lengthBeats - 4.0) < 1e-9, "SEQ 16 steps x 1/16: one bar (4 beats)");
        check (f.notes.size() == 13, "SEQ: 13 notes from 16 steps with 3 off (got " + std::to_string (f.notes.size()) + ")");
        const auto P = makePiece (f.notes, 120, feed::chooseEdo (f.notes, ussak), "seq", "Ussak (53)");
        bool onsets = true;
        { int idx = 0; for (int s = 0; s < 16; ++s) { if (s == 3 || s == 7 || s == 11) continue; onsets = onsets && idx < (int) P.q.size() && P.q[(size_t) idx].on == s * 3; ++idx; } }
        int ties = 0, notesInLayout = 0;
        for (auto& v : P.layout.voices) for (auto& m : v) for (auto& e : m) { ties += e.tieStart ? 1 : 0; notesInLayout += e.pitches.empty() ? 0 : 1; }
        check (P.edo == Edo::E53 && P.layout.nMeasures == 1 && P.layout.voices.size() == 1 && onsets && ties == 0 && notesInLayout == 13,
               "SEQ score: 53-EDO, 1 bar, 1 voice, onsets on the 16th grid (3 units apart), no ties, 13 notes");
        // the written pitches: step 2 (ROW high) = C + 1 comma, step 9 (ROW low) = B(48) -1 -> B -2 commas ... check two by value
        const auto idOf = [&] (int onUnits) { for (auto& q : P.q) if (q.on == onUnits) return q.pitch; return -1; };
        check (idOf (0) == 252 && idOf (3) == 260 && idOf (6) == 266, "SEQ pitches: A4 = step 252, B (segah) = 260, C + 1 comma (ROW high) = 266");
        const auto st = ui::Sheet (P).stats();
        check (st.accidentals >= 3 && st.heads == 13, "SEQ sheet: 13 heads, " + std::to_string (st.accidentals) + " accidentals");
    }
    {   // 7 steps of 1/4: 28 beats = 7 bars (4 cycles); step 4 holds 2 beats into a note on step 6 across the barline at beat 4
        using namespace svl;
        ParamSet ps;
        ps[SEQ_ON] = 1; ps[SEQ_RATE] = 0; ps[SEQ_LEN] = 7; ps[SEQ_MODE] = 1; ps[TUNE_EDO] = 53;
        for (int s = 0; s < 16; ++s) { ps[stepParam (s, S_ON)] = 1; ps[stepParam (s, S_NOTE)] = 0; ps[stepParam (s, S_VEL)] = 0.8f; ps[stepParam (s, S_GATE)] = 0.5f; }
        ps[stepParam (3, S_GATE)] = 2.0f; ps[stepParam (4, S_ON)] = 0;
        for (int s = 0; s < 7; ++s) ps[stepParam (s, S_NOTE)] = (float) (7 + s);
        const auto f = feed::fromParams (ps, ussak, 120, feed::Kind::seq);
        const auto P = makePiece (f.notes, 120, Edo::E53, "tie", "Ussak (53)");
        int tieStart = 0, tieStop = 0, tieBar = -1;
        for (size_t v = 0; v < P.layout.voices.size(); ++v)
            for (int m = 0; m < P.layout.nMeasures; ++m)
                for (auto& e : P.layout.voices[v][(size_t) m]) { if (e.tieStart) { ++tieStart; tieBar = m; } if (e.tieStop) ++tieStop; }
        check (feed::patternBars (ps) == 7 && P.layout.nMeasures == 7, "SEQ 7 steps x 1/4: 7 bars (" + std::to_string (P.layout.nMeasures) + ")");
        check (tieStart == 1 && tieStop == 1 && tieBar == 0, "SEQ tie: one note held across the barline (start in bar 1, stop in bar 2): starts " + std::to_string (tieStart) + " stops " + std::to_string (tieStop));
    }

    // ------------------------------------------------------------------ 5 MIDI
    {
        const auto ps = ussakSeq();
        const auto f = feed::fromParams (ps, ussak, 120, feed::Kind::seq);
        const auto P = makePiece (f.notes, 120, Edo::E53, "midi", "Ussak (53)");
        const auto bytes = midiFile (P);
        juce::MemoryInputStream is (bytes.data(), bytes.size(), false);
        juce::MidiFile mf;
        const bool read = mf.readFrom (is);
        int ons = 0, bendBad = 0, bends = 0;
        if (read && mf.getNumTracks() == 1)
        {
            auto* tr = mf.getTrack (0);
            std::map<int, int> lastBend;
            for (int i = 0; i < tr->getNumEvents(); ++i)
            {
                const auto& m = tr->getEventPointer (i)->message;
                if (m.isPitchWheel()) { lastBend[m.getChannel()] = m.getPitchWheelValue(); ++bends; }
                if (m.isNoteOn())
                {
                    ++ons;
                    // key + bend must be the exact pitch of one of the quantised notes
                    const double pitch = m.getNoteNumber() + (lastBend[m.getChannel()] - 8192) / 8192.0 * 48.0;
                    bool hit = false;
                    for (auto& q : P.q) hit = hit || std::abs (idToPitch (q.pitch, Edo::E53) - pitch) < 0.01;
                    if (! hit) ++bendBad;
                }
            }
        }
        check (read && ons == 13 && bends == 13 && bendBad == 0, "MIDI clip re-read: 13 note-ons, 13 pitch bends, every key + bend within 0.01 semitone of its comma (bad " + std::to_string (bendBad) + ")");
    }

    // ------------------------------------------------------------------ 6 LIVE's take
    // owner 20 Dec 2026: "score panelinin çalınan herşeyi üst üste kaydettiğini görüyorum her tıklamayı her oynatmayı"
    jflab::Lab::setUnlockedForTests (true);
    {
        Player s (false);
        const bool offAtStart = ! s.p.scoreArmed();
        s.key (60); s.key (64);
        s.p.uiNoteOn (67, -1, 0.8f); s.beats (0.4); s.p.uiNoteOff (67, -1); s.beats (0.2);
        const int handVoices = s.voices; s.voices = 0;
        s.play (true); s.beats (6); s.play (false); s.beats (1);
        const auto off = s.take().size();
        check (offAtStart && off == 0 && handVoices > 0 && s.voices > 0,
               "REC off (as the plug-in opens): two keys, a key on the panel and 6 beats of PLAY sound and write " + n (off) + " notes (0 wanted)");

        s.p.scoreArm (true, false);
        s.key (60, 30); s.key (64, 120);
        const auto t1 = s.take();
        check (t1.size() == 2 && t1[0].vel == 30 && t1[1].vel == 120 && std::abs (t1[0].pitch - 60) < 0.01 && std::abs (t1[1].pitch - 64) < 0.01 && std::abs (t1[1].start - t1[0].start - 0.5) < 0.05,
               "REC on: keys 60 and 64 at velocity 30 and 120 are written as played, half a beat apart (" + n (t1.size()) + " notes)");
        s.voices = 0;
        s.play (true); s.beats (6);
        const auto t2 = s.take().size();
        const int playVoices = s.voices;
        s.key (84);                                             // a key over the running pattern is the player's
        const auto t3 = s.take();
        s.play (false); s.beats (1);
        check (t2 == 2 && playVoices > 0 && t3.size() == 3 && std::abs (t3.back().pitch - 84) < 0.01,
               "REC on: 6 beats of PLAY write nothing (" + n (t2) + " notes stay), a key played over it is written (" + n (t3.size()) + ")");
        s.p.scoreArm (false, false);
        s.key (71);
        const auto kept = s.take().size();
        s.p.scoreArm (true, false); s.key (72);
        const auto fresh = s.take().size();
        s.p.scoreArm (false, false); s.p.scoreArm (true, true); s.key (74);
        const auto over = s.take().size();
        s.p.scoreClear();
        const auto none = s.take().size();
        s.key (76);
        const auto after = s.take().size();
        check (kept == 3 && fresh == 1 && over == 2 && none == 0 && after == 1,
               "REC off keeps the take and writes no more (" + n (kept) + "), a new REC starts a new one (" + n (fresh) + "), with OVERDUB it plays on top (" + n (over)
               + "), CLEAR empties it (" + n (none) + ") and REC goes on (" + n (after) + ")");
        // a quick tap: down and up inside one block (a pad, a large buffer). It sounds, so it is written (22 Dec: the tap looked at the keys held at a block's end
        // and missed it); the same key struck again inside a block is a second note
        s.p.scoreClear(); s.voices = 0;
        auto tap = [&] (std::vector<std::pair<int, int>> onsAndOffs, int key, int vel)
        {
            juce::MidiBuffer m;
            for (auto [on, off] : onsAndOffs) { m.addEvent (juce::MidiMessage::noteOn (1, key, (juce::uint8) vel), on); if (off >= 0) m.addEvent (juce::MidiMessage::noteOff (1, key), off); }
            s.block (m);
        };
        tap ({ { 20, 200 } }, 67, 90); s.beats (0.5);
        const auto quick = s.take(); const int quickVoices = s.voices;
        s.p.uiNoteOn (62, -1, 0.8f); s.p.uiNoteOff (62, -1); s.beats (0.5);
        const auto quick2 = s.take();
        s.down (72); s.beats (0.5); { juce::MidiBuffer m; m.addEvent (juce::MidiMessage::noteOff (1, 72), 40); m.addEvent (juce::MidiMessage::noteOn (1, 72, (juce::uint8) 80), 90); s.block (m); } s.beats (0.5); s.up (72); s.beats (0.3);
        const auto again = s.take();
        check (quickVoices > 0 && quick.size() == 1 && std::abs (quick[0].pitch - 67) < 0.01 && quick[0].vel == 90 && quick2.size() == 2 && std::abs (quick2[1].pitch - 62) < 0.01 && again.size() == 4,
               "REC on: a tap that starts and ends inside one block is written (" + n (quick.size()) + " by MIDI, " + n (quick2.size() - juce::jmin (quick2.size(), quick.size())) + " on the panel), a key struck again inside a block is a second note ("
               + n (again.size() - juce::jmin (again.size(), quick2.size())) + ")");
        // the pattern a held key drives is played by the player: written
        s.p.scoreClear(); s.set ("seq.on", 1);
        s.down (60); s.beats (4); s.up (60); s.beats (1);
        const auto hold = s.take().size();
        s.set ("seq.on", 0); s.p.scoreClear(); s.set ("arp.on", 1);
        s.down (60); s.down (64); s.down (67); s.beats (2); s.up (60); s.up (64); s.up (67); s.beats (1);
        const auto arp = s.take().size();
        s.set ("arp.on", 0);
        check (hold >= 4 && arp >= 4, "REC on: a held key's sequence (" + n (hold) + " notes in 4 beats) and held keys' arpeggio (" + n (arp) + " in 2) are written");

        // commas, a morph and the reference
        s.p.scoreClear(); s.tune ("ussak");
        s.key (71);
        const auto u = s.take();
        const double seg = 71.0;   // owner 27 Dec 2026: the Lab is a guide, B sounds and is written at the piano's B
        check (u.size() == 1 && std::abs (u[0].pitch - seg) < 0.01 && s.p.scoreMemory.liveScale.name == tuningOf ("ussak").name,
               "Ussak (a guide): B is written at the piano's B " + std::to_string (u.empty() ? 0.0 : u[0].pitch).substr (0, 7) + " (table " + std::to_string (seg).substr (0, 7) + "), the take names the tuning (" + s.p.scoreMemory.liveScale.name + ")");
        s.p.scoreClear(); s.tune ("ussak", "hicaz", 0.5f);
        s.key (73);
        const auto mo = s.take();
        const double half = 73.0;   // a guide: the key's piano pitch
        check (mo.size() == 1 && std::abs (mo[0].pitch - s.p.scoreMemory.liveScale.table[73]) < 0.01 && std::abs (mo[0].pitch - half) < 0.02 && s.p.scoreMemory.liveScale.name.find ("50 %") != std::string::npos,
               "MORPH half way (a guide): C# is written where it sounds, " + std::to_string (mo.empty() ? 0.0 : mo[0].pitch).substr (0, 7) + " (the piano's C#: " + std::to_string (half).substr (0, 7) + "), named " + s.p.scoreMemory.liveScale.name);
        { auto st = s.p.labState(); st.on = false; st.morph = 0; s.p.setLabState (st); s.work(); }
        s.set ("tuning.reference", 432); s.p.scoreClear();
        s.key (69);
        const auto r = s.take();
        check (r.size() == 1 && std::abs (r[0].pitch - 69) < 0.01 && std::abs (s.p.scoreMemory.liveReference - 432) < 1.0e-6, "A4 = 432: the key A is written as A, the take carries 432 Hz");
        juce::MemoryBlock mb; s.p.getStateInformation (mb);
        JingFangProcessor fresh2; fresh2.setStateInformation (mb.getData(), (int) mb.getSize());
        check (s.p.scoreArmed() && ! fresh2.scoreArmed() && fresh2.scoreLive.empty(), "a reloaded state comes back with REC off and no take");
    }
    {   // in a DAW: the take stands on its beats
        Player d (true);
        d.host.playing = true;
        d.p.scoreArm (true, false);
        std::vector<double> at;                                 // the host's beat at each key (a block's length makes it a little over one)
        for (int k : { 60, 62, 64, 65 }) { at.push_back (d.host.ppq); d.key (k, 100, 0.5, 0.5); }
        const auto first = d.take();
        double off = first.size() == 4 ? 0.0 : 99.0;
        for (size_t i = 0; i < first.size() && i < 4; ++i) off = std::max (off, std::abs (first[i].start - at[i]));
        d.p.scoreArm (false, false);
        d.host.ppq = 0;                                         // back to bar 1
        d.p.scoreArm (true, true);
        d.beats (0.25); d.key (72, 100, 0.25, 0.5); d.key (74, 100, 0.25, 0.75);
        const auto over = d.take();
        const bool inOrder = over.size() == 6 && std::abs (over[0].pitch - 60) < 0.01 && std::abs (over[1].pitch - 72) < 0.01 && std::abs (over[2].pitch - 62) < 0.01;
        check (off < 0.012 && inOrder,
               "DAW: four notes on the host's beats (at most " + std::to_string (off).substr (0, 6) + " beats off); OVERDUB from bar 1 keeps them and puts the new ones between (" + n (over.size()) + " notes, 6 wanted)");
        d.p.scoreArm (false, false);
        d.host.ppq = 0; d.p.scoreArm (true, false);
        d.key (60, 100, 0.5, 0.5); d.key (62, 100, 0.5, 0.5); d.key (64, 100, 0.5, 0.5);
        d.host.ppq = 0; d.beats (0.5);
        d.key (67);
        const auto again = d.take();
        check (again.size() == 2 && std::abs (again[1].pitch - 67) < 0.01, "DAW: without OVERDUB a second pass takes the place of the first from its first note on (" + n (again.size()) + " notes, 2 wanted)");
        d.p.scoreClear(); d.set ("seq.on", 1); d.down (60); d.beats (4); d.up (60); d.beats (0.5);
        const auto driven = d.take().size();
        check (driven >= 4, "DAW: the sequence the host's note drives is written (" + n (driven) + " notes in 4 beats)");
    }

    // ------------------------------------------------------------------ 7 the room + snapshots
    {
        using feed::Kind;
        using Room = ui::ScoreRoom;
        jfui::heros (10.0f);   // the embedded faces
        Room::exportFolderOverrideForTests() = out.getChildFile ("export");
        out.getChildFile ("export").deleteRecursively();
        for (auto& old : out.findChildFiles (juce::File::findFiles, false, "score_*.png")) old.deleteFile();
        Player s (false);
        auto room = std::make_unique<Room> (s.p, juce::Rectangle<int> (0, 0, 1162, 575));
        room->snapOpen (true);
        auto tick = [&] (int k = 4) { while (--k >= 0) { s.work(); room->tick(); } };
        auto pic = [&] (const char* name, float scale = 1.0f) { snap (*room, out.getChildFile (name), scale); };
        auto setSteps = [&] (const svl::ParamSet& ps)
        { for (int i = 0; i < svl::kNumParams; ++i) if (svl::paramDefs()[(size_t) i].id.rfind ("seq.s", 0) == 0 || i == svl::SEQ_LEN || i == svl::SEQ_RATE || i == svl::ROW_UP || i == svl::ROW_DOWN)
              if (auto* hp = s.p.apvts.getParameter (svl::paramDefs()[(size_t) i].id)) hp->setValueNotifyingHost (hp->convertTo0to1 (ps[i])); s.work(); };
        tick();
        check (room->shown() == Kind::live && room->following() && room->piece() == nullptr, "room: opens on LIVE, empty, with FOLLOW on");
        pic ("score_empty_live.png");
        s.tune ("ussak"); setSteps (ussakSeq());
        tick (12);
        const bool stays = room->shown() == Kind::live;
        s.set ("seq.on", 1); tick();
        const auto* q = room->piece();
        check (stays && room->shown() == Kind::seq && q != nullptr && q->numNotes == 13 && q->edo == Edo::E53, "FOLLOW: SEQ switched on takes the page, 13 notes in commas (steps set while it was off did not)");
        pic ("score_seq.png");
        {   // the tempo mark's stem is whole: ink in the page's second row would be cut off by its edge
            const auto im = room->createComponentSnapshot (room->getLocalBounds(), true, 1.0f);
            const auto pg = room->pageView().getBounds();
            int ink = 0;
            for (int x = pg.getX(); x < pg.getRight(); ++x) for (int y : { pg.getY(), pg.getY() + 1 }) if (im.getPixelAt (x, y).getBrightness() > 0.3f) ++ink;
            check (ink == 0, "the page's first lines are free: nothing is cut off at its top (" + n ((size_t) ink) + " bright pixels)");
        }
        room->press ("LIVE"); s.set ("seq.s1.note", 12); tick();
        const bool pinned = room->shown() == Kind::live && ! room->following();
        room->press ("FOLLOW"); s.set ("seq.s1.note", 9); tick();
        check (pinned && room->following() && room->shown() == Kind::seq, "a source key keeps the page (a changed step does not take it); FOLLOW gives it back");
        s.p.genSeedRandomForTest (7); s.p.genRoll (0); tick (30);
        const auto* g = room->piece();
        const int rolled = g ? g->numNotes : 0;
        check (room->shown() == Kind::generate && rolled > 0, "GENERATE takes the page and keeps it, though it writes the steps too (" + n ((size_t) rolled) + " notes)");
        pic ("score_generate.png");
        s.set ("seq.s2.on", 0); s.set ("seq.s3.on", 0); tick();
        check (room->shown() == Kind::seq && room->piece (Kind::generate)->numNotes == rolled, "a step changed by hand goes back to SEQ; the GENERATE page keeps what was rolled");
        s.set ("seq.on", 0); tick();

        // REC by its keys: LIVE takes the page and stays, whatever else is touched
        s.tune ("hicaz");
        auto* rec = room->key ("REC");
        room->press ("REC"); tick();
        const bool armed = s.p.scoreArmed() && rec->isOn() && rec->lit == juce::Colour (0xffE0241A) && room->shown() == Kind::live && ! room->following();
        pic ("score_rec_waits.png");
        const int keys[] = { 69, 70, 73, 74, 73, 70, 69, 70, 73, 74, 76, 77, 78, 79, 78, 77, 76, 74 };
        for (int i = 0; i < 18; ++i) { s.key (keys[i], 90, 0.4, i % 5 == 4 ? 0.35 : 0.1); room->tick(); }
        s.set ("seq.on", 1); tick (); s.set ("seq.on", 0); tick();
        const auto* l = room->piece();
        check (armed && room->shown() == Kind::live && l != nullptr && l->numNotes == 18 && l->edo == Edo::E12 && room->stripText().startsWith ("REC is on"),
               "REC: red, LIVE takes the page and keeps it; 18 played notes are on the staff at piano pitch, 12-equal (the Lab / tuning is a guide since 27 Dec 2026) (" + n (l ? (size_t) l->numNotes : 0) + ")");
        pic ("score_live.png");
        room->press ("OVERDUB");
        const bool sameTake = room->stripText() == "REC is on: a new take.";
        room->press ("OVERDUB");
        check (sameTake, "OVERDUB pressed during a take is for the next REC: the line still says this one is a new take");
        for (int i = 0; i < 150; ++i) { s.key (keys[i % 18], 90, 0.4, 0.1); if (i % 10 == 0) room->tick(); }
        juce::Thread::sleep (juce::jlimit (0, 400, (int) (room->lastBuildMs() * 10.0) + 5)); tick();     // (a long take is engraved at most a tenth of the time)
        const bool atEnd = room->maxScroll() > 100.0f && room->scroll() == room->maxScroll();
        room->scrollTo (40.0f);
        for (int i = 0; i < 30; ++i) s.key (keys[i % 18], 90, 0.4, 0.1);
        juce::Thread::sleep (juce::jlimit (0, 400, (int) (room->lastBuildMs() * 10.0) + 5)); tick();
        check (atEnd && std::abs (room->scroll() - 40.0f) < 0.01f && room->piece()->numNotes == 198,
               "a long take: the page follows the newest notes until it is scrolled back, then it stays there (198 notes, engraved in " + juce::String (room->lastBuildMs(), 1).toStdString() + " ms)");
        room->scrollTo (1.0e6f);
        pic ("score_live_long.png");
        room->press ("REC"); tick();
        const bool offSays = ! s.p.scoreArmed() && room->stripText() == "REC off: the take is kept.";
        room->press ("OVERDUB"); room->press ("REC"); s.key (81); tick();
        const int onTop = room->piece()->numNotes;
        room->press ("REC"); room->press ("OVERDUB"); room->press ("REC"); s.key (81); tick();
        const int anew = room->piece()->numNotes;
        room->press ("CLEAR"); tick();
        check (offSays && onTop == 199 && anew == 1 && room->piece() == nullptr, "the keys: REC off keeps the take, OVERDUB + REC plays on top (" + n ((size_t) onTop) + "), REC alone starts anew (" + n ((size_t) anew) + "), CLEAR empties the page");

        // 12-equal: sharps and flats, no commas
        { auto st = s.p.labState(); st.on = false; s.p.setLabState (st); s.work(); }
        for (int k : { 62, 64, 66, 67, 69, 71, 73, 74, 73, 71, 69, 67, 66, 64, 62 }) s.key (k, 90, 0.5, 0.0);
        tick();
        check (room->piece() != nullptr && room->piece()->edo == Edo::E12 && room->piece()->layout.fifths == 2, "without a tuning the staff is 12-equal: D major with 2 sharps, no commas");
        pic ("score_12equal.png");
        room->press ("REC");

        // export
        const auto preset = s.p.currentName().toStdString();
        const auto xml = room->exportFile (false, false), mid = room->exportFile (true, false), xml2 = room->exportFile (false, false);
        check (xml.getFileName().toStdString() == "JING FANG " + preset + " LIVE.musicxml" && mid.getFileName().toStdString() == "JING FANG " + preset + " LIVE.mid" && xml2 != xml && xml2.existsAsFile()
               && xml.getSize() > 500 && mid.getSize() > 100, "MUSICXML and MIDI are saved under the preset's name (" + xml.getFileName().toStdString() + "), a second save never overwrites (" + xml2.getFileName().toStdString() + ")");
        room->press ("MIDI");
        check (room->status().startsWith ("Saved in ") && room->status().contains (".mid"), "a click on MIDI saves and says where: " + room->status().replace ("\n", " / ").toStdString());
        pic ("score_saved.png");
        auto drag = [&] (const char* word)
        {
            auto* k = room->key (word);
            auto ev = [&] (juce::Point<float> at, bool moved) { return juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), at, {}, 0, 0, 0, 0, 0, k, k, juce::Time::getCurrentTime(), { 10, 10 }, juce::Time::getCurrentTime(), 1, moved); };
            k->mouseDown (ev ({ 10, 10 }, false)); k->mouseDrag (ev ({ 40, 30 }, true)); k->mouseDrag (ev ({ 60, 40 }, true)); k->mouseUp (ev ({ 60, 40 }, true));
        };
        juce::StringArray handed;
        room->handOver = [&] (const juce::StringArray& fs) { handed.addArray (fs); return true; };
        const int before = out.getChildFile ("export").getNumberOfChildFiles (juce::File::findFiles);
        drag ("MUSICXML"); drag ("MIDI");
        const bool temp = handed.size() == 2 && juce::File (handed[0]).existsAsFile() && juce::File (handed[1]).existsAsFile() && handed[0].contains ("JING FANG") && handed[0].endsWith (".musicxml") && handed[1].endsWith (".mid");
        check (temp && out.getChildFile ("export").getNumberOfChildFiles (juce::File::findFiles) == before, "a drag hands one file over per key (a temporary one) and saves nothing beside it");
        room->show (Kind::seq); tick();
        room->press ("MUSICXML");
        check (room->status().startsWith ("Nothing to save") && room->exportFile (true, false) == juce::File(), "a source without notes saves nothing and says so");
        pic ("score_empty_seq.png");

        // the window closes and opens: the page is as it was left; the take and the roll are the processor's
        room->show (Kind::generate);
        room = std::make_unique<Room> (s.p, juce::Rectangle<int> (0, 0, 1162, 575)); room->snapOpen (true); tick();
        const bool same = room->shown() == Kind::generate && ! room->following() && room->piece()->numNotes == rolled && room->piece (Kind::live)->numNotes == 15;
        check (same, "a window opened again shows the page it was closed on; the roll and the take are still there");
        s.set ("tuning.reference", 432); s.set ("seq.on", 1); tick();
        check (std::abs (room->piece (Kind::seq)->referenceHz - 432.0) < 1.0e-9 && std::abs (room->piece (Kind::generate)->referenceHz - 440.0) < 1.0e-9, "A4 = 432 Hz reaches the SEQ page; the roll keeps the pitch it was made at");
    }

    // ------------------------------------------------------------------ 8 beams sit at their heads (13 Dec 2026)
    // score_seq@2x (12 Dec) showed the last 16th group (stems down) hanging well below the staff: the beam started at the first note's
    // ideal end and was only pushed outwards, with a 3.75-space minimum for 16ths. Every beamed group of every piece here: the shortest
    // stem is at least the engraving minimum (3 spaces + 1/4 per extra beam) and no longer than a normal stem (3.5) unless the beam is
    // held at the middle line, and both ends of the beam within 7 spaces of the staff.
    {
        std::vector<std::pair<std::string, Piece>> pieces;
        pieces.push_back ({ "ussak SEQ", makePiece (feed::fromParams (ussakSeq(), ussak, 120, feed::Kind::seq).notes, 120, Edo::E53, "b1", "Ussak (53)") });
        {
            const auto t = tuningOf ("hicaz"); const auto table = t.table();
            std::vector<InNote> notes;
            const int keys[] = { 69, 70, 73, 74, 76, 77, 78, 79, 81, 79, 78, 77, 76, 74, 73, 70 };
            for (int i = 0; i < 16; ++i) { InNote n; n.start = i * 0.5; n.dur = 0.5; n.pitch = table[(size_t) keys[i]]; notes.push_back (n); }
            pieces.push_back ({ "hicaz 8ths", makePiece (notes, 100, Edo::E53, "b2") });
            std::vector<InNote> wide;   // leaps: an octave inside a beat, low notes on ledger lines
            const int wk[] = { 57, 69, 81, 69, 55, 74, 60, 79, 52, 64, 76, 88, 84, 72, 60, 48 };
            for (int i = 0; i < 16; ++i) { InNote n; n.start = i * 0.25; n.dur = 0.25; n.pitch = wk[i]; wide.push_back (n); }
            pieces.push_back ({ "wide leaps", makePiece (wide, 100, Edo::E12, "b3") });
        }
        {   // the KALEM cases (12-equal)
            const auto cases = repo.getChildFile ("tests/fixtures/score/cases_12edo.txt").loadFileAsString().toStdString();
            std::istringstream in (cases); std::string line, name; std::vector<InNote> notes;
            auto flush = [&] { if (! notes.empty()) pieces.push_back ({ "kalem " + name, makePiece (notes, 120, Edo::E12, name) }); notes.clear(); };
            while (std::getline (in, line))
            {
                std::istringstream s (line); std::string w; s >> w;
                if (w == "case") { flush(); s >> name; }
                else if (w == "n") { double st, du, m; int v; s >> st >> du >> m >> v; InNote n; n.start = st; n.dur = du; n.pitch = m; n.vel = v; notes.push_back (n); }
            }
            flush();
        }
        int nBeams = 0, bad = 0; std::string firstBad; float worstShort = 0, worstLong = 0;
        for (auto& [nm, P] : pieces)
        {
            ui::Sheet sh (P);
            sh.layout (1336.0f, 13.0f);
            for (auto& bi : sh.beamInfo())
            {
                ++nBeams;
                const float ss = ui::Sheet::shortestStem (bi.levels);
                worstShort = std::max (worstShort, bi.shortest); worstLong = std::max (worstLong, bi.longest);
                // a stem longer than a normal one is right only when the beam is pulled to the middle line (notes off the staff);
                // wide leaps inside a beat make long stems at the far notes, which is engraving, not a floating beam
                const bool atMiddle = std::min (bi.yFirst, bi.yLast) <= 2.01f && std::max (bi.yFirst, bi.yLast) >= 1.99f;
                const bool ok = bi.shortest >= ss - 0.01f && (bi.shortest <= 3.51f || atMiddle)
                             && bi.yFirst > -7.0f && bi.yFirst < 11.0f && bi.yLast > -7.0f && bi.yLast < 11.0f;
                if (! ok && ++bad == 1)
                {
                    char b[200]; std::snprintf (b, sizeof b, " [first: %s, %s %d beams, stems %.2f .. %.2f sp, ends %.2f / %.2f]", nm.c_str(), bi.up ? "up" : "down", bi.levels, bi.shortest, bi.longest, bi.yFirst, bi.yLast);
                    firstBad = b;
                }
            }
        }
        char sum[160]; std::snprintf (sum, sizeof sum, "%d beams in %zu pieces, shortest stems up to %.2f sp, longest %.2f sp", nBeams, pieces.size(), worstShort, worstLong);
        check (nBeams >= 10 && bad == 0, std::string ("beams at their heads: ") + sum + ", bad " + std::to_string (bad) + firstBad);
        {   // the case of 12 Dec: the ussak SEQ's last group (D C B A, 16ths, stems down)
            ui::Sheet sh (pieces[0].second); sh.layout (1336.0f, 13.0f);
            const auto bis = sh.beamInfo();
            const bool ok = ! bis.empty() && ! bis.back().up && bis.back().shortest <= 3.26f && bis.back().yLast < 6.0f;
            char b[160]; std::snprintf (b, sizeof b, "ussak SEQ last group: stems down, shortest stem %.2f sp (<= 3.25), beam end %.2f sp under the top line (< 6)",
                                        bis.empty() ? 0.0f : bis.back().shortest, bis.empty() ? 0.0f : bis.back().yLast);
            check (ok, b);
        }
    }

    // ------------------------------------------------------------------ 9 the reference pitch (tuning.reference, 13 Dec 2026)
    {
        auto ps = ussakSeq();
        ps[svl::TUNE_REF] = 432.0f;
        const auto f = feed::fromParams (ps, ussak, 120, feed::Kind::seq);
        check (std::abs (f.referenceHz - 432.0) < 1e-9, "reference: the SEQ feed carries tuning.reference (432 Hz)");
        auto P = makePiece (f.notes, 120, Edo::E53, "ref", "Ussak (53)");
        const auto P440 = P;
        P.referenceHz = 432.0;
        const double off = 12.0 * std::log2 (432.0 / 440.0);
        auto midiPitches = [] (const std::vector<uint8_t>& bytes, int& bends)
        {
            std::vector<double> out; bends = 0;
            juce::MemoryInputStream is (bytes.data(), bytes.size(), false);
            juce::MidiFile mf; if (! mf.readFrom (is)) return out;
            std::map<int, int> lastBend;
            auto* tr = mf.getTrack (0);
            for (int i = 0; i < tr->getNumEvents(); ++i)
            {
                const auto& m = tr->getEventPointer (i)->message;
                if (m.isPitchWheel()) { lastBend[m.getChannel()] = m.getPitchWheelValue(); ++bends; }
                if (m.isNoteOn()) out.push_back (m.getNoteNumber() + (lastBend.count (m.getChannel()) ? (lastBend[m.getChannel()] - 8192) / 8192.0 * 48.0 : 0.0));
            }
            return out;
        };
        int bends = 0;
        const auto got = midiPitches (midiFile (P), bends);
        int bad = 0;
        for (size_t i = 0; i < got.size() && i < P.q.size(); ++i)
        {
            bool hit = false;
            for (auto& q : P.q) hit = hit || std::abs (idToPitch (q.pitch, Edo::E53) + off - got[i]) < 0.01;
            bad += hit ? 0 : 1;
        }
        char b[200]; std::snprintf (b, sizeof b, "reference 432 Hz: MIDI clip %zu notes, every key + bend = comma pitch %+.3f st (%.1f ct) within 0.01 st (bad %d)", got.size(), off, off * 100.0, bad);
        check (got.size() == 13 && bad == 0, b);
        // a 12-equal piece at 432 Hz needs a bend per note too; at 440 Hz it stays plain
        std::vector<InNote> eq; for (int i = 0; i < 4; ++i) { InNote n; n.start = i; n.dur = 1; n.pitch = 60 + 2 * i; eq.push_back (n); }
        auto E = makePiece (eq, 120, Edo::E12, "eq432");
        int b440 = 0; midiPitches (midiFile (E), b440);
        E.referenceHz = 432.0;
        int b432 = 0; const auto g432 = midiPitches (midiFile (E), b432);
        bool eqOk = g432.size() == 4;
        for (size_t i = 0; i < g432.size(); ++i) eqOk = eqOk && std::abs (g432[i] - (60 + 2 * (int) i + off)) < 0.01;
        check (b440 == 0 && b432 == 4 && eqOk, "reference: 12-equal at 440 Hz has no bends; at 432 Hz each of the 4 notes bends " + std::to_string (off * 100.0).substr (0, 6) + " ct");
        // MusicXML: spelling unchanged, the reference written once as words and once as an identification field
        const auto x432 = musicXml (P), x440 = musicXml (P440);
        const bool named = x432.find ("<miscellaneous-field name=\"reference-a4-hz\">432</miscellaneous-field>") != std::string::npos
                        && x432.find ("<words>A4 = 432 Hz</words>") != std::string::npos
                        && x440.find ("reference-a4-hz") == std::string::npos && x440.find ("A4 = ") == std::string::npos;
        std::string stripped = x432;
        for (const std::string cut : { std::string ("<miscellaneous><miscellaneous-field name=\"reference-a4-hz\">432</miscellaneous-field></miscellaneous>"),
                                       std::string ("<direction-type><words>A4 = 432 Hz</words></direction-type>") })
        { const auto at = stripped.find (cut); if (at != std::string::npos) stripped.erase (at, cut.size()); }
        check (named && stripped == x440, "reference: MusicXML names A4 = 432 Hz (words + <miscellaneous-field>), every note and <alter> identical to the 440 Hz file");
        out.getChildFile ("ussak_seq_432.musicxml").replaceWithText (x432);
        { const auto bb = midiFile (P); out.getChildFile ("ussak_seq_432.mid").replaceWithData (bb.data(), bb.size()); }
    }

    // ------------------------------------------------------------------ 10 MusicXML 4.0 schema (offline: the XSD and its two imports
    // are in tests/fixtures/musicxml; xmllint --nonet never touches the network). Every .musicxml this check wrote must validate.
    {
        const auto xsd = repo.getChildFile ("tests/fixtures/musicxml/musicxml40.xsd");
        auto files = out.findChildFiles (juce::File::findFiles, true, "*.musicxml");
        files.sort();
        int valid = 0; std::string bad;
        for (const auto& f : files)
        {
            juce::ChildProcess cp;
            const bool ran = cp.start (juce::StringArray { "xmllint", "--nonet", "--noout", "--schema", xsd.getFullPathName(), f.getFullPathName() }, juce::ChildProcess::wantStdOut | juce::ChildProcess::wantStdErr);
            const auto said = ran ? cp.readAllProcessOutput() : juce::String ("xmllint did not start");
            const bool fine = ran && cp.waitForProcessToFinish (30000) && cp.getExitCode() == 0 && said.contains ("validates");
            valid += fine ? 1 : 0;
            if (! fine) bad += " [" + f.getFileName().toStdString() + ": " + said.trim().toStdString() + "]";
        }
        check (xsd.existsAsFile() && files.size() >= 4 && valid == files.size(), "MusicXML 4.0 schema: " + std::to_string (valid) + " of " + std::to_string (files.size()) + " exported files validate (xmllint)" + bad);
    }

    std::printf ("\nscore_check: %d passed, %d failed\n", gPass, gFail);
    return gFail == 0 ? 0 : 1;
}
