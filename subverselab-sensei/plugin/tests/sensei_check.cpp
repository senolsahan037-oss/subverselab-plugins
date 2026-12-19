// sensei_check --selftest: the processor offline against the raw engine.
//  1. MIDI out equals the engine's events (note, velocity, channel, timing in samples) at 3 tempos x 2 block sizes x 2 styles
//  2. audio non-silent, peak <= -1 dBFS
//  3. transport stop / jump leaves no hanging note; 4. state round trip (incl. a mutate chain); 5. editor + SubverseLab icon link
//  6. CPU per block
#include <JuceHeader.h>
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <fstream>
#include <map>
#include <set>
#include <sstream>
#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "Identity.h"

using namespace sensei_plugin;

static int checks = 0, failed = 0;
static void check (bool ok, const juce::String& what)
{
    ++checks;
    if (! ok) { ++failed; std::printf ("FAIL: %s\n", what.toRawUTF8()); }
}

struct Head : juce::AudioPlayHead
{
    bool playing = false;
    double ppq = 0, bpm = 120;
    juce::Optional<PositionInfo> getPosition() const override
    {
        PositionInfo i;
        i.setIsPlaying (playing); i.setPpqPosition (ppq); i.setBpm (bpm);
        i.setTimeSignature (juce::AudioPlayHead::TimeSignature { 4, 4 });
        return i;
    }
};

static void setParam (SenseiProcessor& p, const char* id, float real)
{
    auto* prm = p.apvts.getParameter (id);
    prm->setValueNotifyingHost (prm->convertTo0to1 (real));
}

struct Out { int sample; bool on; int note, vel, ch; bool operator< (const Out& o) const { return std::tie (sample, on, note, vel) < std::tie (o.sample, o.on, o.note, o.vel); }
             bool operator== (const Out& o) const { return sample == o.sample && on == o.on && note == o.note && vel == o.vel && ch == o.ch; } };

struct Run { std::vector<Out> midi; double peak = 0, rms = 0; long samples = 0; };

// plays `blocks` blocks from ppq 0 at `bpm`; the host reports the tempo in an earlier (stopped) block first, as a real host does
static Run render (SenseiProcessor& p, Head& h, int bs, long totalSamples, double startPpq = 0.0, bool stopAtEnd = false)
{
    Run r;
    juce::AudioBuffer<float> buf (2, bs);
    juce::MidiBuffer mb;
    const double spq = 48000.0 * 60.0 / h.bpm;
    double sumsq = 0;
    long done = 0;
    while (done < totalSamples)
    {
        const int n = (int) std::min<long> (bs, totalSamples - done);
        juce::AudioBuffer<float> b (buf.getArrayOfWritePointers(), 2, n);
        mb.clear();
        h.ppq = startPpq + (double) done / spq;
        p.processBlock (b, mb);
        for (const auto m : mb)
        {
            const auto msg = m.getMessage();
            if (msg.isNoteOn()) r.midi.push_back ({ (int) done + m.samplePosition, true, msg.getNoteNumber(), msg.getVelocity(), msg.getChannel() });
            else if (msg.isNoteOff()) r.midi.push_back ({ (int) done + m.samplePosition, false, msg.getNoteNumber(), 0, msg.getChannel() });
        }
        for (int c = 0; c < 2; ++c)
            for (int i = 0; i < n; ++i) { r.peak = std::max (r.peak, (double) std::abs (b.getSample (c, i))); sumsq += (double) b.getSample (c, i) * b.getSample (c, i); }
        done += n;
    }
    r.samples = done; r.rms = std::sqrt (sumsq / (2.0 * (double) done));
    if (stopAtEnd)
    {
        h.playing = false;
        juce::AudioBuffer<float> b (buf.getArrayOfWritePointers(), 2, bs);
        mb.clear(); p.processBlock (b, mb);
        for (const auto m : mb) { const auto msg = m.getMessage(); if (msg.isNoteOff()) r.midi.push_back ({ (int) done + m.samplePosition, false, msg.getNoteNumber(), 0, msg.getChannel() }); }
        h.playing = true;
    }
    return r;
}

static std::unique_ptr<SenseiProcessor> makeProc (Head& h, int bs, double bpm)
{
    auto p = std::make_unique<SenseiProcessor>();
    p->setRateAndBufferSizeDetails (48000.0, bs);
    p->prepareToPlay (48000.0, bs);
    p->setPlayHead (&h);
    h.bpm = bpm; h.playing = false; h.ppq = 0;
    juce::AudioBuffer<float> b (2, bs); juce::MidiBuffer m;
    p->processBlock (b, m);   // the host's tempo reaches the plug-in in the first block
    return p;
}

static std::vector<Out> expectedMidi (int genre, double style, int bars, uint32_t seed, const Knobs& k, double bpm, long totalSamples, int mapId, std::string& labelOut, int& hitsOut)
{
    const int gi = genre;
    const auto dna = sensei::genreSliderToDna (gi, style * (double) (sensei::genreStyleCount (gi) - 1));
    sensei::GenerateOptions o;
    o.bars = bars; o.seed = seed; o.hostBpm = bpm;
    o.density = k.density; o.complexity = k.complexity; o.swing = k.swing; o.humanize = k.humanize; o.fill = k.fill; o.energy = k.energy;
    const auto pat = sensei::generate (dna, o);
    labelOut = pat.meta.hasTempoFit ? pat.meta.tempoLabel : "";
    hitsOut = (int) pat.events.size();
    const auto map = sensei::noteMap ((sensei::NoteMapId) mapId);
    const double L = (double) pat.bars * pat.barTicks / 960.0, spq = 48000.0 * 60.0 / bpm;
    std::vector<Out> out;
    for (int loop = 0; (double) loop * L * spq < (double) totalSamples + 1; ++loop)
        for (const auto& e : pat.events)
        {
            const int note = map.note[(size_t) e.voice] >= 0 ? map.note[(size_t) e.voice] : sensei::noteMap (sensei::NOTEMAP_GM).note[(size_t) e.voice];
            const double pOn = loop * L + e.tick / 960.0, pOff = loop * L + (e.tick + e.durationTicks) / 960.0;
            const long sOn = (long) std::ceil (pOn * spq - 1e-6), sOff = (long) std::ceil (pOff * spq - 1e-6);
            if (sOn < totalSamples) out.push_back ({ (int) sOn, true, note, e.velocity, 10 });
            if (sOff < totalSamples) out.push_back ({ (int) sOff, false, note, 0, 10 });
        }
    std::sort (out.begin(), out.end());
    return out;
}

static std::string hashOf (const Compiled* c)
{
    std::string s;
    if (c == nullptr) return s;
    for (const auto& e : c->pattern.events) s += std::to_string (e.voice) + "," + std::to_string (e.tick) + "," + std::to_string (e.velocity) + "," + std::to_string (e.durationTicks) + ";";
    return s;
}

static void testMidiAndAudio()
{
    struct C { int genre; double style; };
    const C styles[] = { { 0, 0.0 }, { 3, 0.5 } };
    for (double bpm : { 70.0, 120.0, 174.0 })
        for (int bs : { 512, 173 })
            for (auto st : styles)
            {
                Head h;
                auto p = makeProc (h, bs, bpm);
                const uint32_t seed = 4242;
                Knobs k { 0.8, 0.7, 0.5, 0.5, 0.5, 0.9 };
                setParam (*p, "genre", (float) st.genre); setParam (*p, "style", (float) st.style); setParam (*p, "bars", 1.0f);  // index 1 = 2 bars
                setParam (*p, "seed", (float) seed);
                setParam (*p, "density", (float) k.density); setParam (*p, "complexity", (float) k.complexity); setParam (*p, "energy", (float) k.energy);
                p->rebuildIfNeeded();
                const double L = 2.0 * 4.0;   // 2 bars of 4/4 in quarters (checked below against the pattern)
                const auto* c = p->getCompiled();
                check (c != nullptr && std::abs (c->loopQuarters - L) < 1e-9, "loop length 2 bars");
                const long total = (long) std::llround (2.5 * L * 48000.0 * 60.0 / bpm);
                std::string label; int hits = 0;
                auto exp = expectedMidi (st.genre, st.style, 2, seed, k, bpm, total, 0, label, hits);
                h.playing = true;
                auto run = render (*p, h, bs, total);
                auto got = run.midi;
                std::sort (got.begin(), got.end());
                const juce::String tag = "bpm " + juce::String (bpm) + " block " + juce::String (bs) + " genre " + juce::String (st.genre);
                check (! exp.empty() && got.size() == exp.size(), "MIDI event count " + tag + ": got " + juce::String ((int) got.size()) + " expected " + juce::String ((int) exp.size()));
                bool same = got.size() == exp.size();
                int firstBad = -1;
                for (size_t i = 0; same && i < got.size(); ++i) if (! (got[i] == exp[i])) { same = false; firstBad = (int) i; }
                check (same, "MIDI identical to the engine events (note, velocity, channel, sample) " + tag + (firstBad >= 0 ? " first diff at " + juce::String (firstBad) : juce::String()));
                const double db = 20.0 * std::log10 (std::max (run.peak, 1e-9));
                check (run.peak > 0.01 && run.rms > 1e-4, "audio not silent " + tag + " peak " + juce::String (db, 2) + " dBFS");
                check (run.peak <= 0.8912509, "peak <= -1 dBFS " + tag + " peak " + juce::String (db, 2));
                std::printf ("  %-34s hits %3d  midi %4zu identical %d  peak %6.2f dBFS  rms %6.2f dBFS  %s\n", tag.toRawUTF8(), hits, got.size(), (int) same, db,
                             20.0 * std::log10 (std::max (run.rms, 1e-9)), label.c_str());
            }
}


// ------------------------------------------------------------------------------------------------ the sound system in the plug-in (P1c-1)

static std::vector<std::string> splitS (const std::string& s, char sep)
{
    std::vector<std::string> o; std::string c;
    for (char ch : s) { if (ch == sep) { o.push_back (c); c.clear(); } else c += ch; }
    o.push_back (c); return o;
}

