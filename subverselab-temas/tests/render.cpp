/*  TEMAS checks and renders, without a host.

        render --selftest [part]       every check below, PASS / FAIL lines, exit 0 when all pass; part: engine, havoc, clean or presets alone
        render <out.wav> [preset name] [seconds] [tune.txt] [id=value ...]  play a phrase on a preset; without one: lock the first spot, then
                                                   play that. A tune: one note a line, start, length, MIDI note, velocity 0..1.
*/
#include <JuceHeader.h>
#include "../Source/PluginProcessor.h"
#include "SvlUndoTests.h"

namespace
{
int fails = 0, passes = 0;
void check (bool ok, const juce::String& what)
{
    std::printf ("%s %s\n", ok ? "PASS" : "FAIL", what.toRawUTF8());
    std::fflush (stdout);
    (ok ? passes : fails)++;
}
void set (TemasProcessor& p, const char* id, float plain)
{
    auto* q = p.apvts.getParameter (id);
    q->setValueNotifyingHost (q->convertTo0to1 (plain));
}
float db (float x) { return 20.0f * std::log10 (std::max (x, 1.0e-9f)); }

/** A processor driven block by block; the message-thread timer is pumped every block, as a host's message loop would. */
struct Rig
{
    std::unique_ptr<TemasProcessor> p = std::make_unique<TemasProcessor>();
    double sr; int block;
    juce::AudioBuffer<float> out;   // everything rendered so far
    int64_t written = 0;
    /** Starts from nothing in the slots and every knob at its default, as the prototype does. */
    Rig (double s = 44100.0, int b = 512) : sr (s), block (b) { load ("Blank plug"); p->undo.clear(); p->prepareToPlay (sr, block); out.setSize (2, (int) (sr * 90)); out.clear(); }
    void load (const char* preset) { p->loadPreset (TemasProcessor::presetIndex (preset)); }
    double now() const { return (double) written / sr; }
    /** Renders `seconds`; `events (sampleFromStart, midi)` may add MIDI to each block. Returns peak and checks for NaN. */
    void run (double seconds, const std::function<void (int64_t, juce::MidiBuffer&)>& events = {})
    {
        const int64_t total = (int64_t) (seconds * sr);
        juce::AudioBuffer<float> buf (2, block);
        for (int64_t done = 0; done < total;)
        {
            const int n = (int) std::min<int64_t> (block, total - done);
            buf.setSize (2, n, false, false, true);
            buf.clear();
            juce::MidiBuffer midi;
            if (events) events (written, midi);
            p->processBlock (buf, midi);
            p->pumpForTest();
            const int room = (int) std::min<int64_t> (n, out.getNumSamples() - written);
            for (int ch = 0; ch < 2 && room > 0; ++ch) out.copyFrom (ch, (int) written, buf, ch, 0, room);
            written += n; done += n;
        }
    }
    float peak (double from, double to) const
    {
        float pk = 0.0f;
        for (int ch = 0; ch < 2; ++ch)
            for (int64_t i = (int64_t) (from * sr); i < std::min<int64_t> ((int64_t) (to * sr), written); ++i)
            {
                const float v = out.getSample (ch, (int) i);
                if (! std::isfinite (v)) return 1.0e9f;
                pk = std::max (pk, std::abs (v));
            }
        return pk;
    }
    float rms (double from, double to) const
    {
        double s = 0; int64_t c = 0;
        for (int ch = 0; ch < 2; ++ch)
            for (int64_t i = (int64_t) (from * sr); i < std::min<int64_t> ((int64_t) (to * sr), written); ++i) { s += (double) out.getSample (ch, (int) i) * out.getSample (ch, (int) i); ++c; }
        return c ? (float) std::sqrt (s / (double) c) : 0.0f;
    }
    /** Turns the SEARCH knobs onto spot j (as a hand would: after one block, so it counts as a touch). */
    void searchTo (int j)
    {
        run (0.02);
        const auto& t = p->spots().t[(size_t) j];
        set (*p, "depth", (float) (t.p[0] * 100)); set (*p, "angle", (float) (t.p[1] * 100));
        set (*p, "pressure", (float) (t.p[2] * 100)); set (*p, "hum", (float) (t.p[3] * 100));
    }
    double lockAndCapture (int j)
    {
        searchTo (j);
        const int64_t start = written;
        const int before = p->engine.lockCount.load();
        while (p->engine.lockCount.load() == before && written - start < (int64_t) (3 * sr)) run ((double) block / sr);
        const double lockAt = (double) (written - start) / sr;
        while ((p->engine.capturing() || p->engine.captureReady.load()) && written - start < (int64_t) (6 * sr)) run ((double) block / sr);
        return lockAt;
    }
};

std::function<void (int64_t, juce::MidiBuffer&)> notes (double sr, int block, std::vector<std::tuple<double, int, bool>> ev)
{
    return [=] (int64_t at, juce::MidiBuffer& m)
    {
        for (auto [t, n, on] : ev)
        {
            const int64_t s = (int64_t) (t * sr);
            if (s >= at && s < at + block)
                m.addEvent (on ? juce::MidiMessage::noteOn (1, n, (juce::uint8) 100) : juce::MidiMessage::noteOff (1, n), (int) (s - at));
        }
    };
}

/** What HAVOC does to a held chord on spot 0: the phrase every check below measures. */
Rig havocRig (int system, float havoc, float slam, float growl, float swarm, float howl, float starve)
{
    Rig r (48000.0, 256);
    r.lockAndCapture (0);
    set (*r.p, "system", (float) system); set (*r.p, "havoc", havoc);
    set (*r.p, "slam", slam); set (*r.p, "growl", growl); set (*r.p, "swarm", swarm); set (*r.p, "howl", howl); set (*r.p, "starve", starve);
    r.run (2.0);
    r.out.clear(); r.written = 0;
    r.run (3.0, notes (r.sr, r.block, { { 0.05, 41, true }, { 0.05, 48, true }, { 0.05, 53, true }, { 0.05, 60, true }, { 1.6, 41, false }, { 1.6, 48, false }, { 1.6, 53, false }, { 1.6, 60, false } }));
    return r;
}
/** How far two renders are apart, in dB under the first. */
float apart (const Rig& a, const Rig& b)
{
    double d = 0, s = 0;
    for (int ch = 0; ch < 2; ++ch)
        for (int i = 0; i < (int) a.written; ++i) { const double x = a.out.getSample (ch, i), y = b.out.getSample (ch, i); d += (x - y) * (x - y); s += x * x; }
    return db ((float) std::sqrt (d / std::max (1.0e-20, s)));
}

void havocTests()
{
    {
        const auto a = havocRig (2, 0, 0, 0, 0, 0, 0), b = havocRig (2, 0, 100, 100, 100, 100, 100);
        const auto again = havocRig (2, 0, 0, 0, 0, 0, 0);
        check (apart (a, again) < -150.0f, "the same phrase twice is the same sound, spring included (difference " + juce::String (apart (a, again), 0) + " dB)");
        check (apart (a, b) < -150.0f && a.rms (0.2, 1.5) > 0.01f, "HAVOC 0: SLAM, GROWL, SWARM, HOWL and STARVE change nothing (difference " + juce::String (apart (a, b), 0) + " dB)");
    }
    {
        Rig r (48000.0, 256);
        set (*r.p, "havoc", 40.0f);
        auto wheel = [&r] (int v) { return [&r, v, first = true] (int64_t, juce::MidiBuffer& m) mutable { if (std::exchange (first, false)) m.addEvent (juce::MidiMessage::controllerEvent (1, 1, v), 100); }; };
        r.run (0.3, wheel (0));   const float low = r.p->engine.uiHavoc.load();
        r.run (0.3, wheel (64));  const float mid = r.p->engine.uiHavoc.load();
        r.run (0.3, wheel (127)); const float top = r.p->engine.uiHavoc.load();
        check (std::abs (low - 0.4f) < 0.001f && mid > 0.69f && mid < 0.71f && std::abs (top - 1.0f) < 0.001f, "the mod wheel opens HAVOC from the knob's 40 to 100: " + juce::String (low * 100, 0) + ", " + juce::String (mid * 100, 0) + ", " + juce::String (top * 100, 0));
    }
    const char* names[] { "SLAM", "GROWL", "SWARM", "HOWL", "STARVE" };
    for (int k = 0; k < 5; ++k)
    {
        float v[5] { 40, 40, 40, 40, 20 }, w[5];
        std::copy (v, v + 5, w);
        v[k] = 0; w[k] = 100;
        const auto a = havocRig (2, 80, v[0], v[1], v[2], v[3], v[4]), b = havocRig (2, 80, w[0], w[1], w[2], w[3], w[4]);
        const float d = apart (a, b), pk = std::max (a.peak (0, 3), b.peak (0, 3));
        check (d > -12.0f && pk <= 1.0f, juce::String (names[k]) + " 0 against 100 at HAVOC 80: " + juce::String (d, 1) + " dB apart, peak " + juce::String (db (pk), 1) + " dBFS");
    }
    for (int sys = 0; sys < 3; ++sys)
    {
        auto r = havocRig (sys, 100, 100, 100, 100, 100, 100);
        const float pk = r.peak (0, 3), rm = r.rms (0.3, 1.5);
        r.run (9.0);
        check (pk <= 1.0f && rm > 0.05f && r.p->engine.activeVoices() == 0 && r.peak (r.now() - 1, r.now()) < 0.001f,
               TemasProcessor::systemNames[sys] + ", everything at 100, four keys: peak " + juce::String (db (pk), 1) + " dBFS, RMS " + juce::String (db (rm), 1) + " dBFS, silent again after");
    }
    {
        double worst = 0; juce::String all;
        for (int sys = 0; sys < 3; ++sys)
        {
            auto r = havocRig (sys, 100, 100, 100, 100, 100, 100);      // four keys, held
            r.run (1.0, notes (r.sr, r.block, { { r.now() + 0.01, 38, true }, { r.now() + 0.01, 45, true }, { r.now() + 0.01, 50, true }, { r.now() + 0.01, 57, true } }));
            const double t0 = juce::Time::getMillisecondCounterHiRes();
            r.run (4.0);
            const double share = (juce::Time::getMillisecondCounterHiRes() - t0) / 40.0;
            worst = std::max (worst, share);
            all << TemasProcessor::systemNames[sys] << " " << juce::String (share, 1) << " %  ";
        }
        check (worst < 50.0, "load of four held keys with everything at 100, share of real time: " + all);
    }
}

float plain (TemasProcessor& p, const char* id) { return p.apvts.getRawParameterValue (id)->load(); }
juce::MemoryBlock stateOf (TemasProcessor& p) { juce::MemoryBlock m; p.getStateInformation (m); return m; }

void presetTests()
{
    using P = TemasProcessor;
    const auto folder = juce::File::createTempFile ("temas_presets");
    P::folderOverrideForTests() = folder;
    const juce::String mine = juce::String::fromUTF8 ("\xc3\x87\xc4\xb1\xc4\x9fl\xc4\xb1k 1");
    {
        P p;
        juce::AudioBuffer<float> b (2, 512); juce::MidiBuffer m;
        p.prepareToPlay (48000.0, 512);
        float pk = 0;
        for (int i = 0; i < 100; ++i) { p.processBlock (b, m); pk = std::max (pk, b.getMagnitude (0, 512)); p.pumpForTest(); }
        check (p.presetName() == P::presets()[0].name && p.slotFull (0) && p.slotFull (1) && ! p.slotFull (2) && ! p.edited() && ! p.undo.canUndo() && pk == 0.0f && p.engine.locked(),
               "a new instance opens with " + p.presetName() + ": sounds in A and B, C and D free for finds, locked on its spot, silent until a key");
    }
    {   // save, everywhere, overwrite
        P a, b;
        a.loadPreset (3);
        set (a, "howl", 91.0f); set (a, "level", 33.0f); a.clearSlot (1);
        check (a.edited(), "a turned knob shows as a change of " + a.presetName());
        const auto r1 = a.savePreset (mine, false), r2 = b.savePreset (mine, false);
        check (r1 == P::Saved::done && r2 == P::Saved::nameTaken && a.presetName() == mine && a.presetIsUser() && ! a.edited() && a.userPresets().size() == 1
                   && a.userPresets()[0].getFileName() == mine + ".temas", "SAVE writes " + a.userPresets()[0].getFileName() + " (" + juce::String (a.userPresets()[0].getSize() / 1024) + " KB); the same name again is not overwritten unasked");
        const bool ok = b.loadUserPreset (b.userPresets()[0]);
        check (ok && stateOf (a) == stateOf (b) && plain (b, "howl") == 91.0f && std::abs (plain (b, "level") - 33.0f) < 0.001f && b.slotFull (0) && ! b.slotFull (1) && b.slotName (0) == a.slotName (0),
               "another instance opens it: the same knobs and sounds, byte for byte");
        check (std::abs (b.defaultFor ("howl") - 91.0f) < 0.001f, "a double-click goes back to the saved value: HOWL " + juce::String (b.defaultFor ("howl"), 1));
        set (b, "growl", 7.0f);
        check (b.savePreset (mine.toLowerCase(), true) == P::Saved::done && b.userPresets().size() == 1 && a.loadUserPreset (a.userPresets()[0]) && plain (a, "growl") == 7.0f, "overwriting keeps one file, with the new sound in it");
        check (b.savePreset (" ... ", false) == P::Saved::noName && P::cleanName ("a/b:c*?") == "abc" && P::cleanName (juce::String::repeatedString ("x", 80)).length() == 32, "a name a file cannot have is cleaned or refused");
    }
    {   // one undo step, sounds included
        Rig r (48000.0, 512);
        r.lockAndCapture (0);
        auto& p = *r.p;
        p.undo.clear();
        set (p, "tail", 77.0f);
        const auto before = stateOf (p);
        p.loadUserPreset (p.userPresets()[0]);
        r.run (0.1);
        const auto after = stateOf (p);
        const int steps = p.undo.undoSteps();
        const juce::KeyPress z ('z', juce::ModifierKeys::commandModifier, 0), Z ('z', juce::ModifierKeys::commandModifier | juce::ModifierKeys::shiftModifier, 0);
        const bool u = p.undoKey (z);
        const bool back = stateOf (p) == before && p.slotName (0) == "ZONK" && p.presetName() == "Blank plug";
        const bool f = p.undoKey (Z);
        check (steps == 1 && u && back && f && stateOf (p) == after, "a preset over a sound that was not saved: one Cmd+Z brings the sound, the knobs and the name back, Cmd+Shift+Z the preset");
        r.run (0.6);   // the search sound of the lock dies away
        float drone = 0;
        for (auto& k : { z, Z, z }) { p.undoKey (k); for (int i = 0; i < 30; ++i) { r.run (0.011); drone = std::max (drone, p.engine.uiEnv.load()); } }
        check (drone < 1.0e-3f && p.engine.locked(), "none of that starts the search sound (its level stays under " + juce::String (drone, 5) + "), and the plug is back in its spot");
        p.clearSlot (0);
        const bool gone = ! p.slotFull (0);
        p.undoKey (z);
        check (gone && p.slotFull (0) && p.slotName (0) == "ZONK", "an emptied slot comes back with Cmd+Z");
    }
    {   // a find over a full slot is not a loss
        Rig r (48000.0, 512);
        r.load ("Blank plug");
        for (int j = 0; j < 4; ++j) r.lockAndCapture (j);
        const auto a = r.p->slotName (0);
        r.p->selectSlot (0);
        r.lockAndCapture (4);
        const auto b = r.p->slotName (0);
        r.p->undoKey (juce::KeyPress ('z', juce::ModifierKeys::commandModifier, 0));
        check (a != b && b == P::spotName (r.p->spots().t[4].name) && r.p->slotName (0) == a, "four full slots: the fifth find takes the selected one (" + a + " to " + b + "), Cmd+Z returns it");
    }
    {   // the arrows, a broken file, a file with impossible numbers, delete
        P p;
        const int all = (int) P::presets().size();
        folder.getChildFile ("Broken.temas").replaceWithText ("this is no preset");
        const auto was = stateOf (p);
        check (! p.loadUserPreset (folder.getChildFile ("Broken.temas")) && stateOf (p) == was, "a broken file is refused and changes nothing");
        p.stepPreset (-1);
        const auto last = p.presetName();
        p.stepPreset (1);
        const auto first = p.presetName();
        p.loadPreset (all - 1); p.stepPreset (1);
        const auto afterFactory = p.presetName();
        p.stepPreset (-1);
        check (p.userPresets()[0].getFileNameWithoutExtension() == "Broken" && last == mine && first == P::presets()[0].name && afterFactory == mine && p.presetName() == P::presets()[(size_t) all - 1].name, "the arrows go round: factory, then yours, over the broken file");
        auto text = P::userPresetFolder().getChildFile (mine + ".temas").loadFileAsString();
        const auto odd = folder.getChildFile ("Odd.temas");
        odd.replaceWithText (text.replace ("f0=\"", "f0=\"0\" was=\"").replace (" sr=\"", " sr=\"nan\" is=\"").replace ("cutoff=\"", "cutoff=\"1e40\" co=\""));
        const bool ok = p.loadUserPreset (odd);
        p.prepareToPlay (48000.0, 512);
        juce::AudioBuffer<float> b (2, 512);
        float pk = 0;
        for (int i = 0; i < 60; ++i) { juce::MidiBuffer m; if (i == 2) m.addEvent (juce::MidiMessage::noteOn (1, 50, (juce::uint8) 110), 5); p.processBlock (b, m); pk = std::max (pk, b.getMagnitude (0, 512)); }
        check (ok && std::isfinite (pk) && pk <= 1.0f && pk > 0.01f, "a file with impossible numbers still plays: peak " + juce::String (db (pk), 1) + " dBFS");
        const int n = p.userPresets().size();
        const bool gone = p.deletePreset (odd), outside = p.deletePreset (juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("x.temas"));
        check (gone && ! outside && p.userPresets().size() == n - 1 && ! odd.exists(), "delete takes that file and no other");
    }
    {   // the session keeps the preset's name and what was changed; one from before HAVOC opens with HAVOC at 0
        P a, b, c;
        a.loadUserPreset (P::userPresetFolder().getChildFile (mine + ".temas"));
        set (a, "tail", 12.0f);
        const auto s = stateOf (a);
        b.setStateInformation (s.getData(), (int) s.getSize());
        check (b.presetName() == mine && b.presetIsUser() && b.edited() && stateOf (b) == s, "session: preset " + b.presetName() + ", still marked as changed, saved again byte for byte");
        const auto xml = juce::AudioProcessor::getXmlFromBinary (s.getData(), (int) s.getSize());
        for (const auto* id : { "havoc", "slam", "growl", "swarm", "howl", "starve" }) xml->removeChildElement (xml->getChildByAttribute ("id", id), true);
        xml->removeChildElement (xml->getChildByName ("LOADED"), true);
        juce::MemoryBlock old;
        juce::AudioProcessor::copyXmlToBinary (*xml, old);
        c.setStateInformation (old.getData(), (int) old.getSize());
        check (plain (c, "havoc") == 0.0f && plain (c, "tail") == 12.0f && c.slotFull (0) && c.slotName (0) == a.slotName (0), "a session from before HAVOC: HAVOC 0, its sounds and knobs as they were");
    }
    {   // the list goes from sad to monster: seven without HAVOC, eight made for it, the last of them with all of it; the empty one closes it
        juce::String order; int wrong = 0, i = 0;
        P p;
        for (const auto& f : P::presets())
        {
            p.loadPreset (i);
            const float h = plain (p, "havoc");
            const int k = i - P::cleanOnes;       // the clean ones, seven with an amp, eight with HAVOC, the empty one
            const bool pure = plain (p, "system") == (float) temas::kHiFi && plain (p, "dirt") == 0.0f && plain (p, "drive") <= 70.0f && plain (p, "oxide") == 0.0f;
            wrong += (k < 0 ? h == 0.0f && pure : k < 7 ? h == 0.0f && ! pure : k < 15 ? h > 50.0f : f.sounds.empty()) ? 0 : 1;
            wrong += k == 14 && h != 100.0f ? 1 : 0;
            order << (i++ > 0 ? ", " : "") << f.name;
        }
        check (wrong == 0 && i == P::cleanOnes + 16, "clean first, then from sad to monster: " + order);
    }
    {   // every factory preset has its sounds, and one is there in no time
        double worst = 0; int empty = 0;
        P p;
        for (int i = 0; i < (int) P::presets().size(); ++i)
        {
            const auto t = juce::Time::getMillisecondCounterHiRes();
            p.loadPreset (i);
            worst = std::max (worst, juce::Time::getMillisecondCounterHiRes() - t);
            for (int k = 0; k < (int) P::presets()[(size_t) i].sounds.size(); ++k) empty += p.slotFull (k) ? 0 : 1;
        }
        check (empty == 0 && worst < 100.0, juce::String ((int) P::presets().size()) + " factory presets, all with their sounds, the slowest opens in " + juce::String (worst, 1) + " ms");
    }
    folder.deleteRecursively();
    P::folderOverrideForTests() = juce::File();
}

void engineTests()
{
    {   // 1. The spots of seed 1 are the prototype's (measured in the browser on 24 Dec: ZONK ÇIT TIK HIRR VIZ, spot 0 at 14 18 36 53).
        TemasProcessor p;
        p.loadPreset (TemasProcessor::presetIndex ("Blank plug"));
        juce::StringArray names;
        for (int j = 0; j < p.spots().count; ++j) names.add (TemasProcessor::spotName (p.spots().t[(size_t) j].name));
        const auto& t = p.spots().t[0];
        const juce::String at = juce::String (juce::roundToInt (t.p[0] * 100)) + " " + juce::String (juce::roundToInt (t.p[1] * 100)) + " "
                              + juce::String (juce::roundToInt (t.p[2] * 100)) + " " + juce::String (juce::roundToInt (t.p[3] * 100));
        check (names.joinIntoString (" ") == juce::String::fromUTF8 ("ZONK \xc3\x87IT TIK HIRR VIZ") && at == "14 18 36 53",
               "seed 1 spots as in the prototype: " + names.joinIntoString (" ") + ", spot 0 at " + at);
    }
    {   // 2. Untouched it is silent: no note, no search knob moved.
        Rig r;
        r.run (2.0);
        check (r.peak (0, 2) == 0.0f, "untouched: silent, peak " + juce::String (db (r.peak (0, 2)), 1) + " dBFS");
    }
    {   // 3. Lock and capture spot 0 at 44.1 kHz: the slot holds as many samples as the prototype's (35219).
        Rig r;
        const double lockAt = r.lockAndCapture (0);
        auto& p = *r.p;
        const int len = p.slotFull (0) ? juce::roundToInt ((double) p.engine.capturedLen) : 0;
        check (lockAt > 0.2 && lockAt < 0.5 && p.slotFull (0) && p.slotName (0) == "ZONK" && len == 35219,
               "lock after " + juce::String (lockAt, 3) + " s, slot A = " + p.slotName (0) + ", " + juce::String (len) + " samples (prototype 35219)");
        const auto& t = p.spots().t[0];
        float off = 0;
        for (auto [d, id] : { std::pair<int, const char*> { 0, "depth" }, { 1, "angle" }, { 2, "pressure" }, { 3, "hum" } })
            off = std::max (off, std::abs (p.apvts.getRawParameterValue (id)->load() - (float) (t.p[d] * 100)));
        check (off < 1.0e-3f && p.foundMask() == 1 && p.engine.locked(), "the knobs settle on the spot (largest gap " + juce::String (off, 5) + "), FOUND 1, still locked");
        const float searchPk = r.peak (0, (double) r.written / r.sr);
        check (searchPk > 0.01f && searchPk <= 1.0f, "search and lock sound peak " + juce::String (db (searchPk), 1) + " dBFS");

        // play it: a chord for 1.5 s, then let go
        const double t0 = (double) r.written / r.sr;
        r.run (4.0, notes (r.sr, r.block, { { t0 + 0.0, 48, true }, { t0 + 0.0, 55, true }, { t0 + 0.0, 60, true }, { t0 + 1.5, 48, false }, { t0 + 1.5, 55, false }, { t0 + 1.5, 60, false } }));
        const float pk = r.peak (t0, t0 + 1.5), rm = r.rms (t0 + 0.2, t0 + 1.5);
        check (pk > 0.05f && pk <= 1.0f && rm > 0.01f, "chord on ZONK: peak " + juce::String (db (pk), 1) + " dBFS, RMS " + juce::String (db (rm), 1) + " dBFS");
        r.run (8.0);
        const double end = (double) r.written / r.sr;
        check (r.peak (end - 1.0, end) < 0.001f && p.engine.activeVoices() == 0, "after letting go: the last second peaks at " + juce::String (db (r.peak (end - 1.0, end)), 1) + " dBFS, voices left " + juce::String (p.engine.activeVoices()));

        // 4. The session keeps the slot, the spots and what was found.
        juce::MemoryBlock state;
        p.getStateInformation (state);
        TemasProcessor q;
        q.setStateInformation (state.getData(), (int) state.getSize());
        juce::MemoryBlock again;
        q.getStateInformation (again);
        check (q.slotFull (0) && q.slotName (0) == "ZONK" && q.seed() == 1 && q.foundMask() == 1 && again == state && state.getSize() > 90000,
               "session: slot A " + q.slotName (0) + ", seed " + juce::String (q.seed()) + ", found " + juce::String (q.foundMask()) + ", saved again byte for byte (" + juce::String ((int) state.getSize()) + " bytes)");
    }
    {   // 5. Back to a spot already in a slot: no second capture, that slot is selected.
        Rig r;
        r.lockAndCapture (0);
        auto& p = *r.p;
        set (p, "depth", 90.0f);
        r.run (0.3);
        p.selectSlot (2);
        const bool unlocked = ! p.engine.locked();
        r.lockAndCapture (0);
        r.run (0.2);
        check (unlocked && p.selectedSlot() == 0 && ! p.slotFull (1) && ! p.slotFull (2), "the same spot again: slot A selected again, B and C still empty");
        r.lockAndCapture (1);
        check (p.slotFull (1) && p.slotName (1) == TemasProcessor::spotName (p.spots().t[1].name) && p.selectedSlot() == 1 && p.foundMask() == 3,
               "a second spot goes into slot B (" + p.slotName (1) + "), FOUND 2");
        p.shuffle();
        r.run (0.05);
        check (p.seed() == 2 && p.foundMask() == 0 && p.engine.uiSeed.load() == 2 && TemasProcessor::spotName (p.spots().t[0].name) != "ZONK",
               "SHUFFLE: seed 2, FOUND 0, first spot " + TemasProcessor::spotName (p.spots().t[0].name));
    }
    {   // 6. Other rates and block sizes: lock and capture work, the slot is as long as the prototype's formula says.
        for (auto [sr, block] : { std::pair<double, int> { 48000.0, 512 }, { 96000.0, 256 }, { 44100.0, 32 }, { 44100.0, 2048 } })
        {
            Rig r (sr, block);
            const double lockAt = r.lockAndCapture (0);
            const double f0 = 40 * std::pow (2.0, r.p->spots().t[0].p[3]);
            const int want = (int) std::lround (std::lround (0.8 * f0) * sr / f0);
            check (r.p->slotFull (0) && r.p->engine.capturedLen == want && lockAt < 0.5,
                   juce::String (sr / 1000.0, 1) + " kHz, block " + juce::String (block) + ": lock after " + juce::String (lockAt, 3) + " s, " + juce::String (r.p->engine.capturedLen) + " samples (formula " + juce::String (want) + ")");
        }
    }
    {   // 7. Every preset on a locked sound: no NaN, no runaway, quiet again after.
        for (int i = 0; i < (int) TemasProcessor::presets().size(); ++i)
        {
            Rig r;
            r.lockAndCapture (0);
            r.p->loadPreset (i);
            const double t0 = (double) r.written / r.sr;
            r.run (2.5, notes (r.sr, r.block, { { t0, 36, true }, { t0 + 0.1, 43, true }, { t0 + 0.2, 52, true }, { t0 + 0.3, 60, true },
                                               { t0 + 1.5, 36, false }, { t0 + 1.5, 43, false }, { t0 + 1.5, 52, false }, { t0 + 1.5, 60, false } }));
            // The tails are the prototype's: TAIL and SYSTEM can keep a speaker buzzing for many seconds. They must end by themselves.
            double quietAt = -1.0;
            while ((double) r.written / r.sr < t0 + 75.0)
            {
                r.run (1.0);
                const double end = (double) r.written / r.sr;
                if (r.p->engine.activeVoices() == 0 && r.peak (end - 1.0, end) < 0.001f) { quietAt = end - (t0 + 1.5); break; }
            }
            const float pk = r.peak (t0, t0 + 2.5);
            check (pk > 0.01f && pk <= 1.0f && quietAt > 0.0, juce::String ("preset ") + TemasProcessor::presets()[(size_t) i].name + ": peak " + juce::String (db (pk), 1)
                   + " dBFS, RMS " + juce::String (db (r.rms (t0 + 0.4, t0 + 1.5)), 1) + " dBFS, under -60 dBFS " + (quietAt > 0 ? juce::String (quietAt, 0) + " s after the keys are let go" : juce::String ("NEVER within 75 s")));
        }
    }
    {   // 8. Load: four notes on the heaviest system with STRETCH, real time share.
        Rig r (48000.0, 512);
        r.lockAndCapture (0);
        r.load ("Orbit drone");   // PA, STRETCH 70
        const double t0 = (double) r.written / r.sr;
        const auto start = juce::Time::getMillisecondCounterHiRes();
        r.run (10.0, notes (r.sr, r.block, { { t0, 36, true }, { t0, 43, true }, { t0, 48, true }, { t0, 55, true } }));
        const double ms = juce::Time::getMillisecondCounterHiRes() - start;
        check (ms / 10000.0 < 0.5, "four notes, PA, STRETCH 70, 48 kHz: " + juce::String (100.0 * ms / 10000.0, 1) + " % of real time");
    }
    {   // 8b. The same with the small buffers one plays with, and at rest: the spring is long, and must not be worked out anew for every few samples.
        juce::String held, rest; double worst = 0, idle = 0;
        for (int block : { 32, 64, 128, 512 })
        {
            Rig r (48000.0, block);
            r.load ("Night terror");
            auto share = [&r] (double seconds) { const auto t0 = juce::Time::getMillisecondCounterHiRes(); r.run (seconds); return (juce::Time::getMillisecondCounterHiRes() - t0) / (seconds * 10.0); };
            r.run (0.5, notes (r.sr, r.block, { { 0.1, 38, true }, { 0.1, 45, true }, { 0.1, 50, true }, { 0.1, 57, true } }));
            const double a = share (4.0);
            const double off = r.now();
            r.run (0.1, notes (r.sr, r.block, { { off + 0.01, 38, false }, { off + 0.01, 45, false }, { off + 0.01, 50, false }, { off + 0.01, 57, false } }));
            for (int s = 0; s < 40 && ! (r.p->engine.activeVoices() == 0 && r.peak (r.now() - 0.5, r.now()) < 1.0e-6f); ++s) r.run (0.5);
            r.run (3.0);
            const double b = share (4.0);
            worst = std::max (worst, a); idle = std::max (idle, b);
            held << block << ": " << juce::String (a, 1) << " %  "; rest << block << ": " << juce::String (b, 1) << " %  ";
        }
        check (worst < 25.0, "small buffers, four savage notes held, share of real time: " + held);
        check (idle < 3.0, "small buffers, at rest after they have rung out: " + rest);
    }
    {   // 9. Cmd+Z / Cmd+Shift+Z (SvlUndoTests.h); the recall is a preset.
        const auto u = svl::undotest::run<TemasProcessor> ("TEMAS", [] { return std::make_unique<TemasProcessor>(); },
                                                           { { "cutoff", 12.0f }, { "tail", 88.0f }, { "orbit", 61.0f }, { "system", 2.0f } },
                                                           [] (TemasProcessor& p) { p.loadPreset (TemasProcessor::presetIndex ("Dying amp")); });
        check (u.fail == 0, "undo / redo (SvlUndoTests.h): " + juce::String (u.pass) + " of " + juce::String (u.pass + u.fail) + " undo checks passed");
    }
    {   // 10. The contact model keeps the timing measured on the jack recordings (reference/jack), and OXIDE 0 is a clean contact.
        auto stat = [] (temas::Chatter::Feel f)
        {
            temas::Rand rnd; temas::Chatter c;
            std::vector<double> on, gap;
            int64_t last = 0; bool was = false;
            const int seconds = 300;
            for (int64_t i = 0; i < (int64_t) seconds * 48000; ++i)
                if (c.step (true, f, 0, 1, 1.0 / 48000, rnd)) { (was ? on : gap).push_back ((double) (i - last) / 48.0); last = i; was = c.on; }
            auto pct = [] (std::vector<double>& v, double q) { if (v.empty()) return 0.0; std::sort (v.begin(), v.end()); return v[(size_t) (q * (double) (v.size() - 1))]; };
            return std::array<double, 4> { (double) on.size() / seconds, pct (on, 0.5), pct (gap, 0.5), pct (gap, 0.95) };
        };
        const auto a = stat ({ 40 * (1 - std::exp (-0.6)), 0.7, 0.1 });
        check (a[0] >= 15 && a[0] <= 21 && a[1] >= 7 && a[1] <= 18 && a[2] >= 2 && a[2] <= 6 && a[3] >= 16 && a[3] <= 94,
               "a touched tip at OXIDE 20: " + juce::String (a[0], 1) + " openings/s (15-21; gate.py hears about a third), closed " + juce::String (a[1], 1) + " ms (7-18), open "
               + juce::String (a[2], 1) + " ms (2-6), long gaps " + juce::String (a[3], 0) + " ms (16-94)");
        check (stat ({ 0, 0, 0 })[0] == 0.0, "OXIDE 0: a resting contact never opens");
    }
    {   // 11. SPREAD 100 pushes a contact past the edge: the note must still end when the key is let go (it hung in the prototype).
        Rig r (48000.0, 512);
        set (*r.p, "system", 1.0f); set (*r.p, "spread", 100.0f); set (*r.p, "tail", 20.0f);
        r.run (1.0, notes (r.sr, r.block, { { 0.1, 36, true }, { 0.6, 36, false } }));
        r.run (5.0);
        check (r.p->engine.activeVoices() == 0, "PHONES at SPREAD 100: the note ends, voices left " + juce::String (r.p->engine.activeVoices()));
    }
}

//==============================================================================
/** How much of a held key is no overtone of it, in dB under the whole: what folds back at the top would be. The octave below counts
    as its own, some locked sounds have a sub. What moves inside the locked sound itself is foreign too, so compare, do not judge. */
float foreign (const Rig& r, double from, int key)
{
    constexpr int order = 17, n = 1 << order;
    juce::dsp::FFT fft (order);
    std::vector<float> x ((size_t) n * 2, 0.0f);
    for (int i = 0; i < n; ++i)
    {
        const double t = juce::MathConstants<double>::twoPi * i / n;
        x[(size_t) i] = r.out.getSample (0, (int) (from * r.sr) + i) * (float) (0.35875 - 0.48829 * std::cos (t) + 0.14128 * std::cos (2 * t) - 0.01168 * std::cos (3 * t));
    }
    fft.performFrequencyOnlyForwardTransform (x.data());
    const double bin = r.sr / n;
    double all = 0, own = 0;
    for (int b = (int) (25 / bin); b < n / 2; ++b)
    {
        const double e = (double) x[(size_t) b] * x[(size_t) b];
        all += e;
        const double half = 220.0 * std::pow (2.0, (key - 69) / 12.0), h = std::round (b * bin / half);
        if (h >= 1 && std::abs (b * bin - h * half) < 5 * bin) own += e;
    }
    return 10.0f * (float) std::log10 (std::max (1.0e-12, (all - own) / std::max (1.0e-20, all)));
}

/** How far two renders are from being the same wave at another level, in dB. The volume between them may move, but only smoothly:
    in 20 ms it is a parabola, and what that cannot explain is another wave. */
float bent (const Rig& a, const Rig& b, double from, double to)
{
    const int step = (int) (0.02 * a.sr);
    double off = 0, all = 0;
    for (int at = (int) (from * a.sr); at + step <= (int) (to * a.sr); at += step)
    {
        double m[3][4] {}, bb = 0;
        for (int i = 0; i < step; ++i)
        {
            const double t = 2.0 * i / step - 1, x = a.out.getSample (0, at + i), y = b.out.getSample (0, at + i), p[3] { x, x * t, x * t * t };
            for (int r = 0; r < 3; ++r) { for (int c = 0; c < 3; ++c) m[r][c] += p[r] * p[c]; m[r][3] += p[r] * y; }
            bb += y * y;
        }
        const double right[3] { m[0][3], m[1][3], m[2][3] };
        for (int r = 0; r < 3; ++r) m[r][r] += 1.0e-12;
        for (int r = 0; r < 3; ++r) for (int k = 0; k < 3; ++k) if (k != r) { const double f = m[k][r] / m[r][r]; for (int c = 0; c < 4; ++c) m[k][c] -= f * m[r][c]; }
        double told = 0; for (int r = 0; r < 3; ++r) told += m[r][3] / m[r][r] * right[r];
        off += std::max (0.0, bb - told);
        all += bb;
    }
    return 10.0f * (float) std::log10 (std::max (1.0e-12, off / std::max (1.0e-20, all)));
}

/** HI-FI, the small music set: nothing in it may bend the sound. */
void cleanTests()
{
    using P = TemasProcessor;
    auto dB = [] (float v) { return juce::String (juce::roundToInt (v)); };
    auto held = [] (int preset, const std::vector<std::pair<const char*, float>>& more, const std::vector<int>& keys)
    {
        Rig r (48000.0, 256);
        r.p->loadPreset (preset);
        for (auto [id, v] : more) set (*r.p, id, v);
        r.run (0.2);
        std::vector<std::tuple<double, int, bool>> ev;
        for (int k : keys) ev.push_back ({ 0.25, k, true });
        r.run (4.3, notes (r.sr, r.block, ev));
        return r;
    };
    const std::vector<int> chord { 48, 55, 59, 64 };
    {   // 1. A chord played loudly is the chord played quietly, only louder. An amp that distorts makes another wave of it.
        juce::String all; float worst = -200, best = 0;
        for (int i = 0; i < P::cleanOnes; ++i)
        {
            Rig r; r.p->loadPreset (i);
            const float drive = plain (*r.p, "drive");
            auto pair = [&] (float system) { return bent (held (i, { { "system", system }, { "drive", drive - 25 } }, chord), held (i, { { "system", system }, { "drive", drive } }, chord), 0.26, 3.0); };
            const float here = pair ((float) temas::kHiFi), amp = pair (1.0f);
            all << (i ? ", " : "") << P::presets()[(size_t) i].name << " " << dB (here) << " (" << dB (amp) << ")";
            worst = std::max (worst, here); best = std::min (best, amp);
        }
        check (worst < -35.0f && best > worst + 10.0f, "a chord in HI-FI, loud against quiet, what is not the same wave, dB (in brackets: the same through PHONES): " + all);
    }
    {   // 2. Nothing touches the ceiling, whatever is played.
        juce::String all; float worst = 0;
        for (int i = 0; i < P::cleanOnes; ++i)
        {
            Rig r (48000.0, 256);
            r.p->loadPreset (i);
            set (*r.p, "level", 100.0f);
            r.run (0.2);
            std::vector<std::tuple<double, int, bool>> ev;
            for (int k = 0; k < 8; ++k) { ev.push_back ({ 0.25 + (k > 3 ? 1.0 : 0.0), 36 + 7 * k, true }); ev.push_back ({ 2.5, 36 + 7 * k, false }); }
            r.run (4.0, notes (r.sr, r.block, ev));
            const float pk = r.peak (0, 4.0);
            all << (i ? ", " : "") << juce::String (db (pk), 1);
            worst = std::max (worst, pk);
        }
        check (worst < 0.95f, "eight keys at LEVEL 10, peaks: " + all + " dBFS");
    }
    {   // 3. DRIVE only makes it louder, up to 7; at 10 the little amp gives in.
        auto at = [&] (float drive) { return held (6, { { "drive", drive } }, chord); };
        const auto a = at (20.0f);
        const float seven = bent (a, at (70.0f), 1.0, 4.0), ten = bent (a, at (100.0f), 1.0, 4.0);
        check (seven < -30 && ten > seven + 10, "DRIVE 2 against 7: not the same wave " + dB (seven) + " dB; against 10: " + dB (ten) + " dB, there it bends");
    }
    {   // 4. High keys do not fold back: what is no overtone must not grow on the way up.
        juce::String all; float worst = -200;
        for (int key : { 60, 84, 96, 108 })
        {
            const float f = foreign (held (6, { { "cutoff", 100.0f }, { "orbit", 0.0f }, { "spring", 0.0f }, { "spread", 0.0f } }, { key }), 1.0, key);
            all << dB (f) << " "; worst = std::max (worst, f);
        }
        check (worst < -33.0f, "C4, C6, C7 and C8 with the filter open, what is no overtone: " + all + "dB");
    }
    {   // 5. Eight sounds die away at once; a ninth takes the place of the oldest without a crack.
        Rig r (48000.0, 256);
        r.p->loadPreset (0);
        set (*r.p, "stretch", 0.0f); set (*r.p, "attack", 0.0f); set (*r.p, "spring", 0.0f); set (*r.p, "orbit", 0.0f);
        r.run (0.2);
        std::vector<std::tuple<double, int, bool>> ev;
        for (int k = 0; k < 9; ++k) { ev.push_back ({ 0.3 + 0.2 * k, 45 + 2 * k, true }); ev.push_back ({ 0.45 + 0.2 * k, 45 + 2 * k, false }); }
        r.run (1.85, notes (r.sr, r.block, ev));
        const int before = r.p->engine.activeVoices();
        r.run (0.15, notes (r.sr, r.block, ev));
        auto jump = [&r] (double from, double to) { float j = 0; for (int i = (int) (from * r.sr); i < (int) (to * r.sr); ++i) j = std::max (j, std::abs (r.out.getSample (0, i) - r.out.getSample (0, i - 1))); return j; };
        const float usual = jump (1.6995, 1.72), ninth = jump (1.8995, 1.92);
        check (before == 8 && r.p->engine.activeVoices() == 8 && ninth < usual * 1.6f, "a ninth note while eight are sounding: largest step " + juce::String (ninth, 3) + ", with the eighth " + juce::String (usual, 3));
    }
    {   // 6. The switch: old sessions keep their system, HI-FI comes back as HI-FI, and changing over makes no noise of its own.
        juce::MemoryBlock state;
        P a; a.loadPreset (P::presetIndex ("Orbit drone")); a.getStateInformation (state);
        P b; b.setStateInformation (state.getData(), (int) state.getSize());
        const int pa = (int) b.apvts.getRawParameterValue ("system")->load();
        a.loadPreset (P::presetIndex ("Toy organ")); a.getStateInformation (state); b.setStateInformation (state.getData(), (int) state.getSize());
        const int hifi = (int) b.apvts.getRawParameterValue ("system")->load();
        Rig r (48000.0, 128);
        r.p->loadPreset (P::presetIndex ("Blank plug"));
        for (int k = 0; k < 12; ++k) { set (*r.p, "system", (float) (k % 4)); r.run (0.05); }
        check (pa == 2 && hifi == temas::kHiFi && r.peak (0, 0.6) < 1.0e-4f, "the switch: PA comes back as " + P::systemNames[pa] + ", HI-FI as " + P::systemNames[hifi] + ", turning it in silence peaks at " + dB (db (r.peak (0, 0.6))) + " dBFS");
    }
    {   // 8. The same sound at every sample rate and buffer size.
        juce::String all; float worst = 0;
        for (int i : { 2, 4, 6 })
        {
            std::vector<float> loud;
            for (auto [sr, block] : { std::pair<double, int> { 48000.0, 256 }, { 44100.0, 64 }, { 96000.0, 1024 }, { 192000.0, 480 } })
            {
                Rig r (sr, block);
                r.p->loadPreset (i);
                for (const char* id : { "vary", "spread", "orbit" }) set (*r.p, id, 0.0f);        // no chance in it: only the rate differs
                r.run (0.2);
                const double t = (double) r.written / sr;
                r.run (1.5, notes (sr, block, { { t + 0.05, 48, true }, { t + 0.05, 55, true }, { t + 0.05, 64, true } }));
                loud.push_back (db (r.rms (t + 0.05, t + 1.4)));
            }
            for (float l : loud) worst = std::max (worst, std::abs (l - loud[0]));
            all << P::presets()[(size_t) i].name << " " << juce::String (loud[0], 1) << " / " << juce::String (loud[1], 1) << " / " << juce::String (loud[2], 1) << " / " << juce::String (loud[3], 1) << "  ";
        }
        check (worst < 1.0f, "a chord at 48, 44.1, 96 and 192 kHz, dBFS: " + all);
    }
    {   // 7. What it costs: eight voices held.
        Rig r (48000.0, 128);
        r.p->loadPreset (0);
        r.run (0.2);
        std::vector<std::tuple<double, int, bool>> ev;
        for (int k = 0; k < 8; ++k) ev.push_back ({ 0.25, 36 + 5 * k, true });
        const auto t = juce::Time::getMillisecondCounterHiRes();
        r.run (8.0, notes (r.sr, r.block, ev));
        const double share = (juce::Time::getMillisecondCounterHiRes() - t) / 80.0;
        check (share < 25.0, "HI-FI, eight notes held with STRETCH, buffers of 128: " + juce::String (share, 1) + " % of real time");
    }
}

int selftest (const juce::String& part)
{
    juce::ScopedJuceInitialiser_GUI init;
    if (part.isEmpty() || part == "engine") engineTests();
    if (part.isEmpty() || part == "havoc") havocTests();
    if (part.isEmpty() || part == "clean") cleanTests();
    if (part.isEmpty() || part == "presets") presetTests();
    std::printf ("%s: %d passed, %d failed\n", fails == 0 ? "ALL PASS" : "FAILED", passes, fails);
    return fails == 0 ? 0 : 1;
}

int renderWav (const juce::File& out, const juce::String& preset, double seconds, const juce::StringArray& more)
{
    juce::ScopedJuceInitialiser_GUI init;
    Rig r (48000.0, 512);
    if (preset.isEmpty()) r.lockAndCapture (0);
    else if (const int i = TemasProcessor::presetIndex (preset); i >= 0) { r.p->loadPreset (i); r.run (0.05); }
    else { std::printf ("no preset called %s\n", preset.toRawUTF8()); return 1; }
    const double t0 = (double) r.written / r.sr;
    std::vector<std::tuple<double, int, bool>> ev;
    juce::MidiMessageSequence tune;
    for (const auto& m : more)
    {
        if (m.contains ("=")) { set (*r.p, m.upToFirstOccurrenceOf ("=", false, false).toRawUTF8(), m.fromFirstOccurrenceOf ("=", false, false).getFloatValue()); continue; }
        for (const auto& line : juce::StringArray::fromLines (juce::File::getCurrentWorkingDirectory().getChildFile (m).loadFileAsString()))
            if (const auto w = juce::StringArray::fromTokens (line, " \t", ""); w.size() >= 4)
            {
                const double at = t0 + w[0].getDoubleValue();
                tune.addEvent (juce::MidiMessage::noteOn (1, w[2].getIntValue(), w[3].getFloatValue()).withTimeStamp (at));
                tune.addEvent (juce::MidiMessage::noteOff (1, w[2].getIntValue()).withTimeStamp (at + w[1].getDoubleValue() - 0.001));
            }
    }
    tune.sort();
    const int phrase[] { 48, 51, 55, 58, 60, 55, 51, 46 };
    for (int i = 0; i < 8; ++i) { ev.push_back ({ t0 + 0.5 * i, phrase[i], true }); ev.push_back ({ t0 + 0.5 * i + 0.38, phrase[i], false }); }
    ev.push_back ({ t0 + 4.2, 36, true }); ev.push_back ({ t0 + 4.2, 43, true }); ev.push_back ({ t0 + 6.5, 36, false }); ev.push_back ({ t0 + 6.5, 43, false });
    if (tune.getNumEvents() == 0) r.run (seconds, notes (r.sr, r.block, ev));
    else r.run (seconds, [&] (int64_t at, juce::MidiBuffer& m)
    {
        for (const auto* e : tune) if (const auto s = (int64_t) (e->message.getTimeStamp() * r.sr); s >= at && s < at + r.block) m.addEvent (e->message, (int) (s - at));
    });
    out.deleteFile();
    std::unique_ptr<juce::FileOutputStream> stream (out.createOutputStream());
    juce::WavAudioFormat wav;
    std::unique_ptr<juce::OutputStream> os (std::move (stream));
    auto w = wav.createWriterFor (os, juce::AudioFormatWriterOptions{}.withSampleRate (r.sr).withNumChannels (2).withBitsPerSample (24));
    if (w == nullptr) return 2;
    w->writeFromAudioSampleBuffer (r.out, 0, (int) r.written);
    std::printf ("wrote %s: %.1f s, peak %.1f dBFS\n", out.getFullPathName().toRawUTF8(), (double) r.written / r.sr, (double) db (r.peak (0, (double) r.written / r.sr)));
    return 0;
}

/** The engine's own states, one WAV each, to measure against the jack recordings (reference/jack). 48 kHz, PHONES. */
void writeWav (const juce::File& out, const juce::AudioBuffer<float>& b, int64_t from, int64_t len, double sr)
{
    out.deleteFile();
    std::unique_ptr<juce::OutputStream> os (out.createOutputStream().release());
    juce::WavAudioFormat wav;
    auto w = wav.createWriterFor (os, juce::AudioFormatWriterOptions{}.withSampleRate (sr).withNumChannels (2).withBitsPerSample (32)
                                         .withSampleFormat (juce::AudioFormatWriterOptions::SampleFormat::floatingPoint));
    if (w != nullptr) w->writeFromAudioSampleBuffer (b, (int) from, (int) len);
}

int renderStates (const juce::File& dir)
{
    juce::ScopedJuceInitialiser_GUI init;
    dir.createDirectory();
    auto take = [&] (const char* name, Rig& r, double from)
    {
        const int64_t a = (int64_t) (from * r.sr);
        writeWav (dir.getChildFile (juce::String (name) + ".wav"), r.out, a, r.written - a, r.sr);
        std::printf ("%s.wav %.1f s\n", name, (double) (r.written - a) / r.sr);
    };
    // search drone: far from, near to and locked on spot 0 (LISTEN on, nothing else touched)
    for (auto [name, off] : { std::pair<const char*, double> { "e01_search_far", 0.45 }, { "e02_search_mid", 0.22 }, { "e03_search_near", 0.125 } })
    {
        Rig r (48000.0, 512);
        const auto& t = r.p->spots().t[0];
        set (*r.p, "listen", 1.0f);
        set (*r.p, "depth", (float) ((t.p[0] + off) * 100)); set (*r.p, "angle", (float) (t.p[1] * 100));
        set (*r.p, "pressure", (float) (t.p[2] * 100)); set (*r.p, "hum", (float) (t.p[3] * 100));
        r.run (6.0);
        take (name, r, 1.0);
    }
    {
        Rig r (48000.0, 512);
        r.lockAndCapture (0);
        set (*r.p, "listen", 1.0f);
        const double t0 = (double) r.written / r.sr;
        r.run (4.0);
        take ("e04_search_locked", r, t0);
    }
    // a held note in each contact zone, no slot (a plain tone in SIGNAL), then let go
    for (auto [name, contact] : { std::pair<const char*, float> { "e05_note_buzz", 30.0f }, { "e06_note_ground", 75.0f }, { "e07_note_signal_locked", 95.0f } })
    {
        Rig r (48000.0, 512);
        if (contact > 90.0f) r.lockAndCapture (0);
        set (*r.p, "contact", contact);
        const double t0 = (double) r.written / r.sr + 0.2;
        r.run (6.0, notes (r.sr, r.block, { { t0, 36, true }, { t0 + 3.0, 36, false } }));
        take (name, r, t0 - 0.2);
    }
    {   // plugging in and out: four taps on a locked slot, contact 95 (the key goes through every zone)
        Rig r (48000.0, 512);
        r.lockAndCapture (0);
        const double t0 = (double) r.written / r.sr + 0.2;
        std::vector<std::tuple<double, int, bool>> ev;
        for (int i = 0; i < 4; ++i) { ev.push_back ({ t0 + 1.4 * i, 36, true }); ev.push_back ({ t0 + 1.4 * i + 0.7, 36, false }); }
        r.run (7.0, notes (r.sr, r.block, ev));
        take ("e08_plug_taps", r, t0 - 0.2);
    }
    return 0;
}
} // namespace

int main (int argc, char** argv)
{
    if (argc > 1 && juce::String (argv[1]) == "--selftest") return selftest (argc > 2 ? juce::String (argv[2]) : juce::String());
    if (argc > 2 && juce::String (argv[1]) == "--states") return renderStates (juce::File::getCurrentWorkingDirectory().getChildFile (argv[2]));
    if (argc > 1) return renderWav (juce::File (juce::File::getCurrentWorkingDirectory().getChildFile (argv[1])), argc > 2 ? juce::String::fromUTF8 (argv[2]) : juce::String(), argc > 3 ? std::atof (argv[3]) : 12.0, juce::StringArray (argv + std::min (argc, 4), argc - std::min (argc, 4)));
    std::printf ("render --selftest | render <out.wav> [preset name] [seconds] [tune.txt] [id=value ...]\n");
    return 1;
}