static void testBank()
{
    const auto f = findBank();
    check (f.ok(), "sound bank found: " + f.bankFile.getFullPathName());
    const auto t0 = std::chrono::steady_clock::now();
    auto bank = sharedBank();
    const double loadMs = std::chrono::duration<double, std::milli> (std::chrono::steady_clock::now() - t0).count();
    std::printf("  bank load (parse + style fit tables): %.0f ms\n", loadMs);
    check (bank != nullptr && bank->sounds().size() == 2366 && bank->visible().size() == 227 && bank->styles().size() == 66, "bank loaded: 2,366 sounds, MIX + 226 kits, 66 styles");
    // every sound file of the bank exists under the sound root, and the bundle the VST3 target built carries the same files
    long missing = 0, total = 0; juce::int64 bytes = 0;
    for (const auto& s : bank->sounds()) { const auto sf = f.soundRoot.getChildFile (juce::String (s.file)); ++total; if (! sf.existsAsFile()) ++missing; else bytes += sf.getSize(); }
    check (missing == 0, "every sound file of the bank exists in the source tree (" + juce::String ((int) total) + " files, " + juce::String ((double) bytes / 1e6, 1) + " MB)");
    const juce::File bundle (SENSEI_BUNDLE_BANK_DIR);
    check (bundle.getChildFile ("sensei_bank.txt").existsAsFile(), "VST3 bundle carries sensei_bank.txt: " + bundle.getFullPathName());
    long bmissing = 0; juce::int64 bbytes = 0;
    for (const auto& s : bank->sounds()) { const auto sf = bundle.getChildFile ("sounds").getChildFile (juce::String (s.file)); if (! sf.existsAsFile()) ++bmissing; else bbytes += sf.getSize(); }
    check (bmissing == 0 && bbytes == bytes, "VST3 bundle carries all " + juce::String ((int) total) + " sound files (" + juce::String ((double) bbytes / 1e6, 1) + " MB), same bytes as the source");
    std::printf("  bank: %zu sounds, %.1f MB of WAV; bundle copy missing %ld\n", bank->sounds().size(), (double) bytes / 1e6, bmissing);
}

// golden sessions replayed through the PROCESSOR (not only the library): every state after every op must equal what the JS reached
static void testSoundsGolden()
{
    std::ifstream gf (SENSEI_SOUND_GOLDEN);
    check (gf.good(), "sound golden file found");
    auto bank = sharedBank();
    if (! gf.good() || bank == nullptr) return;
    auto styleToParams = [&] (const std::string& key, int& genre, double& pos)
    {
        for (int g = 0; g < sensei::genreCount(); ++g)
            for (int i = 0; i < sensei::genreStyleCount (g); ++i)
                if (sensei::styleEntry (sensei::genreFirstStyle (g) + i).style == key) { genre = g; const int n = sensei::genreStyleCount (g); pos = n > 1 ? (double) i / (double) (n - 1) : 0.0; return; }
    };
    Head h;
    std::unique_ptr<SenseiProcessor> p;
    std::string line; int sessions = 0, ops = 0, same = 0, bad = 0;
    const int maxSessions = 220;
    bool skipping = false;
    while (std::getline (gf, line))
    {
        const auto t = splitS (line, ' ');
        if (t[0] == "sess")
        {
            skipping = sessions >= maxSessions;
            if (skipping) continue;
            ++sessions;
            std::map<std::string, std::string> a; for (size_t i = 1; i < t.size(); ++i) { auto e = t[i].find ('='); a[t[i].substr (0, e)] = t[i].substr (e + 1); }
            p = makeProc (h, 512, 120.0);
            int g = 0; double pos = 0; styleToParams (a["style"], g, pos);
            setParam (*p, "genre", (float) g); setParam (*p, "style", (float) pos); setParam (*p, "type", 0.0f);
            p->rebuildIfNeeded();
            p->testResetSounds();
        }
        else if (skipping || p == nullptr) continue;
        else if (t[0] == "op")
        {
            std::map<std::string, std::string> a; for (size_t i = 2; i < t.size(); ++i) { auto e = t[i].find ('='); a[t[i].substr (0, e)] = t[i].substr (e + 1); }
            const std::string& o = t[1];
            const uint32_t seed = a.count ("seed") ? (uint32_t) std::strtoull (a["seed"].c_str(), nullptr, 10) : 0;
            if (o == "gen" || o == "sounds") p->soundsSeeded (seed);
            else if (o == "type") { std::string tn = a["t"]; for (auto& c : tn) if (c == '~') c = ' '; const int bt = tn == "ANY" ? -1 : bank->typeIndex (tn); setParam (*p, "type", (float) (bt + 1)); p->testSetType (bt); p->rebuildIfNeeded(); }
            else if (o == "style") { int g = 0; double pos = 0; styleToParams (a["k"], g, pos); setParam (*p, "genre", (float) g); setParam (*p, "style", (float) pos); p->rebuildIfNeeded(); }
            else if (o == "pick") p->pickSourceSeeded (std::atoi (a["i"].c_str()), seed);
            else if (o == "lock") p->setSoundLock (std::atoi (a["row"].c_str()), a["on"] == "1");
            else if (o == "unlocksrc") p->setSourceLock (false);
            else if (o == "step") { for (int v = 0; v < sensei::kNumVoices; ++v) if (a["v"] == sensei::sound::kVoiceNames[v]) p->stepSound (v, std::atoi (a["dir"].c_str())); }
            ++ops;
        }
        else if (t[0] == "st")
        {
            const auto got = p->soundStateText();
            if (got == line) ++same; else { ++bad; if (bad <= 3) std::printf("  golden diff\n   js : %s\n   c++: %s\n", line.c_str(), got.c_str()); }
        }
    }
    check (ops > 500 && bad == 0 && same == ops, "sound golden through the processor: " + juce::String (sessions) + " sessions, " + juce::String (ops) + " ops, identical " + juce::String (same) + ", different " + juce::String (bad));
    std::printf("  sound golden via the processor: %d sessions, %d ops, identical %d, different %d\n", sessions, ops, same, bad);
}

// every voice the kit has makes sound (a note-on of that voice alone gives audio), on several styles and sources
static void testEveryVoice()
{
    auto bank = sharedBank();
    if (bank == nullptr) return;
    int voicesTested = 0, silent = 0, kitsTested = 0, noVoice = 0;
    struct C { int genre; double style; };
    const C styles[] = { { 0, 0.0 }, { 5, 0.5 }, { 13, 0.3 } };
    const auto map = sensei::noteMap (sensei::NOTEMAP_GM);
    for (auto st : styles)
    {
        Head h; auto p = makeProc (h, 512, 120.0);
        setParam (*p, "genre", (float) st.genre); setParam (*p, "style", (float) st.style); p->rebuildIfNeeded();
        std::vector<int> srcs { 0 };
        for (int i : bank->visible()) if (i != 0 && (srcs.size() < 5)) srcs.push_back (bank->visible()[(size_t) ((i * 37) % (int) bank->visible().size())]);
        for (int src : srcs)
        {
            p->pickSourceSeeded (src, 12345u + (uint32_t) src);
            const auto info = p->soundInfo();
            ++kitsTested;
            for (int v = 0; v < sensei::kNumVoices; ++v)
            {
                if (info.kit[(size_t) v] < 0) { ++noVoice; continue; }
                ++voicesTested;
                juce::AudioBuffer<float> b (2, 4096); juce::MidiBuffer m;
                m.addEvent (juce::MidiMessage::noteOn (10, map.note[(size_t) v], (juce::uint8) 110), 0);
                p->processBlock (b, m);
                const double pk = b.getMagnitude (0, 4096);
                if (pk < 1e-4) { ++silent; std::printf("  silent voice %s in %s\n", sensei::sound::kVoiceNames[v], info.srcName.c_str()); }
                // let the sound ring out before the next one (a fresh block of silence, no triggers)
                juce::AudioBuffer<float> t (2, 4096); juce::MidiBuffer mm; for (int k = 0; k < 6; ++k) p->processBlock (t, mm);
            }
        }
    }
    check (voicesTested > 0 && silent == 0, "every voice of a rolled kit sounds: " + juce::String (voicesTested) + " voices in " + juce::String (kitsTested) + " rolled kits, silent " + juce::String (silent));
    check (noVoice == 0, "no voice without a sound after borrowing: " + juce::String (noVoice) + " empty voices in " + juce::String (kitsTested) + " kits");
    std::printf("  voices tested %d in %d kits, silent %d, voices without a sound %d\n", voicesTested, kitsTested, silent, noVoice);
}

// the real loop at three styles with their own rolled kits: audible, peak never above -1 dBFS
static void testStylesRender()
{
    struct C { int genre; double style; const char* name; };
    const C styles[] = { { 0, 1.0, "HIP HOP trap" }, { 5, 0.34, "HOUSE" }, { 13, 0.5, "MIDDLE EASTERN" } };
    for (auto st : styles)
        for (double bpm : { 90.0, 128.0 })
        {
            Head h; const int bs = 512;
            auto p = makeProc (h, bs, bpm);
            setParam (*p, "genre", (float) st.genre); setParam (*p, "style", (float) st.style); setParam (*p, "density", 0.9f); setParam (*p, "energy", 1.0f); setParam (*p, "bars", 1.0f);
            p->generateSeeded (777);
            h.playing = true;
            const auto run = render (*p, h, bs, 48000 * 8);
            const double db = 20.0 * std::log10 (std::max (run.peak, 1e-9)), rdb = 20.0 * std::log10 (std::max (run.rms, 1e-9));
            const auto info = p->soundInfo();
            check (run.peak > 0.01 && run.rms > 1e-4 && run.peak <= 0.8912509, juce::String (st.name) + " " + juce::String (bpm) + " bpm with the rolled kit: peak " + juce::String (db, 2) + " dBFS (<= -1), rms " + juce::String (rdb, 2));
            std::printf ("  %-16s %5.0f bpm  kit %-34s peak %6.2f dBFS  rms %6.2f dBFS\n", st.name, bpm, info.srcName.c_str(), db, rdb);
        }
}

static void testTransport()
{
    Head h; const int bs = 256;
    auto p = makeProc (h, bs, 120.0);
    setParam (*p, "density", 0.9f); p->rebuildIfNeeded();
    h.playing = true;
    auto a = render (*p, h, bs, 48000 * 3 + 100, 0.0, true);   // 3.1 s then stop
    int on = 0, off = 0; for (auto& e : a.midi) (e.on ? on : off)++;
    check (on > 0 && on == off, "stop flushes every note: on " + juce::String (on) + " off " + juce::String (off));
    // a jump back in the middle of playing
    auto p2 = makeProc (h, bs, 120.0);
    h.playing = true;
    auto b1 = render (*p2, h, bs, 48000 + 100, 0.0, false);
    auto b2 = render (*p2, h, bs, 48000, 0.0, true);   // ppq jumps back to 0
    on = off = 0; for (auto* r : { &b1, &b2 }) for (auto& e : r->midi) (e.on ? on : off)++;
    check (on > 0 && on == off, "a transport jump leaves no hanging note: on " + juce::String (on) + " off " + juce::String (off));
    // not playing -> no MIDI
    h.playing = false;
    auto c = render (*makeProc (h, bs, 120.0), h, bs, 48000);
    check (c.midi.empty(), "stopped transport sends no MIDI");
    // note maps
    for (int m = 0; m < 3; ++m)
    {
        auto q = makeProc (h, bs, 120.0);
        setParam (*q, "notemap", (float) m); q->rebuildIfNeeded();
        std::string lab; int hits;
        h.playing = true;
        auto got = render (*q, h, bs, 48000 * 4).midi; std::sort (got.begin(), got.end());
        auto exp = expectedMidi (0, 0.0, 4, 1, { 0.5, 0.5, 0.5, 0.5, 0.5, 0.75 }, 120.0, 48000 * 4, m, lab, hits);
        check (got == exp, "note map " + juce::String (m) + " MIDI equals the engine's");
        h.playing = false;
    }
}

static void testState()
{
    Head h; const int bs = 512;
    auto p = makeProc (h, bs, 100.0);
    setParam (*p, "genre", 5); setParam (*p, "style", 0.4f); setParam (*p, "seed", 777); setParam (*p, "density", 0.65f); setParam (*p, "bars", 3);
    p->rebuildIfNeeded();
    const auto h0 = hashOf (p->getCompiled());
    p->mutateNow(); const auto h1 = hashOf (p->getCompiled());
    p->mutateNow(); const auto h2 = hashOf (p->getCompiled());
    check (h0 != h1 && h1 != h2, "MUTATE changes the pattern");
    // sounds: a kit, two sound locks, a stepped sound, a SOUNDS roll, the source lock
    const auto bank = p->getBank();
    check (bank != nullptr && p->soundInfo().ready, "sound bank loaded in the processor");
    int kitSrc = -1; for (int i : bank->visible()) if (bank->sources()[(size_t) i].kind == sensei::sound::Kind::Kit && bank->sources()[(size_t) i].id == "kit:woodpanel-cellar") kitSrc = i;
    if (kitSrc < 0) kitSrc = bank->visible()[5];
    p->pickSource (kitSrc); p->setSoundLock (0, true); p->setSoundLock (3, true); p->stepSound (sensei::KICK, 1); p->soundsNow(); p->stepSound (sensei::SNARE, -1); p->setSourceLock (true);
    const auto info0 = p->soundInfo();
    check (info0.srcLock && info0.src == kitSrc && info0.rowLock[0] && info0.rowLock[3] && ! info0.rowLock[1], "sound state: source lock, row locks, source kept after SOUNDS");
    juce::MemoryBlock mb; p->getStateInformation (mb);
    auto q = makeProc (h, bs, 100.0);
    q->setStateInformation (mb.getData(), (int) mb.getSize());
    q->rebuildIfNeeded();
    check (hashOf (q->getCompiled()) == h2, "state round trip: the mutated pattern comes back identical");
    const auto info1 = q->soundInfo();
    bool sameFiles = info1.ready;
    for (int v = 0; v < sensei::kNumVoices; ++v) sameFiles = sameFiles && info0.file[(size_t) v] == info1.file[(size_t) v] && info0.kit[(size_t) v] == info1.kit[(size_t) v];
    check (sameFiles, "state round trip: the kit comes back with exactly the same file in every voice");
    check (info1.src == info0.src && info1.srcLock == info0.srcLock && info1.rowLock == info0.rowLock && info1.sseed == info0.sseed, "state round trip: source, source lock, row locks, sound seed");
    check (p->soundStateText() == q->soundStateText(), "state round trip: the whole sound state (pick history, source history, borrowed flags) is identical");
    {   // the restored plug-in sounds identical: the same loop rendered by both, sample for sample
        Head ha; auto pa = makeProc (ha, 512, 100.0); pa->setStateInformation (mb.getData(), (int) mb.getSize()); pa->rebuildIfNeeded();
        Head hb; auto pb = makeProc (hb, 512, 100.0); pb->setStateInformation (mb.getData(), (int) mb.getSize()); pb->rebuildIfNeeded();
        auto audio = [] (SenseiProcessor& pp, Head& hh) { std::vector<float> o; juce::AudioBuffer<float> b (2, 512); juce::MidiBuffer m; hh.playing = true; const double spq = 48000.0 * 60.0 / hh.bpm;
            for (int i = 0; i < 200; ++i) { hh.ppq = (double) i * 512 / spq; m.clear(); pp.processBlock (b, m); o.insert (o.end(), b.getReadPointer (0), b.getReadPointer (0) + 512); } return o; };
        const auto xa = audio (*pa, ha), xb = audio (*pb, hb);
        double pk = 0; for (float x : xa) pk = std::max (pk, (double) std::abs (x));
        check (xa == xb && pk > 0.01, "state round trip: the restored plug-in renders the same audio sample for sample");
    }
    for (auto id : { "genre", "style", "seed", "density", "bars", "mutate", "energy", "level" })
        check (std::abs (q->apvts.getRawParameterValue (id)->load() - p->apvts.getRawParameterValue (id)->load()) < 1e-6f, juce::String ("state round trip: ") + id);
    const auto before = hashOf (q->getCompiled());
    q->generateNew();
    check (hashOf (q->getCompiled()) != before, "GENERATE gives a new pattern");
    setParam (*q, "bars", 1); q->rebuildIfNeeded();
    check (q->getCompiled()->bars == 2, "bars param -> 2 bars");
    // same seed, same settings = same pattern across instances
    auto r1 = makeProc (h, bs, 120.0), r2 = makeProc (h, bs, 120.0);
    check (hashOf (r1->getCompiled()) == hashOf (r2->getCompiled()), "two fresh instances build the same pattern");
}

// ============================================================================================ P1c-3: export, EVOLVE, HISTORY, CUSTOM

static std::vector<Out> midiOfPass (const sensei::Pattern& pat, const sensei::NoteMap& map, int pass, double spq, long totalSamples)
{
    const double L = (double) pat.bars * pat.barTicks / 960.0;
    std::vector<Out> out;
    for (const auto& e : pat.events)
    {
        const int note = map.note[(size_t) e.voice] >= 0 ? map.note[(size_t) e.voice] : sensei::noteMap (sensei::NOTEMAP_GM).note[(size_t) e.voice];
        const long sOn = (long) std::ceil ((pass * L + e.tick / 960.0) * spq - 1e-6), sOff = (long) std::ceil ((pass * L + (e.tick + e.durationTicks) / 960.0) * spq - 1e-6);
        if (sOn < totalSamples) out.push_back ({ (int) sOn, true, note, e.velocity, 10 });
        if (sOff < totalSamples) out.push_back ({ (int) sOff, false, note, 0, 10 });
    }
    return out;
}

static std::string voiceHash (const sensei::Pattern& p, unsigned voiceMask)
{
    std::string s;
    for (const auto& e : p.events) if ((voiceMask >> e.voice) & 1u) s += std::to_string (e.voice) + "," + std::to_string (e.tick) + "," + std::to_string (e.velocity) + "," + std::to_string (e.durationTicks) + ";";
    return s;
}

static void testMidiOut()
{
    Head h; auto p = makeProc (h, 512, 110.0);
    setParam (*p, "seed", 31337); setParam (*p, "genre", 2); setParam (*p, "style", 0.5f); p->rebuildIfNeeded();
    p->setRowLock (3, false);
    auto expected = [&] (bool custom, int mapId)
    {
        const auto* c = p->getCompiled();
        sensei::Pattern pat = c->pattern;
        auto rowOf = [] (int voice) { for (int r = 0; r < sensei::sound::kRows; ++r) for (int v : sensei::sound::rowVoices (r)) if (v == voice) return r; return 0; };
        pat.events.erase (std::remove_if (pat.events.begin(), pat.events.end(), [&] (const sensei::Event& e) { return ! p->audibleRow (rowOf (e.voice)); }), pat.events.end());
        sensei::MidiOptions o; o.bpm = 110.0; o.name = "SENSEI " + c->label;
        o.map = custom ? p->currentNoteMap() : sensei::noteMap ((sensei::NoteMapId) mapId);
        return sensei::patternToMidi (pat, o);
    };
    for (int m = 0; m < 4; ++m)
    {
        setParam (*p, "notemap", (float) m); p->rebuildIfNeeded();
        if (m == 3) { p->setCustomNote (0, 41); p->setCustomNote (1, 47); p->setCustomNote (4, 100); }
        check (p->midiBytes() == expected (m == 3, m), "the .mid equals the engine's MIDI writer for the note map " + juce::String (m == 3 ? "CUSTOM" : m == 0 ? "GM" : m == 1 ? "DRUM RACK" : "FPC"));
    }
    // mute / solo: the clip leaves the rows out; the sizes follow
    setParam (*p, "notemap", 0.0f); p->rebuildIfNeeded();
    const auto all = p->midiBytes();
    p->setMute (3, true);
    check (p->midiBytes() == expected (false, 0) && p->midiBytes().size() < all.size(), "a muted row is left out of the .mid (" + juce::String ((int) all.size()) + " -> " + juce::String ((int) p->midiBytes().size()) + " bytes)");
    p->setMute (3, false); p->setSolo (0, true);
    check (p->midiBytes() == expected (false, 0) && p->midiBytes().size() < all.size(), "with a solo only the soloed row goes into the .mid");
    p->setSolo (1, true); p->setMute (1, true);
    check (p->midiBytes() == expected (false, 0), "a muted row stays out even when soloed");
    p->setSolo (0, false); p->setSolo (1, false); p->setMute (1, false);
    const auto f = p->writeMidiTempFile();
    juce::MemoryBlock mb; f.loadFileAsData (mb);
    check (f.existsAsFile() && f.getFileExtension() == ".mid" && mb.getSize() == p->midiBytes().size() && std::memcmp (mb.getData(), p->midiBytes().data(), mb.getSize()) == 0, "the file for the drag holds exactly the clip: " + f.getFileName());
    // the note map change writes the same pattern again with other notes (the hits stay)
    const auto h0 = voiceHash (p->getCompiled()->pattern, 0xffffu);
    setParam (*p, "notemap", 2.0f); p->rebuildIfNeeded();
    check (voiceHash (p->getCompiled()->pattern, 0xffffu) == h0, "another note map keeps the pattern");
}

static std::vector<float> readWav (const juce::File& f, int& sr, int& bits, int& ch, long& n)
{
    juce::WavAudioFormat wav;
    std::unique_ptr<juce::AudioFormatReader> rd (wav.createReaderFor (f.createInputStream().release(), true));
    std::vector<float> v;
    sr = bits = ch = 0; n = 0;
    if (rd == nullptr) return v;
    sr = (int) rd->sampleRate; bits = (int) rd->bitsPerSample; ch = (int) rd->numChannels; n = (long) rd->lengthInSamples;
    juce::AudioBuffer<float> b (1, (int) n);
    rd->read (&b, 0, (int) n, 0, true, false);
    v.assign (b.getReadPointer (0), b.getReadPointer (0) + n);
    return v;
}

static bool waitReady (SenseiProcessor& p, SenseiProcessor::ExportStatus& st, int ms = 90000)
{
    p.requestExport();
    for (int t = 0; t < ms; t += 20)
    {
        st = p.exportStatus();
        if (st.state == SenseiProcessor::ExportStatus::State::Ready) return true;
        juce::Thread::sleep (20);
    }
    return false;
}

static void testExport()
{
    for (double bpm : { 120.0, 100.0, 93.0 })
    {
        Head h; auto p = makeProc (h, 512, bpm);
        setParam (*p, "seed", 5150); setParam (*p, "genre", 1); setParam (*p, "bars", 2); setParam (*p, "density", 0.8f); p->rebuildIfNeeded();
        p->setSolo (0, false);
        SenseiProcessor::ExportStatus st;
        const auto t0 = std::chrono::steady_clock::now();
        const bool ok = waitReady (*p, st);
        const double secs = std::chrono::duration<double> (std::chrono::steady_clock::now() - t0).count();
        check (ok, "AUDIO / STEMS rendered in the background at " + juce::String (bpm) + " bpm (" + juce::String (secs, 2) + " s)");
        if (! ok) continue;
        int sr, bits, ch; long n;
        const auto full = readWav (st.wav, sr, bits, ch, n);
        const long want = (long) std::llround (4.0 * 4.0 * 60.0 / bpm * 48000.0);
        double pk = 0; for (float x : full) pk = std::max (pk, (double) std::abs (x));
        const double pkDb = 20.0 * std::log10 (pk);
        std::printf ("  %.0f bpm: AUDIO %ld samples (want %ld), %d Hz %d bit %d ch, peak %.3f dBFS, gain %+.2f dB, render %.2f s\n", bpm, n, want, sr, bits, ch, pkDb, st.gainDb, secs);
        check (sr == 48000 && bits == 24 && ch == 1, "AUDIO is 48 kHz 24 bit mono");
        check (n == want, "AUDIO length = bars x 4 x 60 / bpm x 48000 = " + juce::String (want) + " samples at " + juce::String (bpm) + " bpm (got " + juce::String (n) + ")");
        check (std::abs (pkDb + 1.0) <= 0.01, "AUDIO peak -1.00 dBFS +- 0.01 (" + juce::String (pkDb, 4) + ")");
        // stems
        juce::ZipFile zip (st.zip);
        const int entries = zip.getNumEntries();
        const auto* c = p->getCompiled();
        int audibleRows = 0;
        for (int r = 0; r < 8; ++r)
        {
            unsigned mask = 0; for (int v : sensei::sound::rowVoices (r)) mask |= 1u << v;
            for (const auto& e : c->pattern.events) if ((mask >> e.voice) & 1u) { ++audibleRows; break; }
        }
        check (entries == audibleRows && entries == st.rows && entries >= 3, "STEMS: one WAV per audible row (" + juce::String (entries) + " of " + juce::String (audibleRows) + ")");
        std::vector<float> sum ((size_t) n, 0.0f);
        bool stemsOk = true;
        for (int i = 0; i < entries; ++i)
        {
            std::unique_ptr<juce::InputStream> in (zip.createStreamForEntry (i));
            const auto tmp = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("sensei_check_stem.wav");
            if (in == nullptr) { stemsOk = false; continue; }
            { juce::FileOutputStream os (tmp); os.setPosition (0); os.truncate(); os.writeFromInputStream (*in, -1); }
            int s2, b2, c2; long n2;
            const auto x = readWav (tmp, s2, b2, c2, n2);
            stemsOk = stemsOk && s2 == 48000 && b2 == 24 && c2 == 1 && n2 == n;
            for (long k = 0; k < n && k < n2; ++k) sum[(size_t) k] += x[(size_t) k];
            tmp.deleteFile();
        }
        double worst = 0; for (long k = 0; k < n; ++k) worst = std::max (worst, (double) std::abs (sum[(size_t) k] - full[(size_t) k]));
        std::printf ("  %.0f bpm: stems sum vs AUDIO: largest error %.1f dBFS\n", bpm, 20.0 * std::log10 (std::max (worst, 1e-12)));
        check (stemsOk && worst < 1e-5, "stems add up to AUDIO (largest error " + juce::String (20.0 * std::log10 (std::max (worst, 1e-12)), 1) + " dBFS, below -100)");
        check (juce::String (zip.getEntry (0)->filename).startsWith ("SENSEI_") && st.wav.getFileName().startsWith ("SENSEI_") && st.wav.getFileName().contains ("bpm"), "file names: " + st.wav.getFileName() + " / " + zip.getEntry (0)->filename);
        // a muted row is out of the stems
        if (bpm == 120.0)
        {
            p->setMute (0, true);
            check (p->exportStatus().state != SenseiProcessor::ExportStatus::State::Ready, "muting a row makes the rendered files stale");
            SenseiProcessor::ExportStatus st2;
            check (waitReady (*p, st2) && juce::ZipFile (st2.zip).getNumEntries() == entries - 1 && st2.rows == entries - 1, "a muted row is left out of STEMS (" + juce::String (entries) + " -> " + juce::String (entries - 1) + ")");
            p->setMute (0, false);
            // the render never ran on this thread: while rendering the call returned at once
        }
    }
    {   // everything muted: no audible row
        Head h; auto p = makeProc (h, 512, 120.0);
        for (int r = 0; r < 8; ++r) p->setMute (r, true);
        check (p->exportStatus().state == SenseiProcessor::ExportStatus::State::NoRow && p->midiBytes().size() > 0, "all rows muted: AUDIO / STEMS have no audible row");
    }
    {   // the render does not block the caller
        Head h; auto p = makeProc (h, 512, 60.0);
        setParam (*p, "bars", 3); p->rebuildIfNeeded();
        const auto t0 = std::chrono::steady_clock::now();
        p->requestExport();
        const double ms = std::chrono::duration<double, std::milli> (std::chrono::steady_clock::now() - t0).count();
        const auto st = p->exportStatus();
        check (ms < 250.0, "requestExport returns at once (" + juce::String (ms, 1) + " ms) while the render runs on its own thread");
        std::printf ("  8 bars at 60 bpm: request returned in %.1f ms, state %s\n", ms, st.state == SenseiProcessor::ExportStatus::State::Rendering ? "RENDERING" : "READY already");
        SenseiProcessor::ExportStatus s2; waitReady (*p, s2);
    }
}

struct EvoRun { std::vector<sensei::Pattern> pats; std::vector<double> changeAt; std::vector<Out> midi; long done = 0; std::string lastHash; juce::MemoryBlock state; std::unique_ptr<SenseiProcessor> proc; };

static EvoRun runEvolve (int variant, double bpm, int blocksPerService, bool playing, bool evolveOn, double quarters)
{
    EvoRun r;
    Head h; h.bpm = bpm;
    r.proc = makeProc (h, 512, bpm);
    auto& p = *r.proc;
    setParam (p, "seed", (float) (4242 + variant)); setParam (p, "genre", 0); setParam (p, "bars", 2); setParam (p, "complexity", 0.7f); setParam (p, "mutate", 0.5f);
    p.rebuildIfNeeded();
    if (variant == 1) p.setRowLock (0, true);   // KICK
    p.setEvolve (evolveOn);
    h.playing = playing;
    const double spq = 48000.0 * 60.0 / bpm;
    r.pats.push_back (p.getCompiled()->pattern);
    r.lastHash = hashOf (p.getCompiled());
    juce::AudioBuffer<float> b (2, 512); juce::MidiBuffer mb;
    const long total = (long) (quarters * spq);
    int blk = 0;
    while (r.done < total)
    {
        h.ppq = (double) r.done / spq; mb.clear();
        p.processBlock (b, mb);
        for (const auto m : mb)
        {
            const auto msg = m.getMessage();
            if (msg.isNoteOn()) r.midi.push_back ({ (int) r.done + m.samplePosition, true, msg.getNoteNumber(), msg.getVelocity(), msg.getChannel() });
            else if (msg.isNoteOff()) r.midi.push_back ({ (int) r.done + m.samplePosition, false, msg.getNoteNumber(), 0, msg.getChannel() });
        }
        r.done += 512; ++blk;
        if (blk % blocksPerService == 0)   // the 30 Hz timer
        {
            p.housekeeping();
            const auto nh = hashOf (p.getCompiled());
            if (nh != r.lastHash) { r.lastHash = nh; r.pats.push_back (p.getCompiled()->pattern); r.changeAt.push_back ((double) r.done / spq); }
        }
    }
    p.housekeeping();
    { const auto nh = hashOf (p.getCompiled()); if (nh != r.lastHash) { r.lastHash = nh; r.pats.push_back (p.getCompiled()->pattern); r.changeAt.push_back ((double) r.done / spq); } }
    p.getStateInformation (r.state);
    return r;
}

static void testEvolve()
{
    for (int variant = 0; variant < 2; ++variant)
    {
        const double bpm = 120.0, spq = 48000.0 * 60.0 / bpm;
        auto r = runEvolve (variant, bpm, 3, true, true, 50.0);   // 2-bar loop (8 quarters), 12.5 bars
        const double loopQ = (double) r.pats[0].bars * r.pats[0].barTicks / 960.0, barQ = r.pats[0].barTicks / 960.0;
        // evolve at bar lines 4, 8, 12 (counted from the start): 16, 32, 48 quarters (4/4)
        const int expectChanges = (int) std::floor (50.0 / (4.0 * barQ));
        std::printf ("  EVOLVE v%d: loop %.0f quarters, %d changes at", variant, loopQ, (int) r.changeAt.size());
        for (double c : r.changeAt) std::printf (" %.2f", c);
        std::printf ("\n");
        check ((int) r.changeAt.size() == expectChanges, "EVOLVE changed the pattern " + juce::String (expectChanges) + " times in 12.5 bars (" + juce::String ((int) r.changeAt.size()) + ")");
        bool atBarLines = true;
        for (size_t i = 0; i < r.changeAt.size(); ++i)
        {
            const double line = 4.0 * barQ * (double) (i + 1);
            if (! (r.changeAt[i] > line && r.changeAt[i] < line + 0.3)) atBarLines = false;   // seen right after the 4th, 8th, 12th bar line (the timer lags by up to 3 blocks)
        }
        check (atBarLines, "EVOLVE swaps only at bar lines that are a multiple of 4");
        // the notes: pass k plays pattern k from the bar line on, sample-accurate
        std::vector<Out> want;
        const auto map = sensei::noteMap (sensei::NOTEMAP_GM);
        const int passes = (int) std::ceil (50.0 / loopQ) + 1;
        for (int k = 0; k < passes; ++k)
        {
            // the pattern that plays from quarter k * loopQ: the number of evolve lines before it
            const int idx = std::min ((int) r.pats.size () - 1, (int) std::floor ((double) k * loopQ / (4.0 * barQ) + 1e-9));
            auto v = midiOfPass (r.pats[(size_t) idx], map, k, spq, r.done);
            want.insert (want.end(), v.begin(), v.end());
        }
        std::sort (want.begin(), want.end());
        auto got = r.midi; std::sort (got.begin(), got.end());
        check (got == want, "EVOLVE: the MIDI out is the old pattern up to each swap bar line and the evolved one from it, sample for sample (" + juce::String ((int) got.size()) + " events)");
        if (variant == 1)
        {
            bool kickSame = true;
            for (auto& pt : r.pats) kickSame = kickSame && voiceHash (pt, 1u << sensei::KICK) == voiceHash (r.pats[0], 1u << sensei::KICK);
            check (kickSame, "EVOLVE: the locked KICK row is unchanged in every step");
            bool otherChanged = false;
            for (auto& pt : r.pats) otherChanged = otherChanged || voiceHash (pt, ~(1u << sensei::KICK) & 0x1fffu) != voiceHash (r.pats[0], ~(1u << sensei::KICK) & 0x1fffu);
            check (otherChanged, "EVOLVE: the other rows do change");
        }
        else
        {
            check (voiceHash (r.pats[1], 0x1fffu) != voiceHash (r.pats[0], 0x1fffu), "EVOLVE changes the pattern");
            // the state replays the chain: the restored plug-in shows the evolved pattern
            Head h2; auto q = makeProc (h2, 512, bpm);
            q->setStateInformation (r.state.getData(), (int) r.state.getSize()); q->rebuildIfNeeded();
            check (hashOf (q->getCompiled()) == r.lastHash && q->evolveSteps() == (int) r.changeAt.size() && q->evolveOn(), "EVOLVE: the evolved pattern, the step count and the key survive state save / restore");
            // HISTORY: one entry per evolve step; back steps restore each earlier pattern exactly
            check (r.proc->historySize() >= (int) r.changeAt.size() + 1, "EVOLVE: the history got one entry per step (" + juce::String (r.proc->historySize()) + ")");
            bool back = true;
            for (int k = (int) r.pats.size () - 2; k >= 0; --k)
            {
                r.proc->historyGo (-1);
                back = back && voiceHash (r.proc->getCompiled()->pattern, 0x1fffu) == voiceHash (r.pats[(size_t) k], 0x1fffu);
            }
            check (back, "HISTORY back through the evolve steps restores every earlier pattern");
        }
    }
    {   // stopped: nothing changes, however long
        auto r = runEvolve (0, 120.0, 3, false, true, 50.0);
        check (r.changeAt.empty() && r.proc->evolveSteps() == 0 && r.midi.empty(), "EVOLVE on, transport stopped: the pattern never changes");
    }
    {   // key off: playing, nothing changes
        auto r = runEvolve (0, 120.0, 3, true, false, 50.0);
        check (r.changeAt.empty() && r.proc->evolveSteps() == 0, "EVOLVE off, playing: the pattern never changes");
    }
    {   // the audio thread allocates nothing for it: the candidate is made by the timer, a block that swaps costs the same as any
        Head h; auto p = makeProc (h, 512, 120.0);
        setParam (*p, "bars", 0); p->rebuildIfNeeded(); p->setEvolve (true); h.playing = true;
        juce::AudioBuffer<float> b (2, 512); juce::MidiBuffer m;
        const double spq = 24000.0; double worst = 0, swapMs = 0; int blk = 0;
        for (long done = 0; done < (long) (40.0 * spq); done += 512, ++blk)
        {
            h.ppq = (double) done / spq; m.clear();
            const auto t0 = std::chrono::steady_clock::now();
            p->processBlock (b, m);
            const double ms = std::chrono::duration<double, std::milli> (std::chrono::steady_clock::now() - t0).count();
            if (blk > 20) worst = std::max (worst, ms);
            if (p->evolveSteps() >= 0 && std::abs (std::fmod (h.ppq, 16.0)) < 0.03 && done > 0) swapMs = std::max (swapMs, ms);
            if (blk % 3 == 0) p->housekeeping();
        }
        p->housekeeping();
        std::printf ("  EVOLVE audio thread: worst block %.4f ms (the swap blocks %.4f ms), 4-bar swaps in a 1-bar loop: %d steps\n", worst, swapMs, p->evolveSteps());
        check (worst < 5.33 && p->evolveSteps() >= 2, "EVOLVE costs the audio thread no more than a normal block (worst " + juce::String (worst, 4) + " ms)");
    }
}

static void testHistory()
{
    Head h; auto p = makeProc (h, 512, 100.0);
    struct Snap { std::string pat, snd; float bpm, seed, genre, style, dens; };
    auto snap = [&] { return Snap { hashOf (p->getCompiled()), p->soundStateText(), p->apvts.getRawParameterValue ("bpm")->load(), p->apvts.getRawParameterValue ("seed")->load(),
                                    p->apvts.getRawParameterValue ("genre")->load(), p->apvts.getRawParameterValue ("style")->load(), p->apvts.getRawParameterValue ("density")->load() }; };
    auto same = [] (const Snap& a, const Snap& b) { return a.pat == b.pat && a.snd == b.snd && a.bpm == b.bpm && a.seed == b.seed && a.genre == b.genre && a.style == b.style && a.dens == b.dens; };
    std::vector<Snap> s;
    p->rebuildIfNeeded();
    s.push_back (snap());
    p->generateSeeded (111); s.push_back (snap());
    p->commitStyle (3, 1.0); p->rebuildIfNeeded(); s.push_back (snap());
    p->patternSeeded (333); s.push_back (snap());
    p->soundsSeeded (9876); s.push_back (snap());
    p->mutateNow(); s.push_back (snap());
    p->generateSeeded (777); s.push_back (snap());
    check (p->historySize() == 7 && p->historyIndex() == 6, "HISTORY holds one entry per roll (" + juce::String (p->historySize()) + ")");
    bool back = true;
    for (int k = 5; k >= 0; --k) { back = p->historyGo (-1) && back; if (! same (snap(), s[(size_t) k])) { back = false; std::printf ("  history back mismatch at %d\n", k); } }
    check (back && p->historyIndex() == 0 && ! p->historyCan (-1) && ! p->historyGo (-1), "HISTORY back restores pattern, sounds, style, tempo and knobs exactly (6 steps)");
    bool fwd = true;
    for (int k = 1; k <= 6; ++k) { fwd = p->historyGo (1) && fwd; if (! same (snap(), s[(size_t) k])) { fwd = false; std::printf ("  history forward mismatch at %d\n", k); } }
    check (fwd && ! p->historyCan (1), "HISTORY forward returns to the last roll identical");
    // a new roll after going back drops the redo entries
    p->historyGo (-1); p->historyGo (-1); p->generateSeeded (555);
    check (p->historySize() == 6 && ! p->historyCan (1), "a roll after stepping back cuts the entries ahead");
    // the entry on show follows later changes (a knob moved, a sound stepped)
    setParam (*p, "density", 0.9f); p->rebuildIfNeeded(); p->stepSound (sensei::KICK, 1);
    const auto edited = snap();
    p->historyGo (-1); p->historyGo (1);
    check (same (snap(), edited), "the entry follows what was changed on it (knob, stepped sound)");
    // cap at 32
    for (int i = 0; i < 40; ++i) p->generateSeeded (1000 + i);
    check (p->historySize() == 32 && p->historyIndex() == 31, "HISTORY keeps the last 32 rolls (" + juce::String (p->historySize()) + ")");
    const auto last = snap();
    // saved in the state
    juce::MemoryBlock mb; p->getStateInformation (mb);
    Head h2; auto q = makeProc (h2, 512, 100.0);
    q->setStateInformation (mb.getData(), (int) mb.getSize()); q->rebuildIfNeeded();
    check (q->historySize() == 32 && q->historyIndex() == 31 && hashOf (q->getCompiled()) == last.pat, "HISTORY is saved in the state (32 entries, same position)");
    bool qb = true;
    for (int k = 0; k < 5; ++k) qb = q->historyGo (-1) && p->historyGo (-1) && qb && hashOf (q->getCompiled()) == hashOf (p->getCompiled()) && q->soundStateText() == p->soundStateText();
    check (qb, "after a restore HISTORY goes back through the same rolls, same patterns and sounds");
    // HOST: a restored pattern is written again for the host tempo
    {
        Head hh; hh.bpm = 90.0;
        auto a = makeProc (hh, 512, 90.0);
        setParam (*a, "genre", 0); setParam (*a, "style", 0.0f); a->generateSeeded (2024);
        juce::MemoryBlock st90; a->getStateInformation (st90);
        const auto hash90 = hashOf (a->getCompiled());
        hh.bpm = 160.0; hh.playing = false;
        juce::AudioBuffer<float> b (2, 512); juce::MidiBuffer m; a->processBlock (b, m);
        a->generateSeeded (2025); a->housekeeping();
        a->historyGo (-1);
        Head h3; h3.bpm = 160.0; auto ref = makeProc (h3, 512, 160.0);
        ref->setStateInformation (st90.getData(), (int) st90.getSize()); ref->rebuildIfNeeded();
        const auto want = hashOf (ref->getCompiled());
        std::printf ("  HOST refit: pattern at 90 bpm %s the one at 160 bpm; label %s\n", hash90 != want ? "differs from" : "equals", a->getCompiled()->label.c_str());
        check (hashOf (a->getCompiled()) == want && a->hostMode() && a->bpmShown() == 160, "HISTORY in HOST mode: the restored roll is written again for the host tempo (160 bpm)");
    }
}

static void testCustomMap()
{
    Head h; auto p = makeProc (h, 512, 120.0);
    setParam (*p, "notemap", 3.0f); p->rebuildIfNeeded();
    const auto gm = sensei::noteMap (sensei::NOTEMAP_GM);
    bool start = true; for (int v = 0; v < sensei::kNumVoices; ++v) start = start && p->customNote (v) == gm.note[(size_t) v];
    check (start, "CUSTOM starts as GM");
    p->setCustomNote (sensei::KICK, 35); p->setCustomNote (sensei::SNARE, 40); p->setCustomNote (sensei::HAT_CLOSED, 126); p->setCustomNote (sensei::SHAKER, 300);
    check (p->customNote (sensei::SHAKER) == 127, "a CUSTOM note stays between 0 and 127");
    p->setCustomNote (sensei::SHAKER, 70);
    bool inClip = false;
    for (const auto& e : p->getCompiled()->evs) if (e.on && e.voice == sensei::KICK) inClip = e.note == 35;
    check (inClip, "CUSTOM: the pattern's MIDI out uses the chosen notes (KICK 35)");
    // incoming note 40 plays the snare voice
    {
        juce::AudioBuffer<float> b (2, 512); juce::MidiBuffer m; m.addEvent (juce::MidiMessage::noteOn (10, 40, (juce::uint8) 120), 0);
        h.playing = false; p->processBlock (b, m);
        check (p->activeVoices.load() >= 1, "CUSTOM: an incoming note plays the voice it is mapped to");
    }
    juce::MemoryBlock mb; p->getStateInformation (mb);
    Head h2; auto q = makeProc (h2, 512, 120.0);
    q->setStateInformation (mb.getData(), (int) mb.getSize()); q->rebuildIfNeeded();
    bool same = q->noteMapIsCustom();
    for (int v = 0; v < sensei::kNumVoices; ++v) same = same && q->customNote (v) == p->customNote (v);
    check (same && q->currentNoteMap().note == p->currentNoteMap().note, "CUSTOM note map persists through state save / restore");
    check (q->midiBytes() == p->midiBytes(), "CUSTOM: the restored plug-in writes the same .mid");
    check (q->getNumPrograms() == 1 && q->getCurrentProgram() == 0, "the plug-in reports one program, index 0");
}

static void writePng (const juce::Image& img, const juce::File& f)
{
    juce::FileOutputStream os (f);
    if (os.openedOk()) { os.setPosition (0); os.truncate(); juce::PNGImageFormat().writeImageToStream (img, os); }
}

static juce::File suffixed (const juce::File& f, const juce::String& s) { return f.getSiblingFile (f.getFileNameWithoutExtension() + s + ".png"); }

static void testEditor (const juce::File& snapshot)
{
    // the panel is checked without a host (BPM shows, its lock works); a host-tempo panel is written after the checks
    auto p = std::make_unique<SenseiProcessor>();
    p->setRateAndBufferSizeDetails (48000.0, 512);
    p->prepareToPlay (48000.0, 512);
    std::unique_ptr<juce::AudioProcessorEditor> edp (p->createEditor());
    auto* ed = dynamic_cast<SenseiEditor*> (edp.get());
    check (ed != nullptr, "the editor is the SENSEI panel");
    if (ed == nullptr) return;
    check (ed->getWidth() == 1240 && ed->getHeight() == 760, "editor 1240 x 760");
    juce::String why;
    check (svl::markLinkReachable (*ed, "https://subverselab.com/plugins/sensei/manual", why), "SubverseLab icon links to the manual: " + why);
    std::printf ("  icon link: %s\n", why.toRawUTF8());
    check (ed->hasNoticeLine() && ed->noticeLine().getParentComponent() == ed, "the Connect update line is in the panel");
    {
        const auto nb = ed->noticeLine().getBounds();
        check (nb.getCentreX() > 560 && nb.getCentreX() < 680 && nb.getY() >= 718 && nb.getBottom() <= 760, "update line bottom centre: " + nb.toString());
    }

    // ---- what is drawn: every text, its size and whether it fits ----
    std::vector<panel::Probe> probe;
    panel::probeSink() = &probe;
    ed->tickForTest();
    auto img = ed->createComponentSnapshot (ed->getLocalBounds(), true, 1.0f);
    writePng (img, snapshot);
    check (img.getWidth() == 1240 && snapshot.existsAsFile(), "snapshot written: " + snapshot.getFullPathName());
    float minPx = 99.0f; int clipped = 0; juce::String clippedList;
    for (auto& t : probe)
    {
        minPx = std::min (minPx, t.px);
        if (t.width > t.box.getWidth() + 1.5f) { ++clipped; if (clipped <= 6) clippedList << " [" << t.text << " " << (int) t.width << ">" << (int) t.box.getWidth() << "]"; }
    }
    std::printf ("  %d text draws on the main panel, smallest %.1f px, %d wider than their box%s\n", (int) probe.size(), minPx, clipped, clippedList.toRawUTF8());
    check (probe.size() > 100, "the main panel draws its texts");
    check (minPx >= 9.0f, "every text on the face is at least 9 px (smallest " + juce::String (minPx) + ")");
    check (clipped == 0, "no text wider than its box:" + clippedList);

    // ---- hover line for every control ----
    {
        const auto cs = ed->controls();
        int none = 0; juce::String lacking;
        for (auto* c : cs) if (c->hoverText().isEmpty()) { ++none; lacking << " " << c->getName(); }
        std::printf ("  %d controls on the main panel, %d without a hover line%s\n", (int) cs.size(), none, lacking.toRawUTF8());
        check (cs.size() >= 90 && none == 0, "every control has a hover line:" + lacking);
        int outside = 0; juce::String outList;
        for (auto* c : cs)
        {
            const auto r = ed->getLocalArea (c->getParentComponent(), c->getBounds());
            const bool inFoot = r.getBottom() > 718 && c->getName() != "x";
            if (! ed->getLocalBounds().contains (r) || inFoot) { ++outside; outList << " " << c->getName() << r.toString(); }
        }
        check (outside == 0, "every control lies inside the panel and above the bottom strip:" + outList);
        // the hover text is what the panel shows: enter a control, the line is set
        auto* gen = ed->find ("key:generate");
        gen->mouseEnter (juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), {}, {}, 0, 0, 0, 0, 0, gen, gen, juce::Time::getCurrentTime(), {}, juce::Time::getCurrentTime(), 1, false));
        check (ed->hoverLine().startsWith ("GENERATE"), "pointer on GENERATE shows its line in the panel: " + ed->hoverLine());
    }

    // ---- knobs: glide, parameter at once, double-click = the default of what is loaded now ----
    {
        auto* kn = dynamic_cast<panel::Knob*> (ed->find ("knob:complexity"));
        check (kn != nullptr, "complexity knob");
        if (kn != nullptr)
        {
            setParam (*p, "complexity", 0.0f);
            check (std::abs (p->apvts.getRawParameterValue ("complexity")->load()) < 1e-6f, "the parameter changed at once");
            ed->tickForTest();
            const double first = kn->shownValue();
            int ticks = 1;
            while (kn->shownValue() != kn->targetValue() && ticks < 60) { kn->tickForced(); ++ticks; }
            std::printf ("  glide 50 -> 0: first tick shows %.0f, settled after %d ticks (%.2f s)\n", first, ticks, ticks / 30.0);
            check (first > 0.0 && first < 50.0, "the drawing glides (first tick at " + juce::String (first) + ")");
            check (ticks <= 15, "glide settles within 0.5 s (" + juce::String (ticks) + " ticks)");
            setParam (*p, "complexity", 1.0f);
            kn->tickForced(); int t2 = 1; while (kn->shownValue() != kn->targetValue() && t2 < 60) { kn->tickForced(); ++t2; }
            check (t2 <= 15 && kn->shownValue() == 100.0, "glide 0 -> 100 settles within 0.5 s (" + juce::String (t2) + " ticks)");
        }
        struct D { const char* id; const char* param; double mid; };
        for (auto d : { D { "knob:density", "density", 0.5 }, D { "knob:mutate", "mutate", 0.25 }, D { "knob:energy", "energy", 0.75 }, D { "knob:lvl3", "lvl3", 80.0 } })
        {
            auto* k = dynamic_cast<panel::Knob*> (ed->find (d.id));
            if (k == nullptr) { check (false, juce::String ("knob ") + d.id); continue; }
            const bool lvl = juce::String (d.param).startsWith ("lvl");
            setParam (*p, d.param, lvl ? 20.0f : 0.9f);
            k->resetToDefault();
            check (std::abs (p->apvts.getRawParameterValue (d.param)->load() - d.mid) < 1e-4, juce::String ("double-click on ") + d.id + " returns to " + juce::String (d.mid));
        }
        // swing: the default is the style's own value (engine 0.5), asked at click time
        auto* sw = dynamic_cast<panel::Knob*> (ed->find ("knob:swing"));
        setParam (*p, "swing", 0.95f);
        sw->resetToDefault();
        check (std::abs (p->apvts.getRawParameterValue ("swing")->load() - 0.5f) < 1e-4, "double-click on SWING returns to the style's own swing");
        const double d0 = sw->model().def();
        p->commitStyle (11, 0.0); p->rebuildIfNeeded();
        std::printf ("  swing default %.0f %% in the first style, %.0f %% after a genre change\n", d0, sw->model().def());
        check (sw->hoverText().contains ("Double-click: " + juce::String ((int) sw->model().def())), "the knob's hover line names the default it will return to");
        p->commitStyle (0, 0.0); p->rebuildIfNeeded();
    }

    // ---- genre change updates the fader names ----
    {
        bool allOk = true; juce::String bad;
        for (int g = 0; g < sensei::genreCount(); ++g)
        {
            p->commitStyle (g, 0.0); p->rebuildIfNeeded(); ed->tickForTest();
            const auto names = ed->faderNames();
            juce::StringArray want;
            for (int i = 0; i < sensei::genreStyleCount (g); ++i) want.add (juce::String::fromUTF8 (sensei::styleEntry (sensei::genreFirstStyle (g) + i).displayName.c_str()));
            if (names != want) { allOk = false; bad << " " << g; }
        }
        check (allOk, "after every genre change the STYLE fader carries that genre's style names:" + bad);
        p->commitStyle (0, 0.0); p->rebuildIfNeeded(); ed->tickForTest();
        // blend: a position between two stops shows both names in the VFD line
        p->commitStyle (0, 0.4); p->rebuildIfNeeded(); ed->tickForTest();
        check (sensei_panel::posLabel (0, 0.4).contains ("60") && sensei_panel::posLabel (0, 0.4).contains ("40"), "a position between two stops is a blend label: " + sensei_panel::posLabel (0, 0.4));
        check (sensei_panel::snapPos (1.1, 6) == 1.0 && sensei_panel::snapPos (1.5, 6) == 1.5, "the fader snaps within 0.12 of a stop");
        p->commitStyle (0, 0.0); p->rebuildIfNeeded(); ed->tickForTest();
    }

    // ---- lamp editing (D28b): an edit locks the row ----
    {
        p->generateSeeded (4242); p->rebuildIfNeeded(); ed->tickForTest();
        const int row = 5;   // PERC
        int idx = -1; for (int i = 0; i < 32; ++i) if (ed->lampVelocity (row, i) == 0) { idx = i; break; }
        check (idx >= 0, "a free lamp on the PERC row");
        check (! p->rowLocked (row), "the row starts unlocked");
        const bool ok = ed->testLampClick (row, idx, false);
        ed->tickForTest();
        check (ok && ed->lampVelocity (row, idx) == 100, "click on an empty lamp adds a hit of velocity 100 (shows " + juce::String (ed->lampVelocity (row, idx)) + ")");
        check (p->rowLocked (row), "the edit locked the row");
        check (ed->testLampVelocity (row, idx, 64) && ed->lampVelocity (row, idx) == 64, "a vertical drag on a hit sets its velocity");
        check (ed->testLampClick (row, idx, true) && ed->lampVelocity (row, idx) == 38, "shift-click makes a ghost (velocity 38)");
        check (ed->lampHover (row, idx).contains ("ghost") && ed->lampHover (row, idx).contains ("PERC"), "the lamp's hover line names row, step and the ghost: " + ed->lampHover (row, idx));
        check (ed->testLampClick (row, idx, false) && ed->lampVelocity (row, idx) == 0, "a click on a hit removes it");
        p->generateNew(); p->rebuildIfNeeded(); ed->tickForTest();
        check (p->rowLocked (row), "the locked row stays locked through GENERATE");
        p->setRowLock (row, false);
        // a lock key on the panel does the same
        auto* lk = dynamic_cast<panel::KeyBtn*> (ed->find ("key:lock2"));
        check (lk != nullptr, "lock key of the CLAP row");
        if (lk != nullptr) { lk->click(); check (p->rowLocked (2), "the row's lock key locks it"); lk->click(); check (! p->rowLocked (2), "and unlocks it"); }
        // mute / solo / sound lock / sound step
        auto key = [&] (const char* n, int r) { return dynamic_cast<panel::KeyBtn*> (ed->find (juce::String (n) + juce::String (r))); };
        key ("key:mute", 1)->click(); check (p->muted (1) && ! p->audibleRow (1), "M mutes a row"); key ("key:mute", 1)->click();
        key ("key:solo", 0)->click(); check (p->audibleRow (0) && ! p->audibleRow (3), "S solos a row: the others fall silent"); key ("key:solo", 3)->click();
        check (p->audibleRow (3) && p->audibleRow (0), "several rows may solo"); key ("key:solo", 3)->dblclick();
        check (p->audibleRow (3) && ! p->audibleRow (0), "double-click on S solos only that row");
        p->setSolo (3, false); p->setSolo (0, false);
        key ("key:slock", 4)->click(); check (p->soundInfo().rowLock[4], "the wave key locks the row's sound"); key ("key:slock", 4)->click();
        // a row whose pool holds more than one sound ("k of N" in its hover line, N > 1) steps to another file; a pool of one stays
        int stepped = 0, multi = 0, wrong = 0;
        for (int r = 0; r < 8; ++r)
        {
            const auto hv = juce::String (p->soundLabel (r).help);
            const int ofAt = hv.indexOf (" of ");
            const int poolN = ofAt > 0 ? hv.substring (ofAt + 4).getIntValue() : 0;
            const auto before = p->soundInfo().file[(size_t) p->rowVoice (r)];
            ed->clickSoundBox (r, 1); p->rebuildIfNeeded();
            const bool changed = p->soundInfo().file[(size_t) p->rowVoice (r)] != before;
            if (poolN > 1) { ++multi; if (changed) ++stepped; else ++wrong; }
        }
        std::printf ("  sound step: %d rows with a pool of more than one sound, %d stepped\n", multi, stepped);
        check (multi > 0 && wrong == 0, "a click on the sound name steps to the next sound of the pool (" + juce::String (stepped) + " of " + juce::String (multi) + " rows)");
        check (ed->soundBoxHover (0).contains ("sound:") || ed->soundBoxHover (0).contains ("no sound"), "the sound's hover line tells where it is from: " + ed->soundBoxHover (0));
    }

    // ---- state keys ----
    {
        auto* ak = dynamic_cast<panel::KeyBtn*> (ed->find ("key:auto"));
        const bool a0 = p->autoOn(); ak->click(); check (p->autoOn() != a0, "AUTO toggles"); ak->click();
        auto* b4 = dynamic_cast<panel::KeyBtn*> (ed->find ("key:bars4")); b4->click(); ed->tickForTest();
        check (p->getCompiled() != nullptr && p->getCompiled()->bars == 4 && b4->isOn(), "LOOP BARS 4 writes 4 bars and lights its key");
        check (ed->pageCount() == 2, "a 4-bar loop has 2 pages of the pattern window");
        dynamic_cast<panel::KeyBtn*> (ed->find ("key:bars2"))->click();
        auto* nmk = dynamic_cast<panel::KeyBtn*> (ed->find ("key:nm-DRUM RACK")); nmk->click(); ed->tickForTest();
        check (p->apvts.getRawParameterValue ("notemap")->load() == 1.0f && nmk->isOn(), "NOTE MAP DRUM RACK");
        dynamic_cast<panel::KeyBtn*> (ed->find ("key:nm-GM"))->click();
        // kit keys
        const int src0 = p->soundInfo().src;
        dynamic_cast<panel::KeyBtn*> (ed->find ("key:kit-next"))->click();
        check (p->soundInfo().src != src0 && p->soundInfo().srcLock, "the kit arrow picks the next kit and locks it");
        dynamic_cast<panel::KeyBtn*> (ed->find ("key:kit-lock"))->click();
        check (! p->soundInfo().srcLock, "the kit lock key unlocks");
        auto* bl = dynamic_cast<panel::KeyBtn*> (ed->find ("key:bpm-lock")); bl->click(); check (p->bpmLocked(), "BPM lock key"); bl->click();
        auto* tn = dynamic_cast<panel::KeyBtn*> (ed->find ("key:type-next")); tn->click();
        check (p->apvts.getRawParameterValue ("type")->load() > 0.5f, "TYPE arrow picks a type");
        dynamic_cast<panel::KeyBtn*> (ed->find ("key:type-any"))->click();
        check (p->apvts.getRawParameterValue ("type")->load() < 0.5f, "ANY clears the type");
        auto* gp = dynamic_cast<panel::KeyBtn*> (ed->find ("key:genre-next")); const int g0 = p->genreIndex(); gp->click();
        check (p->genreIndex() == g0 + 1, "the genre arrow steps one genre"); p->commitStyle (0, 0.0); p->rebuildIfNeeded();
    }

    // ---- 8 bars: four page keys sit between the PATTERN label and the ruler, never over it ----
    {
        setParam (*p, "bars", 3); p->rebuildIfNeeded(); ed->tickForTest();
        int right = 0, shown = 0;
        for (auto* c : ed->find ("bank")->getChildren())
            if (c->isVisible() && c->getHeight() == 19 && c->getY() == 7) { ++shown; right = std::max (right, c->getRight()); }
        check (shown == 4, "8 bars show four page keys (shown " + juce::String (shown) + ")");
        check (right > 0 && right <= 3 + 214 - 4, "the page keys end before the ruler (right edge " + juce::String (right) + ")");
        writePng (ed->createComponentSnapshot (ed->getLocalBounds(), true, 1.0f), suffixed (snapshot, "_8bars"));
        setParam (*p, "bars", 2); p->rebuildIfNeeded(); ed->tickForTest();
    }

    // ---- overlays: genre grid, kit browser, help ----
    p->generateSeeded (77); p->rebuildIfNeeded(); ed->tickForTest();
    probe.clear();
    ed->showGenreGrid (true);
    check (ed->genreGridOpen() && ! ed->kitBrowserOpen(), "the genre grid opens in place");
    writePng (ed->createComponentSnapshot (ed->getLocalBounds(), true, 1.0f), suffixed (snapshot, "_genre"));
    float gMin = 99; for (auto& t : probe) gMin = std::min (gMin, t.px);
    check (gMin >= 9.0f, "genre grid text at least 9 px");
    ed->showGenreGrid (false);
    probe.clear();
    ed->showKitBrowser (true);
    check (ed->kitBrowserOpen() && ! ed->genreGridOpen(), "the kit browser opens in place");
    writePng (ed->createComponentSnapshot (ed->getLocalBounds(), true, 1.0f), suffixed (snapshot, "_kits"));
    float kMin = 99; for (auto& t : probe) kMin = std::min (kMin, t.px);
    check (kMin >= 9.0f, "kit browser text at least 9 px");
    {
        auto* kb = ed->find ("kitbrowser");
        check (kb != nullptr && kb->getBounds() == juce::Rectangle<int> (341, 141, 874, 342), "the browser lies over the pattern window");
        auto* c = dynamic_cast<panel::Ctl*> (kb);
        check (c != nullptr && c->hoverText().isNotEmpty(), "browser hover line");
    }
    ed->showKitBrowser (false);
    probe.clear();
    ed->showHelp (true);
    check (ed->helpOpen(), "the ? key opens the notes");
    writePng (ed->createComponentSnapshot (ed->getLocalBounds(), true, 1.0f), suffixed (snapshot, "_help"));
    {
        const auto boxes = ed->helpBoxes();
        bool overlap = false, off = false, onSmall = false;
        for (size_t i = 0; i < boxes.size(); ++i)
        {
            if (! juce::Rectangle<int> (0, 0, 1240, 724).contains (boxes[i])) off = true;
            for (size_t j = i + 1; j < boxes.size(); ++j) if (boxes[i].intersects (boxes[j])) overlap = true;
            for (auto r : { juce::Rectangle<int> (340, 5, 740, 66), { 340, 71, 700, 33 }, { 340, 107, 700, 28 }, { 1052, 72, 166, 64 } }) if (boxes[i].intersects (r)) onSmall = true;
        }
        std::printf ("  help: %d notes placed, overlap %d, outside %d, over the VFD / faders / TYPE %d\n", (int) boxes.size(), (int) overlap, (int) off, (int) onSmall);
        check (boxes.size() >= 15, "every main control has its note (" + juce::String ((int) boxes.size()) + ")");
        check (! overlap, "no two notes overlap");
        check (! off, "every note lies inside the panel above the bottom strip");
        check (! onSmall, "no note covers the VFD, the faders or the TYPE selector");
    }
    ed->showHelp (false);
    check (! ed->helpOpen(), "the notes close");
    ed->tickForTest();
    panel::probeSink() = nullptr;
    // with a host: the VFD says HOST and the tempo of the DAW, the lock key is gone
    {
        Head h; auto ph = makeProc (h, 512, 93.0);
        std::unique_ptr<juce::AudioProcessorEditor> e2 (ph->createEditor());
        auto* ed2 = dynamic_cast<SenseiEditor*> (e2.get());
        ed2->tickForTest();
        check (ph->hostMode() && ph->bpmShown() == 93, "with a host the panel shows the host tempo");
        check (ed2->find ("key:bpm-lock") != nullptr && ! ed2->find ("key:bpm-lock")->isVisible(), "with a host there is no BPM lock key");
        writePng (ed2->createComponentSnapshot (ed2->getLocalBounds(), true, 1.0f), suffixed (snapshot, "_host"));
    }
}

static void testPanelP1c3 (const juce::File& snapshot)
{
    auto pp = std::make_unique<SenseiProcessor>();
    auto* p = pp.get();
    p->setRateAndBufferSizeDetails (48000.0, 512);
    p->prepareToPlay (48000.0, 512);
    std::unique_ptr<juce::AudioProcessorEditor> edp (p->createEditor());
    auto* ed = dynamic_cast<SenseiEditor*> (edp.get());
    if (ed == nullptr) { check (false, "editor"); return; }
    ed->tickForTest();
    // ---- the keys are live now ----
    auto* ev = dynamic_cast<panel::KeyBtn*> (ed->find ("key:evolve"));
    auto* hp = dynamic_cast<panel::KeyBtn*> (ed->find ("key:hist-prev"));
    auto* hn = dynamic_cast<panel::KeyBtn*> (ed->find ("key:hist-next"));
    check (ev != nullptr && hp != nullptr && hn != nullptr, "EVOLVE and HISTORY keys exist");
    if (ev == nullptr || hp == nullptr || hn == nullptr) return;
    check (! ev->disabledLook && ! ev->hoverStatic.contains ("Not in this build"), "EVOLVE is live: " + ev->hoverStatic.substring (0, 40));
    ev->click(); ed->tickForTest();
    check (p->evolveOn() && ev->isOn(), "the EVOLVE key turns the state on and lights its lamp");
    ev->click(); ed->tickForTest();
    check (! p->evolveOn() && ! ev->isOn(), "the EVOLVE key turns it off");
    check (hp->disabledLook && hn->disabledLook, "HISTORY keys are faded while there is nowhere to go");
    p->generateSeeded (11); p->generateSeeded (22); ed->tickForTest();
    check (! hp->disabledLook && hn->disabledLook, "HISTORY back is live after rolls, forward is faded at the end");
    const auto h22 = hashOf (p->getCompiled());
    hp->click(); ed->tickForTest();
    check (hashOf (p->getCompiled()) != h22 && ! hn->disabledLook, "the HISTORY back key steps back; forward becomes live");
    hn->click(); ed->tickForTest();
    check (hashOf (p->getCompiled()) == h22, "the HISTORY forward key returns");
    check (ed->keyPressed (juce::KeyPress ('z', juce::ModifierKeys::commandModifier, 0)) && hashOf (p->getCompiled()) != h22, "Cmd-Z steps back");
    check (ed->keyPressed (juce::KeyPress ('z', juce::ModifierKeys::commandModifier | juce::ModifierKeys::shiftModifier, 0)) && hashOf (p->getCompiled()) == h22, "Shift-Cmd-Z steps forward");

    // ---- lamp landing animation ----
    {
        p->generateNew(); ed->tickForTest();
        const bool run = ed->lampAnimationActive(); const double span = ed->lampAnimationSpanMs();
        std::printf ("  lamp animation after GENERATE: running %d, %.0f ms from roll to the last lamp settled\n", (int) run, span);
        check (run && span > 100.0 && span <= 400.0, "GENERATE: the lamps flicker and land, settled within 0.4 s (" + juce::String (span, 0) + " ms)");
        const auto bytesWhileAnimating = hashOf (p->getCompiled());
        check (! bytesWhileAnimating.empty(), "the sound is the new pattern at once (the animation waits for nothing)");
        juce::Thread::sleep (450); ed->tickForTest();
        check (! ed->lampAnimationActive(), "the animation is over after 0.45 s");
        p->mutateNow(); ed->tickForTest();
        const double span2 = ed->lampAnimationSpanMs();
        check (span2 <= 400.0, "MUTATE: only the changed lamps flicker in, settled within 0.4 s (" + juce::String (span2, 0) + " ms)");
        juce::Thread::sleep (450); ed->tickForTest();
    }

    // ---- CUSTOM editor ----
    setParam (*p, "notemap", 3.0f); p->rebuildIfNeeded();
    ed->clickNoteArrow (sensei::KICK, 1, false); ed->clickNoteArrow (sensei::KICK, 1, false); ed->clickNoteArrow (sensei::SNARE, -1, true); ed->clickNoteArrow (sensei::HAT_OPEN, 1, false);
    ed->clickNoteArrow (sensei::RIM, 1, false);   // RIM 37 -> 38 = the snare's note: the clash is shown
    check (p->customNote (sensei::KICK) == 38 && p->customNote (sensei::SNARE) == 26 && p->customNote (sensei::RIM) == 38, "the CUSTOM arrows move a note by one, shift by an octave");
    {
        auto* k = dynamic_cast<panel::KeyBtn*> (ed->find ("key:nm-CUSTOM"));
        check (k != nullptr && ! k->disabledLook && k->hoverStatic.contains ("editor"), "the CUSTOM key is live");
    }
    ed->tickForTest(); ed->settleLampAnimation();
    {
        std::vector<panel::Probe> probe; panel::probeSink() = &probe;
        auto img = ed->createComponentSnapshot (ed->getLocalBounds(), true, 1.0f);
        panel::probeSink() = nullptr;
        writePng (img, suffixed (snapshot, "_custom"));
        float minPx = 99.0f; int wide = 0; juce::String wl;
        for (auto& t : probe) { minPx = std::min (minPx, t.px); if (t.width > t.box.getWidth() + 1.5f) { ++wide; wl << " [" << t.text << " " << (int) t.width << ">" << (int) t.box.getWidth() << "]"; } }
        std::printf ("  CUSTOM editor open: %d text draws, smallest %.1f px, %d wider than their box%s\n", (int) probe.size(), minPx, wide, wl.toRawUTF8());
        check (minPx >= 9.0f && wide == 0, "CUSTOM editor: every text at least 9 px and inside its box:" + wl);
        auto* ng = ed->find ("notegrid");
        const auto r = ed->getLocalArea (ng->getParentComponent(), ng->getBounds());
        check (r.getBottom() <= 700 && r.getRight() <= 1214, "the CUSTOM editor fits its place under NOTE MAP " + r.toString());
    }
    // ---- export tiles ready ----
    setParam (*p, "notemap", 0.0f); p->rebuildIfNeeded();
    ed->tileRender (1);
    SenseiProcessor::ExportStatus st;
    bool sawRendering = false;
    for (int t = 0; t < 60000; t += 10)
    {
        st = p->exportStatus(); ed->tickForTest();
        if (st.state == SenseiProcessor::ExportStatus::State::Rendering && ed->tileSubText (1).startsWith ("RENDERING")) sawRendering = true;
        if (st.state == SenseiProcessor::ExportStatus::State::Ready) break;
        juce::Thread::sleep (10);
    }
    ed->tickForTest();
    std::printf ("  tiles: AUDIO \"%s\", STEMS \"%s\", rendering seen on the tile: %d\n", ed->tileSubText (1).toRawUTF8(), ed->tileSubText (2).toRawUTF8(), (int) sawRendering);
    check (st.state == SenseiProcessor::ExportStatus::State::Ready && ed->tileSubText (1).startsWith ("READY") && ed->tileSubText (2).startsWith ("READY"), "the AUDIO and STEMS tiles show READY when the files are there");
    check (ed->tileDragFile (1).existsAsFile() && ed->tileDragFile (1).getFileExtension() == ".wav" && ed->tileDragFile (2).getFileExtension() == ".zip" && ed->tileDragFile (0).getFileExtension() == ".mid", "the three tiles offer .wav / .zip / .mid files to a drag");
    check (ed->tileHoverText (1).contains ("-1 dBFS") && ed->tileHoverText (2).contains ("add up"), "the tiles' hover lines say what the files are");
    {
        std::vector<panel::Probe> probe; panel::probeSink() = &probe;
        auto img = ed->createComponentSnapshot (ed->getLocalBounds(), true, 1.0f);
        panel::probeSink() = nullptr;
        writePng (img, suffixed (snapshot, "_tiles"));
        float minPx = 99.0f; int wide = 0; juce::String wl;
        for (auto& t : probe) { minPx = std::min (minPx, t.px); if (t.width > t.box.getWidth() + 1.5f) { ++wide; wl << " [" << t.text << " " << (int) t.width << ">" << (int) t.box.getWidth() << "]"; } }
        check (minPx >= 9.0f && wide == 0, "export tiles ready: every text at least 9 px and inside its box:" + wl);
    }
}

static void testCpu()
{
    Head h; const int bs = 512;
    auto p = makeProc (h, bs, 140.0);
    setParam (*p, "density", 1.0f); setParam (*p, "complexity", 1.0f); setParam (*p, "energy", 1.0f); setParam (*p, "genre", 1); setParam (*p, "bars", 3);
    p->rebuildIfNeeded();
    h.playing = true;
    juce::AudioBuffer<float> b (2, bs); juce::MidiBuffer m;
    const double spq = 48000.0 * 60.0 / h.bpm, blockMs = 1000.0 * bs / 48000.0;
    double tot = 0, mx = 0; const int N = 6000;
    for (int i = 0; i < N; ++i)
    {
        h.ppq = (double) i * bs / spq; m.clear();
        const auto t0 = std::chrono::steady_clock::now();
        p->processBlock (b, m);
        const double ms = std::chrono::duration<double, std::milli> (std::chrono::steady_clock::now() - t0).count();
        tot += ms; mx = std::max (mx, ms);
    }
    std::printf ("  CPU 48 kHz / 512, 8 bars dense: mean %.4f ms (%.3f %% of %.2f ms), max %.4f ms (%.2f %%)\n", tot / N, 100.0 * tot / N / blockMs, blockMs, mx, 100.0 * mx / blockMs);
    check (mx < blockMs * 0.5, "max block time under half a block");
}

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI init;
    for (int i = 1; i + 1 < argc; ++i)
        if (juce::String (argv[i]) == "--render-icon")   // the app / plug-in icon: the identity B mark on a cream plate, 1024 px
        {
            juce::Image img (juce::Image::ARGB, 1024, 1024, true);
            juce::Graphics g (img);
            auto plate = juce::Rectangle<float> (824.0f, 824.0f).withCentre ({ 512.0f, 512.0f });
            g.setColour (juce::Colour (0xff033733).withAlpha (0.25f)); g.fillRoundedRectangle (plate.translated (0.0f, 14.0f), 185.0f);
            g.setColour (juce::Colour (0xffF2EFE7)); g.fillRoundedRectangle (plate, 185.0f);
            g.setColour (juce::Colour (0xff033733)); g.drawRoundedRectangle (plate.reduced (6.0f), 180.0f, 12.0f);
            sensei_identity::drawMark (g, juce::Rectangle<float> (600.0f, 600.0f).withCentre ({ 512.0f, 512.0f }), juce::Colour (0xff033733));
            writePng (img, juce::File::getCurrentWorkingDirectory().getChildFile (argv[i + 1]));
            return 0;
        }
    bool self = false;
    for (int i = 1; i < argc; ++i) if (juce::String (argv[i]) == "--selftest") self = true;
    if (! self) { std::printf ("usage: sensei_check --selftest [snapshot.png]\n"); return 2; }
    juce::File snap = juce::File::getCurrentWorkingDirectory().getChildFile ("sensei_editor_snapshot.png");
    for (int i = 1; i < argc; ++i) if (juce::String (argv[i]).endsWith (".png")) snap = juce::File::getCurrentWorkingDirectory().getChildFile (argv[i]);
    std::printf("sound bank\n"); testBank();
    std::printf ("MIDI timing + audio level\n"); testMidiAndAudio();
    std::printf ("transport / note maps\n"); testTransport();
    std::printf ("state\n"); testState();
    std::printf ("sounds\n"); testSoundsGolden(); testEveryVoice(); testStylesRender();
    std::printf ("P1c-3: MIDI out, export, EVOLVE, HISTORY, CUSTOM\n"); testMidiOut(); testExport(); testEvolve(); testHistory(); testCustomMap();
    std::printf ("editor\n"); testEditor (snap); testPanelP1c3 (snap);
    std::printf ("cpu\n"); testCpu();
    std::printf ("\nsensei_check: %d checks, %d failed\n", checks, failed);
    return failed == 0 ? 0 : 1;
}
