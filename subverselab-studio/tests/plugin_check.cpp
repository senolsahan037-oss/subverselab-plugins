/*  plugin_check: the JING FANG processor against the raw renderer, offline (no host, no screen).

        plugin_check [--root <studio folder>] [--svl <path to build/svl>] [--only <section>] [--part <k>/<n>]

    --only runs one group: 1 the presets against svl, 2 everything up to the licence gate, 7 the short presses, 8 stuck notes, the
    pedal and the host's clock, 10 SAVE, 11 the tail, 12 the selectors, 13 the lists in a VST3 host, 14 the desktop app's sound card.
    --part k/n takes every n-th preset of group 1, so the
    presets can be checked side by side.

    1. Every factory preset: the same notes rendered through the processor (MIDI at the exact sample, blocks of 512) and through
       `svl render` (24-bit WAV). Compared as 24-bit integers: identical, or the difference is reported (max |diff| in LSB, the
       first differing sample).
    2. Block-size independence of the processor (64 / 333 / 4096 vs 512).
    3. State: getState -> a new processor -> the same exact values; the state is a preset file `svl` reads (0 warnings); the
       loaded preset's values (double-click targets) survive.
    4. Host parameter move reaches the engine; preset load reaches the engine exactly (not through the 0..1 round trip).
    5. Keyswitch: micro + keyswitch on; a keyswitch key moves its pitch class, never sounds, and is written back to the host
       parameter.
    6. Panel notes: a row note plays key + steps x 12 / edo (checked against svl::Engine::noteOnPitch); normal-mode panel note =
       the MIDI note.
    Exit code 0 only if every check held.
*/
#include <set>
#include <map>
#include <thread>
#include <atomic>
#include <JuceHeader.h>
#include "PluginProcessor.h"
#include "FactoryPresets.h"
#include "MidiClip.h"
#include "SoundCard.h"
#include "Ui.h"
#include "../Licensing/GrantKey.h"
#include <cstdio>

namespace
{
int gPass = 0, gFail = 0;
void check (bool ok, const juce::String& what)
{
    std::printf ("[%s] %s\n", ok ? "PASS" : "FAIL", what.toRawUTF8());
    std::fflush (stdout);
    ok ? ++gPass : ++gFail;
}

struct Note { float pitch, vel; double start, len; };

std::vector<Note> loadNotes (const juce::File& f)
{
    std::vector<Note> out;
    juce::StringArray lines; lines.addLines (f.loadFileAsString());
    for (auto l : lines)
    {
        l = l.upToFirstOccurrenceOf ("#", false, false).trim();
        juce::StringArray t; t.addTokens (l, " \t", ""); t.removeEmptyStrings();
        if (t.size() >= 4) out.push_back ({ t[0].getFloatValue(), t[1].getFloatValue(), t[2].getDoubleValue(), t[3].getDoubleValue() });
    }
    return out;
}

struct Stereo { std::vector<int> l, r; };   // 24-bit integer samples

int q24 (float x)
{
    double v = x;
    if (v > 1.0) v = 1.0; else if (v < -1.0) v = -1.0;
    return (int) std::lround (v * 8388607.0);
}

bool readWav24 (const juce::File& f, Stereo& s)
{
    juce::MemoryBlock mb;
    if (! f.loadFileAsData (mb) || mb.getSize() < 44) return false;
    const auto* d = static_cast<const unsigned char*> (mb.getData());
    size_t p = 12;
    while (p + 8 <= mb.getSize())
    {
        const juce::String id (reinterpret_cast<const char*> (d + p), 4);
        const uint32_t len = (uint32_t) d[p + 4] | ((uint32_t) d[p + 5] << 8) | ((uint32_t) d[p + 6] << 16) | ((uint32_t) d[p + 7] << 24);
        if (id == "data")
        {
            const size_t frames = len / 6;
            for (size_t i = 0; i < frames; ++i)
                for (int c = 0; c < 2; ++c)
                {
                    const unsigned char* b = d + p + 8 + i * 6 + (size_t) c * 3;
                    int v = (int) b[0] | ((int) b[1] << 8) | ((int) b[2] << 16);
                    if (v & 0x800000) v -= 0x1000000;
                    (c == 0 ? s.l : s.r).push_back (v);
                }
            return true;
        }
        p += 8 + len;
    }
    return false;
}

/** the notes through the processor, as `svl render` places them: velocity / 127, on and off at the rounded sample, sorted stably */
std::vector<float> renderProcessor (JingFangProcessor& proc, const std::vector<Note>& notes, int sr, int block, double tail, std::vector<float>* right = nullptr)
{
    struct Ev { long at; bool on; int key; int vel; };
    std::vector<Ev> evs;
    long lastOff = 0;
    for (const auto& n : notes)
    {
        const long on = std::lround (n.start * sr), off = std::lround ((n.start + n.len) * sr);
        evs.push_back ({ on, true, (int) n.pitch, (int) std::lround (n.vel) });
        evs.push_back ({ off, false, (int) n.pitch, 0 });
        lastOff = std::max (lastOff, off);
    }
    std::stable_sort (evs.begin(), evs.end(), [] (const Ev& a, const Ev& b) { return a.at < b.at; });
    const long total = lastOff + std::lround (tail * sr);
    // as `svl render --tail 4`: where the notes and the 4 s tail end, the block is cut and the patterns stop (arp, seq, drums
    // off); the tails ring on
    const long stopAt = lastOff + std::lround (4.0 * sr);
    proc.setRateAndBufferSizeDetails (sr, block);
    proc.prepareToPlay (sr, block);
    std::vector<float> L ((size_t) total), Rr ((size_t) total);
    juce::AudioBuffer<float> buf (2, block);
    size_t k = 0;
    for (long pos = 0, n = 0; pos < total; pos += n)
    {
        n = std::min ((long) block, total - pos);
        if (pos < stopAt) n = std::min (n, stopAt - pos);
        if (pos == stopAt)
            for (auto id : { "arp.on", "seq.on", "drums.on" })
                if (auto* hp = proc.apvts.getParameter (id)) hp->setValueNotifyingHost (0.0f);
        buf.setSize (2, n, false, false, true);
        juce::MidiBuffer midi;
        while (k < evs.size() && evs[k].at < pos + n)
        {
            const auto& e = evs[k++];
            midi.addEvent (e.on ? juce::MidiMessage::noteOn (1, e.key, (juce::uint8) juce::jlimit (1, 127, e.vel))
                                : juce::MidiMessage::noteOff (1, e.key), (int) (e.at - pos));
        }
        proc.processBlock (buf, midi);
        std::copy (buf.getReadPointer (0), buf.getReadPointer (0) + n, L.begin() + pos);
        std::copy (buf.getReadPointer (1), buf.getReadPointer (1) + n, Rr.begin() + pos);
    }
    if (right != nullptr) *right = Rr;
    return L;
}

juce::String noteFileFor (const juce::String& family)
{
    if (family == "Drums - Kick") return "drum_kick.txt";
    if (family == "Drums - Snare") return "drum_snare.txt";
    if (family == "Drums - Hat") return "drum_hat.txt";
    if (family == "Bass - 808") return "bass_808.txt";
    if (family == "Bass") return "saw_bass.txt";
    if (family == "Pad") return "pad.txt";
    if (family.startsWith ("Keys")) return "keys.txt";
    if (family == "Guitar") return "ks_string.txt";
    return "pluck.txt";
}

// Sound cards that exist only here, to see which rate and block the desktop app opens them with
struct InventedCard : juce::AudioIODevice
{
    struct Spec { double rate = 48000; juce::Array<double> rates { 32000, 44100, 48000, 96000 }; juce::Array<int> blocks { 16, 32, 64, 128, 256, 512, 1024 }; int opened = 0; };
    InventedCard (const juce::String& n, Spec& sp) : juce::AudioIODevice (n, "Invented"), spec (sp) {}
    juce::StringArray getOutputChannelNames() override { return { "1", "2" }; }
    juce::StringArray getInputChannelNames() override { return {}; }
    juce::Array<double> getAvailableSampleRates() override { return spec.rates; }
    juce::Array<int> getAvailableBufferSizes() override { return spec.blocks; }
    int getDefaultBufferSize() override { return 512; }
    juce::String open (const juce::BigInteger&, const juce::BigInteger& out, double r, int b) override { spec.rate = r; size = b; outs = out; on = true; ++spec.opened; return {}; }
    void close() override { on = false; }
    bool isOpen() override { return on; }
    void start (juce::AudioIODeviceCallback* c) override { if (c != nullptr) c->audioDeviceAboutToStart (this); cb = c; }
    void stop() override { if (cb != nullptr) std::exchange (cb, nullptr)->audioDeviceStopped(); }
    bool isPlaying() override { return cb != nullptr; }
    juce::String getLastError() override { return {}; }
    int getCurrentBufferSizeSamples() override { return size; }
    double getCurrentSampleRate() override { return spec.rate; }
    int getCurrentBitDepth() override { return 24; }
    juce::BigInteger getActiveOutputChannels() const override { return outs; }
    juce::BigInteger getActiveInputChannels() const override { return {}; }
    int getOutputLatencyInSamples() override { return 0; }
    int getInputLatencyInSamples() override { return 0; }
    juce::AudioWorkgroup getWorkgroup() const override { ++asked; return {}; }
    mutable int asked = 0;
    Spec& spec; int size = 0; bool on = false; juce::BigInteger outs; juce::AudioIODeviceCallback* cb = nullptr;
};

struct InventedCards : juce::AudioIODeviceType
{
    InventedCards() : juce::AudioIODeviceType ("Invented") {}
    void scanForDevices() override {}
    juce::StringArray getDeviceNames (bool in) const override { return in ? juce::StringArray() : plugged; }
    int getDefaultDeviceIndex (bool) const override { return 0; }
    int getIndexOfDevice (juce::AudioIODevice* d, bool) const override { return d != nullptr ? plugged.indexOf (d->getName()) : -1; }
    bool hasSeparateInputsAndOutputs() const override { return true; }
    juce::AudioIODevice* createDevice (const juce::String& out, const juce::String&) override { return plugged.contains (out) ? new InventedCard (out, specs[out]) : nullptr; }
    void unplug (const juce::String& n) { plugged.removeString (n); callDeviceChangeListeners(); }
    juce::StringArray plugged; std::map<juce::String, InventedCard::Spec> specs;
};

struct CardRig : juce::AudioDeviceManager
{
    explicit CardRig (juce::StringArray plugged) { getAvailableDeviceTypes(); cards->plugged = plugged; }
    void createAudioDeviceTypes (juce::OwnedArray<juce::AudioIODeviceType>& l) override { l.add (cards = new InventedCards()); }
    juce::String now()
    {
        juce::MessageManager::getInstance()->runDispatchLoopUntil (30);
        auto* d = getCurrentAudioDevice();
        return d != nullptr ? d->getName() + " " + juce::String (juce::roundToInt (d->getCurrentSampleRate())) + " Hz " + juce::String (d->getCurrentBufferSizeSamples()) : juce::String ("none");
    }
    int opened() { int n = 0; for (auto& [name, sp] : cards->specs) n += sp.opened; return n; }
    InventedCards* cards = nullptr;
};
} // namespace

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI gui;
    juce::File root = juce::File::getCurrentWorkingDirectory();
    juce::File svlBin;
    int only = 0, part = 0, parts = 1;
    for (int i = 1; i + 1 < argc; ++i)
    {
        const juce::String a (argv[i]);
        if (a == "--root") root = juce::File (juce::String (argv[++i]));
        else if (a == "--svl") svlBin = juce::File (juce::String (argv[++i]));
        else if (a == "--only") only = juce::String (argv[++i]).getIntValue();
        else if (a == "--part")
        {
            const juce::String q (argv[++i]);
            part = q.upToFirstOccurrenceOf ("/", false, false).getIntValue() - 1;
            parts = juce::jmax (1, q.fromFirstOccurrenceOf ("/", false, false).getIntValue());
        }
    }
    if (svlBin == juce::File()) svlBin = root.getChildFile ("build/svl");
    const auto outDir = root.getChildFile ("out/plugin_check");
    outDir.createDirectory();
    std::printf ("plugin_check: root %s, svl %s\n", root.getFullPathName().toRawUTF8(), svlBin.getFullPathName().toRawUTF8());
    check (svlBin.existsAsFile(), "build/svl exists");

    constexpr int sr = 44100;
    // ---- 1. every factory preset against `svl render`
    if (only == 0 || only == 1)
    {
        auto files = root.getChildFile ("presets").findChildFiles (juce::File::findFiles, true, "*.xml");
        files.sort();
        JingFangProcessor probe;
        // compiled in = the files; in the list = all of them but FARABI's measurement trials ("Wind ney exact / live" ..., 22 Dec), and nothing else is left out
        std::set<juce::String> listed; int out = 0; juce::StringArray lost;
        for (const auto& e : probe.presets()) if (e.factory) listed.insert (e.family + "/" + e.name);
        for (const auto& f : files)
        {
            svl::Preset q;
            if (! svl::presetFromXml (f.loadFileAsString().toStdString(), q)) { lost.add (f.getFileName() + " (unreadable)"); continue; }
            const juce::String fam (q.meta.family), name (q.meta.name);
            if (listed.count (fam + "/" + name) > 0) continue;
            if (fam == "FARABI" && (name.endsWith (" exact") || name.endsWith (" live"))) ++out; else lost.add (fam + "/" + name);
        }
        check (FactoryPresets::namedResourceListSize == files.size() && lost.isEmpty() && out == 16 && (int) listed.size() + out == files.size(),
               "factory presets compiled in = files in presets/ (" + juce::String (FactoryPresets::namedResourceListSize) + " / " + juce::String (files.size()) + "); in the list "
                   + juce::String ((int) listed.size()) + ", measurement trials left out " + juce::String (out) + ", missing: " + (lost.isEmpty() ? juce::String ("none") : lost.joinIntoString (", ")));
        int identical = 0, number = -1, mine = 0;
        for (const auto& f : files)
        {
            if (++number % parts != part) continue;
            ++mine;
            svl::Preset pr;
            svl::loadPreset (f.getFullPathName().toStdString(), pr);
            const auto notesFile = root.getChildFile ("notes").getChildFile (noteFileFor (pr.meta.family));
            const auto notes = loadNotes (notesFile);
            const auto wav = outDir.getChildFile (f.getFileNameWithoutExtension().replaceCharacter (' ', '_') + "_svl.wav");
            juce::ChildProcess cp;
            juce::StringArray cmd { svlBin.getFullPathName(), "render", "--preset", f.getFullPathName(), "--notes", notesFile.getFullPathName(),
                                    "--out", wav.getFullPathName(), "--sr", "44100", "--block", "512", "--tail", "4", "--every-press", "1" };   // the plug-in keeps short presses
            const bool ran = cp.start (cmd) && cp.waitForProcessToFinish (60000) && cp.getExitCode() == 0;
            Stereo ref;
            if (! ran || ! readWav24 (wav, ref)) { check (false, f.getFileName() + ": svl render failed"); continue; }

            JingFangProcessor proc;
            proc.loadPresetXml (f.loadFileAsString());
            std::vector<float> R;
            // svl renders until the tail is silent (up to 60 s): render the plug-in at least as long as the svl file
            const auto L = renderProcessor (proc, notes, sr, 512, juce::jmax (4.0, (double) ref.l.size() / sr + 0.1), &R);
            long maxDiff = 0, firstDiff = -1, beyond = 0;
            const size_t n = ref.l.size();
            for (size_t i = 0; i < std::min (n, L.size()); ++i)
            {
                const long d = std::max (std::labs ((long) q24 (L[i]) - ref.l[i]), std::labs ((long) q24 (R[i]) - ref.r[i]));
                if (d > 0 && firstDiff < 0) firstDiff = (long) i;
                maxDiff = std::max (maxDiff, d);
            }
            for (size_t i = n; i < L.size(); ++i) if (q24 (L[i]) != 0 || q24 (R[i]) != 0) ++beyond;   // svl trims the silent tail
            const bool same = maxDiff == 0 && firstDiff < 0 && beyond == 0 && L.size() >= n;
            if (same) ++identical;
            juce::String what;
            what << pr.meta.family << " / " << pr.meta.name << " (" << notesFile.getFileName() << ", " << (int) n << " frames): ";
            if (same) what << "identical to svl render (24-bit)";
            else what << "max diff " << (int) maxDiff << " LSB, first at sample " << (int) firstDiff << ", " << (int) beyond << " non-zero samples after the svl file ends";
            check (same, what);
        }
        std::printf ("  presets identical: %d / %d (of %d)\n", identical, mine, files.size());
        // negative control: the comparison must see a difference when the sounds differ (Glass Pluck vs svl's Saw Pluck file)
        if (outDir.getChildFile ("Saw_Pluck_svl.wav").existsAsFile())
        {
            Stereo ref;
            readWav24 (outDir.getChildFile ("Saw_Pluck_svl.wav"), ref);
            JingFangProcessor proc;
            proc.loadPresetXml (root.getChildFile ("presets/Pluck/Glass Pluck.xml").loadFileAsString());
            const auto L = renderProcessor (proc, loadNotes (root.getChildFile ("notes/pluck.txt")), sr, 512, 4.0);
            long maxDiff = 0;
            for (size_t i = 0; i < std::min (ref.l.size(), L.size()); ++i) maxDiff = std::max (maxDiff, std::labs ((long) q24 (L[i]) - ref.l[i]));
            check (! ref.l.empty() && maxDiff > 1000, "negative control: Glass Pluck vs Saw Pluck's svl file differ (max " + juce::String ((int) maxDiff) + " LSB)");
        }
    }

    // ---- 2. block sizes through the processor
    if (only == 0 || only == 2)
    {
    {
        const auto f = root.getChildFile ("presets/Pluck/Saw Pluck.xml");
        const auto notes = loadNotes (root.getChildFile ("notes/pluck.txt"));
        JingFangProcessor a; a.loadPresetXml (f.loadFileAsString());
        const auto ref = renderProcessor (a, notes, sr, 512, 1.0);
        for (int b : { 64, 333, 4096 })
        {
            JingFangProcessor p; p.loadPresetXml (f.loadFileAsString());
            const auto x = renderProcessor (p, notes, sr, b, 1.0);
            float d = 0;
            for (size_t i = 0; i < ref.size(); ++i) d = std::max (d, std::abs (x[i] - ref[i]));
            check (d == 0.0f, "block " + juce::String (b) + " vs 512: max difference " + juce::String (d));
        }
    }

    // ---- 3. state
    {
        JingFangProcessor a;
        a.loadPresetXml (root.getChildFile ("presets/Pad/Warm Pad.xml").loadFileAsString());
        auto* cut = a.apvts.getParameter ("filter.cutoff");
        cut->setValueNotifyingHost (cut->convertTo0to1 (1234.0f));
        a.setRateAndBufferSizeDetails (sr, 512); a.prepareToPlay (sr, 512);
        juce::AudioBuffer<float> buf (2, 512); juce::MidiBuffer m; a.processBlock (buf, m);
        juce::MemoryBlock st; a.getStateInformation (st);
        JingFangProcessor b;
        b.setStateInformation (st.getData(), (int) st.getSize());
        int diffs = 0;
        for (int i = 0; i < svl::kNumParams; ++i) if (a.exactValue (i) != b.exactValue (i)) ++diffs;
        check (diffs == 0, "state round trip: " + juce::String (diffs) + " of " + juce::String (svl::kNumParams) + " values differ");
        svl::Preset rp;
        const bool readable = svl::presetFromXml (st.toString().toStdString(), rp);
        check (readable && rp.warnings.empty(), "the state is a preset file svl reads (" + juce::String ((int) rp.warnings.size()) + " warnings)");
        check (b.currentName() == "Warm Pad" && b.currentFamily() == "Pad", "state keeps the preset name and family");
        check (std::abs (b.loadedValue ("filter.cutoff") - a.loadedValue ("filter.cutoff")) < 1.0e-6f && std::abs (b.exactValue (svl::FLT_CUTOFF) - a.exactValue (svl::FLT_CUTOFF)) < 1.0e-6f
                   && std::abs (b.loadedValue ("filter.cutoff") - b.exactValue (svl::FLT_CUTOFF)) > 1.0f,
               "state keeps the loaded preset's values (double-click target " + juce::String (b.loadedValue ("filter.cutoff")) + " Hz, playing "
                   + juce::String (b.exactValue (svl::FLT_CUTOFF)) + " Hz)");
        check (b.isModified(), "restored state shows modified");
    }
    {   // a knob turned while the host processes no audio (its engine is off, the device is switched off): the saved song has it (22 Dec: it was missing, 1.4.0 too)
        JingFangProcessor a, b, c;
        const auto pad = root.getChildFile ("presets/Pad/Warm Pad.xml").loadFileAsString();
        a.loadPresetXml (pad);
        const bool clean = ! a.isModified();
        for (auto [id, v] : { std::pair<const char*, float> { "filter.cutoff", 1234.0f }, { "osc1.type", 2.0f }, { "drums.t1.s1", 1.0f } }) { auto* x = a.apvts.getParameter (id); x->setValueNotifyingHost (x->convertTo0to1 (v)); }
        auto three = [] (JingFangProcessor& q) { return juce::String (juce::roundToInt (q.exactValue (svl::FLT_CUTOFF))) + " Hz, " + q.apvts.getParameter ("osc1.type")->getCurrentValueAsText() + ", " + q.apvts.getParameter ("drums.t1.s1")->getCurrentValueAsText(); };
        const auto shown = three (a);
        juce::MemoryBlock st; a.getStateInformation (st); b.setStateInformation (st.getData(), (int) st.getSize());
        check (clean && shown == "1234 Hz, square, on" && three (b) == shown && a.isModified() && b.isModified(), "no audio running: a turned knob is in the saved song (" + shown + " / reopened " + three (b) + ")");
        // the engine gets it with the first block, a preset picked afterwards is the preset, exactly
        a.setRateAndBufferSizeDetails (sr, 512); a.prepareToPlay (sr, 512);
        juce::AudioBuffer<float> buf (2, 512); juce::MidiBuffer m; a.processBlock (buf, m);
        check (std::abs (a.engineParamsForTest()[svl::FLT_CUTOFF] - 1234.0f) < 0.5f, "  and the engine plays it from the first block (" + juce::String (a.engineParamsForTest()[svl::FLT_CUTOFF], 1) + " Hz)");
        c.loadPresetXml (pad); int off = 0;
        { auto* x = b.apvts.getParameter ("filter.reso"); x->setValueNotifyingHost (0.9f); } b.loadPresetXml (pad);
        for (int i = 0; i < svl::kNumParams; ++i) if (i != svl::SEQ_SOURCE && i != svl::DRUMS_SOURCE && b.exactValue (i) != c.exactValue (i)) ++off;
        check (off == 0 && ! b.isModified(), "  and a preset picked after it is the preset, to the last digit (" + juce::String (off) + " values differ)");
    }
    {   // PATTERN / MIDI of SEQ and DRUM belong to the project (22 Dec: a reopened song read PATTERN again, 1.4.0 too)
        auto song = [&] (float seq, float drums)
        {
            JingFangProcessor a;
            for (auto [id, v] : { std::pair<const char*, float> { "daw.seq", seq }, { "daw.drums", drums } }) a.apvts.getParameter (id)->setValueNotifyingHost (v);
            a.setRateAndBufferSizeDetails (sr, 512); a.prepareToPlay (sr, 512);
            juce::AudioBuffer<float> buf (2, 512); juce::MidiBuffer m; a.processBlock (buf, m);
            juce::MemoryBlock st; a.getStateInformation (st); return st;
        };
        auto opened = [&] (JingFangProcessor& q, const juce::MemoryBlock& st)   // what the unit holds, what the host reads, and what it saves again
        {
            q.setStateInformation (st.getData(), (int) st.getSize());
            juce::String s; for (int i : { (int) svl::SEQ_SOURCE, (int) svl::DRUMS_SOURCE }) s << (int) q.exactValue (i);
            for (auto* id : { "daw.seq", "daw.drums" }) s << juce::roundToInt (q.apvts.getRawParameterValue (id)->load());
            juce::MemoryBlock again; q.getStateInformation (again); const auto x = again.toString();
            for (auto* id : { "daw.seq", "daw.drums" }) s << (x.contains (juce::String ("<param id=\"") + id + "\" value=\"midi\"") ? 1 : 0);
            return s;
        };
        JingFangProcessor n1, n2, n3; const auto both = opened (n1, song (1, 1)), one = opened (n2, song (0, 1)), other = opened (n3, song (1, 0));
        check (both == "111111" && one == "010101" && other == "101010", "a project keeps PATTERN / MIDI of SEQ and DRUM (both on MIDI " + both + ", DRUM only " + one + ", SEQ only " + other + ")");
        const auto back = opened (n1, song (0, 0));
        check (back == "000000", "a project on PATTERN opened in a unit on MIDI reads PATTERN (" + back + ")");
        juce::MemoryBlock st = song (1, 1); n2.setStateInformation (st.getData(), (int) st.getSize()); n2.loadPresetIndex (3);
        check (n2.exactValue (svl::SEQ_SOURCE) > 0.5f && n2.exactValue (svl::DRUMS_SOURCE) > 0.5f, "a preset picked in the reopened project leaves both on MIDI");
    }

    // ---- 4. host moves and exact preset values
    {
        JingFangProcessor p;
        p.loadPresetXml (root.getChildFile ("presets/Pluck/Saw Pluck.xml").loadFileAsString());
        p.setRateAndBufferSizeDetails (sr, 256); p.prepareToPlay (sr, 256);
        juce::AudioBuffer<float> buf (2, 256); juce::MidiBuffer m; p.processBlock (buf, m);
        svl::Preset pr; svl::loadPreset (root.getChildFile ("presets/Pluck/Saw Pluck.xml").getFullPathName().toStdString(), pr);
        int off = 0;
        for (int i = 0; i < svl::kNumParams; ++i) if (p.engineParamsForTest()[i] != svl::clampParam (i, pr.params[i])) ++off;
        check (off == 0, "engine plays the preset's exact values (" + juce::String (off) + " differ)");
        auto* res = p.apvts.getParameter ("filter.reso");
        res->setValueNotifyingHost (0.77f);
        p.processBlock (buf, m);
        const float want = res->convertFrom0to1 (0.77f);
        check (std::abs (p.engineParamsForTest()[svl::FLT_RESO] - want) < 1.0e-6f, "a host move reaches the engine (reso " + juce::String (p.engineParamsForTest()[svl::FLT_RESO], 4) + ")");
        check (p.engineParamsForTest()[svl::FLT_CUTOFF] == pr.params[svl::FLT_CUTOFF], "untouched parameters keep their exact value");
    }

    // ---- 5. an old project saved on MICRO (owner 27 Dec 2026, "2": NORMAL and MICRO both go): it opens without an error, every MIDI key
    // plays its piano pitch (0.00 ct), the keyswitch keys sound as notes and write no row. Proof by samples: the same MIDI through a project
    // saved on NORMAL with no rows moved is identical, sample for sample, and the engine's pitch of each key is the key itself
    {
        auto render = [&] (bool oldMicro, float* worstCt)
        {
            JingFangProcessor a;
            a.loadPresetXml (root.getChildFile ("presets/Pluck/Saw Pluck.xml").loadFileAsString());
            auto set = [&] (const char* id, float v) { auto* q = a.apvts.getParameter (id); q->setValueNotifyingHost (q->convertTo0to1 (v)); };
            if (oldMicro) { set ("tuning.mode", 1); set ("tuning.row.e", 0); set ("tuning.row.gb", 2); set ("tuning.row.b", 0); set ("tuning.keyswitch", 1); set ("tuning.keyswitch_low", 24); }
            juce::MemoryBlock st; a.getStateInformation (st);
            JingFangProcessor p;
            p.setStateInformation (st.getData(), (int) st.getSize());
            p.setRateAndBufferSizeDetails (sr, 512); p.prepareToPlay (sr, 512);
            juce::AudioBuffer<float> buf (2, 512); juce::MidiBuffer m;
            int at = 0;
            for (int k : { 64, 66, 59, 28, 45, 52, 71 }) m.addEvent (juce::MidiMessage::noteOn (1, k, (juce::uint8) 100), (at++) * 40);
            std::vector<float> out;
            for (int b = 0; b < 60; ++b)
            {
                p.processBlock (buf, m); m.clear();
                out.insert (out.end(), buf.getReadPointer (0), buf.getReadPointer (0) + 512);
                out.insert (out.end(), buf.getReadPointer (1), buf.getReadPointer (1) + 512);
            }
            p.runMessageWorkForTest();
            float w = 0; for (int k = 0; k < 128; ++k) w = std::max (w, std::abs (p.engineForTest().keyPitch (k) - (float) k) * 100.0f);
            if (worstCt != nullptr) *worstCt = w;
            if (oldMicro)
                check (p.exactValue (svl::TUNE_MODE) == 0.0f && juce::roundToInt (p.apvts.getRawParameterValue ("tuning.row.e")->load()) == 0
                           && juce::roundToInt (p.apvts.getRawParameterValue ("tuning.row.a")->load()) == 1,
                       "an old MICRO project opens on piano pitch: tuning mode " + juce::String (p.exactValue (svl::TUNE_MODE)) + " for the sound, its saved rows kept (E row "
                           + juce::String (p.apvts.getRawParameterValue ("tuning.row.e")->load()) + "), no keyswitch wrote a row (A row " + juce::String (p.apvts.getRawParameterValue ("tuning.row.a")->load()) + ")");
            return out;
        };
        float ctOld = 99, ctNew = 99;
        const auto old = render (true, &ctOld), plain = render (false, &ctNew);
        float d = 0, peak = 0; for (size_t i = 0; i < old.size(); ++i) { d = std::max (d, std::abs (old[i] - plain[i])); peak = std::max (peak, std::abs (old[i])); }
        check (old.size() == plain.size() && d == 0.0f && peak > 0.01f && ctOld == 0.0f && ctNew == 0.0f,
               "old MICRO project (E, B low, F# high, keyswitch on 24): MIDI E4 F#4 B3 E1 A2 E3 B4 sound identical to a NORMAL project (max diff " + juce::String (d)
                   + ", peak " + juce::String (peak, 3) + "); every key's pitch off the piano: " + juce::String (ctOld, 2) + " ct");
    }

    // ---- 6. panel notes
    {
        auto renderPanel = [&] (int row, bool normalMidi)
        {
            JingFangProcessor p;
            p.loadPresetXml (root.getChildFile ("presets/Pluck/Saw Pluck.xml").loadFileAsString());
            p.setRateAndBufferSizeDetails (sr, 512); p.prepareToPlay (sr, 512);
            p.uiNoteOn (64, normalMidi ? -1 : row, 100.0f / 127.0f);
            std::vector<float> out;
            juce::AudioBuffer<float> buf (2, 512); juce::MidiBuffer m;
            for (int b = 0; b < 40; ++b) { p.processBlock (buf, m); out.insert (out.end(), buf.getReadPointer (0), buf.getReadPointer (0) + 512); }
            return out;
        };
        auto renderEngine = [&] (float pitch, bool key)
        {
            svl::Preset pr; svl::loadPreset (root.getChildFile ("presets/Pluck/Saw Pluck.xml").getFullPathName().toStdString(), pr);
            svl::Engine e; e.setParams (pr.params, true); e.prepare (sr);
            if (key) e.noteOn (64, 100.0f / 127.0f, 0); else e.noteOnPitch (pitch, 100.0f / 127.0f, 2000, 0);
            std::vector<float> out, L (512), R (512);
            for (int b = 0; b < 40; ++b) { e.process (L.data(), R.data(), 512); out.insert (out.end(), L.begin(), L.end()); }
            return out;
        };
        auto maxd = [] (const std::vector<float>& a, const std::vector<float>& b) { float d = 0; for (size_t i = 0; i < a.size(); ++i) d = std::max (d, std::abs (a[i] - b[i])); return d; };
        const float dKey = maxd (renderPanel (1, true), renderEngine (64, true));
        check (dKey == 0.0f, "panel key in normal mode = MIDI note (max diff " + juce::String (dKey) + ")");
        const float low = 64.0f - 1.0f * 12.0f / 53.0f;
        const float dLow = maxd (renderPanel (0, false), renderEngine (low, false));
        check (dLow == 0.0f, "panel low row = key - 1 step of 53 (" + juce::String (low, 5) + " st; max diff " + juce::String (dLow) + ")");
        const float dUp = maxd (renderPanel (2, false), renderEngine (64.0f + 12.0f / 53.0f, false));
        check (dUp == 0.0f, "panel high row = key + 1 step of 53 (max diff " + juce::String (dUp) + ")");
    }

    // ---- preset synthesizer: each panel from its own preset slot
    {
        JingFangProcessor a;
        const auto& list = a.presets();
        check (list.size() > 20, "preset list for the slots (" + juce::String ((int) list.size()) + ")");
        int unmapped = 0;
        for (const auto& id : JingFangProcessor::paramIds())
            if (JingFangProcessor::sectionOf (id.toStdString()) < 0 && ! id.startsWith ("lfo") && ! id.startsWith ("mod") && ! id.startsWith ("daw.")) { ++unmapped; std::printf ("  no panel: %s\n", id.toRawUTF8()); }
        check (unmapped == 0, "every panel parameter belongs to a slot (only LFOs, cables and the DAW's PATTERN / MIDI stay outside)");
        const int i5 = 4, i9 = 8, i17 = 16;
        a.loadPresetIndex (i5);
        bool allFive = true;
        for (int sct = 0; sct < JingFangProcessor::kNumSections; ++sct) allFive = allFive && a.sectionSlot (sct) == i5;
        check (allFive, "a whole preset sets every slot to it");
        svl::Preset p9, p17, p5;
        svl::presetFromXml (list[(size_t) i9].xml.toStdString(), p9); svl::presetFromXml (list[(size_t) i17].xml.toStdString(), p17);
        svl::presetFromXml (list[(size_t) i5].xml.toStdString(), p5);
        a.loadSection (1, i9);   // OSC 2 <- preset 9
        a.loadSection (4, i17);  // AMP ENV <- preset 17
        int bad = 0;
        for (int i = 0; i < svl::kNumParams; ++i)
        {
            const int sct = JingFangProcessor::sectionOf (svl::paramDefs()[(size_t) i].id);
            const float want = sct == 1 ? p9.params[i] : sct == 4 ? p17.params[i] : p5.params[i];
            if (std::abs (a.exactValue (i) - svl::clampParam (i, want)) > 1.0e-6f) ++bad;
        }
        check (bad == 0, "OSC 2 from preset 9, AMP ENV from preset 17, the rest from preset 5 (" + juce::String (bad) + " values off)");
        check (a.sectionSlot (1) == i9 && a.sectionSlot (4) == i17 && a.sectionSlot (0) == i5 && a.currentName() == "Mix", "slots report 9 / 17 / 5 and the name is Mix");
        check (std::abs (a.loadedValue ("osc2.level") - p9.params[svl::findParam ("osc2.level")]) < 1.0e-6f, "double-click target of an OSC 2 knob = preset 9's value");
        juce::MemoryBlock st; a.getStateInformation (st);
        JingFangProcessor b; b.setStateInformation (st.getData(), (int) st.getSize());
        check (b.sectionSlot (1) == i9 && b.sectionSlot (4) == i17 && b.sectionSlot (0) == i5, "the slots survive a state round trip");
        svl::Preset rp;
        check (svl::presetFromXml (st.toString().toStdString(), rp) && rp.warnings.empty(), "a state with slots is still a preset file svl reads");
        a.stepSection (1, 1);
        check (a.sectionSlot (1) == i9 + 1, "stepping a slot moves only that slot");
    }

    // ---- arp / sequencer: the Arp / Sequence presets with one held key = `svl render --tempo 120`
    {
        juce::Array<juce::File> files;   // the "Sequence - ..." and "Arp - ..." families (the patterns live in presets)
        for (const auto& d : root.getChildFile ("presets").findChildFiles (juce::File::findDirectories, false))
            if (d.getFileName().startsWith ("Sequence") || d.getFileName().startsWith ("Arp"))
                files.addArray (d.findChildFiles (juce::File::findFiles, false, "*.xml"));
        check (! files.isEmpty(), "the Sequence and Arp presets exist (" + juce::String (files.size()) + ")");
        const auto held = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("jf_held_key.txt");
        held.replaceWithText ("# one key held 4 s\n60 100 0.000 4.0\n");
        int same = 0;
        for (const auto& f : files)
        {
            const auto wav = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("jf_seq_" + f.getFileNameWithoutExtension().replaceCharacter (' ', '_') + ".wav");
            juce::ChildProcess cp;
            const bool ran = cp.start (juce::StringArray { svlBin.getFullPathName(), "render", "--preset", f.getFullPathName(), "--notes", held.getFullPathName(),
                                                           "--out", wav.getFullPathName(), "--sr", "44100", "--block", "512", "--tail", "4", "--tempo", "120", "--every-press", "1" })
                             && cp.waitForProcessToFinish (60000) && cp.getExitCode() == 0;
            Stereo ref;
            if (! ran || ! readWav24 (wav, ref)) continue;
            JingFangProcessor proc;
            proc.loadPresetXml (f.loadFileAsString());
            std::vector<float> R;
            const auto L = renderProcessor (proc, loadNotes (held), sr, 512, juce::jmax (4.0, (double) ref.l.size() / sr + 0.1), &R);
            long maxDiff = 0;
            for (size_t i = 0; i < std::min (ref.l.size(), L.size()); ++i)
                maxDiff = std::max (maxDiff, std::max (std::labs ((long) q24 (L[i]) - ref.l[i]), std::labs ((long) q24 (R[i]) - ref.r[i])));
            if (maxDiff == 0 && L.size() >= ref.l.size()) ++same;
            else std::printf ("  %s: max diff %ld LSB\n", f.getFileName().toRawUTF8(), maxDiff);
        }
        check (same == files.size(), "held key through the plug-in = svl render --tempo 120: " + juce::String (same) + " / " + juce::String (files.size()) + " Sequence / Arp presets identical");

    }

    // ---- owner 18 Oct morning: the drum machine waits for a key (HOLD); one key on an arp preset plays a chord, not one note
    {
        auto run = [&] (const juce::File& f, bool holdKey, std::set<int>* pitches, std::set<int>* shown = nullptr)
        {
            JingFangProcessor p;
            p.loadPresetXml (f.loadFileAsString());
            p.setRateAndBufferSizeDetails (sr, 512); p.prepareToPlay (sr, 512);
            juce::AudioBuffer<float> buf (2, 512);
            float peak = 0;
            for (int b = 0; b < 4 * sr / 512; ++b)
            {
                juce::MidiBuffer m;
                if (b == 0 && holdKey) m.addEvent (juce::MidiMessage::noteOn (1, 48, (juce::uint8) 100), 0);
                p.processBlock (buf, m);
                peak = std::max ({ peak, buf.getMagnitude (0, 0, 512), buf.getMagnitude (1, 0, 512) });
                if (shown)
                    for (int k = 0; k < 128; ++k) if (p.keySounding (1, k)) shown->insert (k);
                if (pitches)
                    for (int v = 0; v < svl::kVoicePool; ++v)
                    {
                        const auto vi = p.engineForTest().voiceInfo (v);
                        if (vi.active && vi.gate) pitches->insert (juce::roundToInt (vi.pitch * 1000.0f));
                    }
            }
            return peak;
        };
        const auto drums = root.getChildFile ("presets/Drum Machine").findChildFiles (juce::File::findFiles, false, "*.xml");
        int silent = 0, playing = 0, synthFree = 0;
        for (auto& f : drums)
        {
            std::set<int> synth;
            run (f, true, &synth);
            if (synth.empty()) ++synthFree;   // HOLD: the key is the drum machine's transport, no synth voice
            const float idle = run (f, false, nullptr);
            if (idle < 1.0e-5f) ++silent;   // below -100 dBFS: nothing plays (a reverb / DC blocker settling leaves crumbs)
            else std::printf ("  %s plays without a key: peak %.1f dBFS\n", f.getFileName().toRawUTF8(), 20.0 * std::log10 (idle));
            if (run (f, true, nullptr) > 0.01f) ++playing;
        }
        check (! drums.isEmpty() && silent == drums.size() && playing == drums.size(),
               "Drum Machine presets wait for a key: silent without one " + juce::String (silent) + " / " + juce::String (drums.size())
               + ", playing with one held " + juce::String (playing) + " / " + juce::String (drums.size()));
        {   // PLAY on the DRUM door = drums.on + free: the beat runs with no key (standalone: its own clock)
            JingFangProcessor p;
            p.loadPresetXml (drums.getFirst().loadFileAsString());
            if (auto* m = p.apvts.getParameter ("drums.mode")) m->setValueNotifyingHost (m->convertTo0to1 (1.0f));
            p.setRateAndBufferSizeDetails (sr, 512); p.prepareToPlay (sr, 512);
            juce::AudioBuffer<float> buf (2, 512);
            float peak = 0;
            for (int b = 0; b < 2 * sr / 512; ++b) { juce::MidiBuffer m; p.processBlock (buf, m); peak = std::max (peak, buf.getMagnitude (0, 512)); }
            check (peak > 0.01f, "PLAY (free) runs the beat with no key held: peak " + juce::String (20.0f * std::log10 (juce::jmax (1.0e-9f, peak)), 1) + " dBFS");
        }
        check (synthFree == drums.size(), "the held key plays only the drums, no synth voice: " + juce::String (synthFree) + " / " + juce::String (drums.size()));
        juce::Array<juce::File> arps;
        for (const auto& d : root.getChildFile ("presets").findChildFiles (juce::File::findDirectories, false))
            if (d.getFileName().startsWith ("Arp")) arps.addArray (d.findChildFiles (juce::File::findFiles, false, "*.xml"));
        int chords = 0, fewest = 99, shownAll = 0;
        for (auto& f : arps)
        {
            std::set<int> ps, shown;
            run (f, true, &ps, &shown);
            fewest = std::min (fewest, (int) ps.size());
            if (ps.size() >= 2) ++chords;
            if (shown.size() >= ps.size()) ++shownAll;   // every pitch the arp played lit a key on the panel keyboard
        }
        check (shownAll == arps.size(), "the panel keyboard lights the keys the arp plays: " + juce::String (shownAll) + " / " + juce::String (arps.size()) + " Arp presets");
        check (! arps.isEmpty() && chords == arps.size(), "one held key on every Arp preset plays several notes: " + juce::String (chords) + " / "
               + juce::String (arps.size()) + " (fewest distinct pitches " + juce::String (fewest) + ")");
    }

    // ---- every gated voice lights its key, in all of the engine's voice slots (the demo player, 18 Oct: a note in a spare slot
    //      past the polyphony ceiling, where a stolen voice fades, did not light; the keyboard looked out of step with the sound)
    {
        JingFangProcessor p;
        p.prepareToPlay (48000, 512);
        juce::AudioBuffer<float> buf (2, 512);
        int spareGated = 0, unlit = 0;
        juce::String missed;
        for (int b = 0; b < 60; ++b)
        {
            juce::MidiBuffer m;
            if (b < 24) m.addEvent (juce::MidiMessage::noteOn (1, 40 + b, (juce::uint8) 100), 0);   // more keys than voices: steals
            p.processBlock (buf, m);
            for (int v = 0; v < svl::kVoicePool; ++v)
            {
                const auto vi = p.engineForTest().voiceInfo (v);
                if (! vi.active || ! vi.gate) continue;
                if (v >= svl::kMaxVoices) ++spareGated;
                const int k = juce::roundToInt (vi.pitch);
                if (! (p.keySounding (0, k) || p.keySounding (1, k) || p.keySounding (2, k))) { ++unlit; if (missed.length() < 60) missed << k << " "; }
            }
        }
        check (spareGated > 0 && unlit == 0, "every gated voice lights its key, spare slots too (" + juce::String (spareGated) + " gated voice-blocks in slots "
               + juce::String (svl::kMaxVoices) + "+, " + juce::String (unlit) + " unlit " + missed + ")");
    }

    // ---- BPM and the DAW (owner 19 Oct; SPEC "BPM and the DAW", RU-8's DAW rules)
    {
        struct Head : juce::AudioPlayHead
        {
            bool playing = false; double ppq = 0, bpm = 120;
            juce::Optional<PositionInfo> getPosition() const override
            {
                PositionInfo p; p.setIsPlaying (playing); p.setPpqPosition (ppq); p.setBpm (bpm); return p;
            }
        };
        auto setP = [] (JingFangProcessor& p, const char* id, float plain)
        { if (auto* hp = p.apvts.getParameter (id)) hp->setValueNotifyingHost (hp->convertTo0to1 (plain)); };
        auto presetIndex = [] (JingFangProcessor& p, const char* fam, const char* name)
        { for (size_t i = 0; i < p.presets().size(); ++i) if (p.presets()[i].family == fam && p.presets()[i].name == name) return (int) i; return 0; };
        // the notes a free sequence makes in 2 s (standalone clock), as MIDI keys
        auto seqKeys = [&] (std::function<void (JingFangProcessor&)> setup)
        {
            JingFangProcessor p;
            p.prepareToPlay (48000, 512);
            setP (p, "seq.on", 1); setP (p, "seq.mode", 1); setP (p, "seq.length", 8);
            const float notes[] = { 0, 1, 2, 3, 4, 5, 6, 7 };
            for (int s = 0; s < 8; ++s) setP (p, ("seq.s" + juce::String (s + 1) + ".note").toRawUTF8(), notes[s]);
            setup (p);
            std::set<int> keys;
            juce::AudioBuffer<float> buf (2, 512);
            for (int b = 0; b < 190; ++b)
            {
                juce::MidiBuffer m; p.processBlock (buf, m);
                for (int v = 0; v < svl::kVoicePool; ++v) { const auto vi = p.engineForTest().voiceInfo (v); if (vi.active && vi.gate) keys.insert (juce::roundToInt (vi.pitch)); }
            }
            return keys;
        };
        const auto chrom = seqKeys ([] (JingFangProcessor&) {});
        check (chrom == std::set<int> { 60, 61, 62, 63, 64, 65, 66, 67 }, "a free sequence plays its steps as written from C (60..67)");
        // daw.seq = midi: a held key plays itself, the sequencer is out
        {
            JingFangProcessor p; p.prepareToPlay (48000, 512);
            setP (p, "seq.on", 1); setP (p, "daw.seq", 1);
            juce::AudioBuffer<float> buf (2, 512); juce::MidiBuffer m; m.addEvent (juce::MidiMessage::noteOn (1, 57, (juce::uint8) 100), 0);
            p.processBlock (buf, m);
            std::set<int> keys;
            for (int b = 0; b < 100; ++b) { juce::MidiBuffer none; p.processBlock (buf, none); for (int v = 0; v < svl::kVoicePool; ++v) { const auto vi = p.engineForTest().voiceInfo (v); if (vi.active && vi.gate) keys.insert (juce::roundToInt (vi.pitch)); } }
            check (keys == std::set<int> { 57 } && ! p.engineForTest().noteGen().isRunning(), "PATTERN / MIDI = MIDI on SEQ: a DAW note plays itself, the sequencer stays out");
        }
        // daw.drums = midi: a free beat is silent; notes 36..43 hit the tracks
        {
            JingFangProcessor p; p.prepareToPlay (48000, 512);
            p.loadPresetIndex (presetIndex (p, "Drum Machine", "Boom Bap"));
            juce::AudioBuffer<float> buf (2, 512);
            { juce::MidiBuffer none; p.processBlock (buf, none); }
            setP (p, "drums.mode", 1); setP (p, "daw.drums", 1);
            float peak = 0;
            for (int b = 0; b < 100; ++b) { juce::MidiBuffer none; p.processBlock (buf, none); peak = std::max (peak, buf.getMagnitude (0, 0, 512)); }
            juce::MidiBuffer hit; hit.addEvent (juce::MidiMessage::noteOn (1, 36, (juce::uint8) 110), 0);
            p.processBlock (buf, hit);
            float hitPeak = 0;
            for (int b = 0; b < 20; ++b) { juce::MidiBuffer none; p.processBlock (buf, none); hitPeak = std::max (hitPeak, buf.getMagnitude (0, 0, 512)); }
            check (peak < 1.0e-4f && ! p.engineForTest().drumMachine()->isRunning() && hitPeak > 0.01f,
                   "PATTERN / MIDI = MIDI on DRUM: the free beat is silent (" + juce::String (juce::Decibels::gainToDecibels (peak + 1e-9f), 1) + " dBFS), note 36 hits the kick ("
                   + juce::String (juce::Decibels::gainToDecibels (hitPeak), 1) + " dBFS)");
            // a preset load never changes the DAW mode (it belongs to the project)
            p.loadPresetIndex (presetIndex (p, "Drum Machine", "Four Floor House"));
            { juce::MidiBuffer none; p.processBlock (buf, none); }
            check (p.exactValue (svl::DRUMS_SOURCE) > 0.5f && ! p.isModified(), "a preset load keeps PATTERN / MIDI and is not 'modified' by it");
        }
        // a dragged clip arms; the first note while the host plays switches that unit to MIDI (RU-8 rule 3)
        {
            JingFangProcessor p; Head head; p.setPlayHead (&head); p.prepareToPlay (48000, 512);
            setP (p, "seq.on", 1);
            juce::AudioBuffer<float> buf (2, 512);
            p.armClip (0);
            { juce::MidiBuffer m; m.addEvent (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 100), 0); p.processBlock (buf, m); }
            const bool stoppedNoSwitch = p.exactValue (svl::SEQ_SOURCE) < 0.5f && p.clipArmed (0);
            { juce::MidiBuffer m; m.addEvent (juce::MidiMessage::noteOff (1, 60), 0); p.processBlock (buf, m); }
            head.playing = true;
            { juce::MidiBuffer m; m.addEvent (juce::MidiMessage::noteOn (1, 62, (juce::uint8) 100), 10); p.processBlock (buf, m); }
            p.runMessageWorkForTest();
            const float host = p.apvts.getRawParameterValue ("daw.seq")->load();
            check (stoppedNoSwitch && p.exactValue (svl::SEQ_SOURCE) > 0.5f && ! p.clipArmed (0) && host > 0.5f,
                   "an armed SEQ switches to MIDI on the first note while the host plays (not while it is stopped); the host sees it");
        }
        // PLAY in a stopped host previews; in a playing host the DAW is the boss (owner 20 Oct: "daw çalarken eklenti içinde play
        // olmamalı"): the host's start ends the preview and puts the unit back on HOLD (the host is told), a FREE switch while the
        // host plays goes back to HOLD at once, and the DAW's notes are heard (they were "swallowed" by a free sequence)
        {
            JingFangProcessor p; Head head; p.setPlayHead (&head); p.prepareToPlay (48000, 512);
            setP (p, "seq.on", 1); setP (p, "seq.mode", 1);
            juce::AudioBuffer<float> buf (2, 512);
            auto run = [&] (int blocks) { for (int b = 0; b < blocks; ++b) { juce::MidiBuffer none; head.ppq += head.playing ? 512.0 / 48000.0 * 2.0 : 0.0; p.processBlock (buf, none); } };
            run (10);
            const bool silentBefore = ! p.engineForTest().noteGen().isRunning();
            p.requestPreview (0, true);
            run (20);
            const bool previewing = p.engineForTest().noteGen().isRunning();
            head.playing = true;
            run (20);
            p.runMessageWorkForTest();
            const bool held = p.exactValue (svl::SEQ_MODE) < 0.5f && p.apvts.getRawParameterValue ("seq.mode")->load() < 0.5f
                              && ! p.engineForTest().noteGen().isRunning();
            setP (p, "seq.mode", 1); setP (p, "drums.on", 1); setP (p, "drums.mode", 1);   // PLAY / automation while the host plays
            run (3);
            p.runMessageWorkForTest();
            const bool refused = p.exactValue (svl::SEQ_MODE) < 0.5f && p.exactValue (svl::DRUMS_MODE) < 0.5f
                                 && p.apvts.getRawParameterValue ("drums.mode")->load() < 0.5f && ! p.engineForTest().noteGen().isRunning();
            head.playing = false;
            run (40);
            check (silentBefore && previewing && held && refused && ! p.engineForTest().noteGen().isRunning(),
                   "in a host: a free sequence waits; PLAY previews while stopped; the host's start ends it (back to HOLD, host told); "
                   "FREE while the host plays goes back to HOLD");
        }
        // a FREE sequence running (Standalone PLAY) no longer swallows the keys: a key plays its own voice on top
        {
            JingFangProcessor p; p.prepareToPlay (48000, 512);
            p.loadPresetXml (root.getChildFile ("presets/Init/Init.xml").loadFileAsString());
            setP (p, "seq.on", 1); setP (p, "seq.mode", 1);
            juce::AudioBuffer<float> buf (2, 512);
            for (int b = 0; b < 10; ++b) { juce::MidiBuffer none; p.processBlock (buf, none); }
            const bool seqRuns = p.engineForTest().noteGen().isRunning();
            { juce::MidiBuffer m; m.addEvent (juce::MidiMessage::noteOn (1, 79, (juce::uint8) 100), 0); p.processBlock (buf, m); }
            bool keyVoice = false;
            for (int v = 0; v < svl::kVoicePool; ++v)
            {
                const auto vi = p.engineForTest().voiceInfo (v);
                keyVoice |= vi.active && vi.gate && std::abs (vi.pitch - 79.0f) < 0.01f;
            }
            check (seqRuns && keyVoice, "a key played over a FREE sequence sounds on its own pitch (not swallowed)");
        }
    }

    // ---- PLAY sounds on every preset (owner 19 Oct: "sequencer play tuşu çalışmıyor": an arp + seq preset ran its steps in
    //      silence). For every preset: SEQ PLAY (seq.on + free, no key) and, where the kit has steps, DRUM PLAY must make sound.
    {
        JingFangProcessor scan;
        juce::StringArray silentSeq, silentDrum;
        int seqTried = 0, drumTried = 0;
        auto setP = [] (JingFangProcessor& p, const char* id, float plain)
        { if (auto* hp = p.apvts.getParameter (id)) hp->setValueNotifyingHost (hp->convertTo0to1 (plain)); };
        for (size_t i = 0; i < scan.presets().size(); ++i)
        {
            const auto& e = scan.presets()[i];
            for (int unit = 0; unit < 2; ++unit)
            {
                JingFangProcessor p;
                p.prepareToPlay (48000, 512);
                p.loadPresetIndex ((int) i);
                juce::AudioBuffer<float> buf (2, 512);
                { juce::MidiBuffer m; p.processBlock (buf, m); }
                bool any = false;
                if (unit == 0)
                {
                    for (int st = 1; st <= 16; ++st) any |= p.apvts.getRawParameterValue ("seq.s" + juce::String (st) + ".on")->load() > 0.5f;
                    if (! any) continue;                                  // nothing to play (an empty grid)
                    setP (p, "seq.on", 1); setP (p, "seq.mode", 1);
                }
                else
                {
                    for (int t = 1; t <= 8 && ! any; ++t) for (int st = 1; st <= 16; ++st) any |= p.apvts.getRawParameterValue ("drums.t" + juce::String (t) + ".s" + juce::String (st))->load() > 0.5f;
                    if (! any) continue;
                    setP (p, "drums.on", 1); setP (p, "drums.mode", 1);
                }
                (unit == 0 ? seqTried : drumTried)++;
                float peak = 0;
                for (int b = 0; b < 190; ++b) { juce::MidiBuffer m; p.processBlock (buf, m); peak = std::max ({ peak, buf.getMagnitude (0, 0, 512), buf.getMagnitude (1, 0, 512) }); }
                if (peak < 0.001f) (unit == 0 ? silentSeq : silentDrum).add (e.family + " / " + e.name);
            }
        }
        check (silentSeq.isEmpty() && seqTried > 50, "SEQ PLAY sounds on every preset with steps (" + juce::String (seqTried) + " tried" + (silentSeq.isEmpty() ? juce::String() : ", silent: " + silentSeq.joinIntoString (", ")) + ")");
        check (silentDrum.isEmpty() && drumTried > 10, "DRUM PLAY sounds on every preset with a beat (" + juce::String (drumTried) + " tried" + (silentDrum.isEmpty() ? juce::String() : ", silent: " + silentDrum.joinIntoString (", ")) + ")");
    }

    // ---- tempo: the panel's TEMPO drives the clock with no host (owner 18 Oct), and survives a state round trip
    {
        auto stepsIn2s = [&] (float bpm)
        {
            JingFangProcessor p;
            p.loadPresetXml (root.getChildFile ("presets/Drum Machine").findChildFiles (juce::File::findFiles, false, "*.xml").getFirst().loadFileAsString());
            if (auto* m = p.apvts.getParameter ("drums.mode")) m->setValueNotifyingHost (m->convertTo0to1 (1.0f));   // free: runs alone
            p.setUserBpm (bpm);
            p.setRateAndBufferSizeDetails (sr, 512); p.prepareToPlay (sr, 512);
            juce::AudioBuffer<float> buf (2, 512);
            int changes = 0, last = -2;
            for (int b = 0; b < 2 * sr / 512; ++b)
            {
                juce::MidiBuffer m; p.processBlock (buf, m);
                const int st = p.drumStep();
                if (st != last && st >= 0) ++changes;
                last = st;
            }
            return changes;
        };
        const int at120 = stepsIn2s (120.0f), at60 = stepsIn2s (60.0f);
        check (at120 >= 15 && at60 >= 7 && at60 <= at120 / 2 + 1, "the panel's TEMPO sets the clock: " + juce::String (at120) + " steps in 2 s at 120 BPM, "
               + juce::String (at60) + " at 60 BPM (1/16 steps)");
        JingFangProcessor a; a.setUserBpm (97.0f);
        juce::MemoryBlock st; a.getStateInformation (st);
        JingFangProcessor b; b.setStateInformation (st.getData(), (int) st.getSize());
        check (std::abs (b.userTempo() - 97.0f) < 0.01f, "the tempo survives a state round trip (" + juce::String (b.userTempo(), 1) + " BPM)");
    }

    // ---- deleting presets (owner 18 Oct): a factory preset is hidden for good, the user's own goes away; drum kits still find
    // a hidden drum sound. Runs in a temporary user folder.
    {
        const auto tmp = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("jf_presets_check");
        tmp.deleteRecursively(); tmp.createDirectory();
        JingFangProcessor::userFolderOverrideForTests() = tmp;
        JingFangProcessor p;
        auto find = [&p] (const juce::String& fam, const juce::String& name)
        { for (size_t i = 0; i < p.presets().size(); ++i) if (p.presets()[i].family == fam && p.presets()[i].name == name) return (int) i; return -1; };
        const int before = (int) p.presets().size();
        const int kick = find ("Drums - Kick", "Thump Kick");
        const bool hid = kick >= 0 && p.deletePreset (kick);
        JingFangProcessor q;   // a new instance (a new session) must not see it
        int inQ = -1; for (size_t i = 0; i < q.presets().size(); ++i) if (q.presets()[i].name == "Thump Kick" && q.presets()[i].family == "Drums - Kick") inQ = (int) i;
        check (hid && find ("Drums - Kick", "Thump Kick") < 0 && inQ < 0 && (int) p.presets().size() == before - 1,
               "deleting a factory preset hides it, also in a new session (" + juce::String (before) + " -> " + juce::String ((int) p.presets().size()) + ")");
        q.setDrumTrack (1, find ("Drums - Snare", "Crack Snare"));
        check (q.drumTrackName (0) == "Thump Kick", "the default kit still plays the hidden kick (track 1: " + q.drumTrackName (0) + ")");
        p.saveUserPreset ("Drum Machine", "Check Beat");
        const int mine = find ("Drum Machine", "Check Beat");
        const bool gone = mine >= 0 && p.deletePreset (mine) && find ("Drum Machine", "Check Beat") < 0;
        check (gone, "deleting your own preset removes it from the list");
        p.showHiddenPresets();
        check (find ("Drums - Kick", "Thump Kick") >= 0, "\"Show hidden factory presets\" brings the factory preset back");
        JingFangProcessor::userFolderOverrideForTests() = juce::File();
        tmp.deleteRecursively();
    }

    // ---- Tuning Lab (SPEC "Tuning Lab"): locked = untouched; unlocked = directional pitches, state round trip
    {
        jflab::Tuning dir;                       // 12 equal, but E falls to 360 ct
        dir.name = "Falling E";
        dir.fall = dir.cents;
        dir.fall[3] = 360;
        auto play = [&] (JingFangProcessor& p, std::vector<float>* out)
        {   // G4, then E4 from above: E is reached falling
            p.setRateAndBufferSizeDetails (sr, 512); p.prepareToPlay (sr, 512);
            juce::AudioBuffer<float> buf (2, 512);
            for (int b = 0; b < 40; ++b)
            {
                juce::MidiBuffer m;
                if (b == 0) m.addEvent (juce::MidiMessage::noteOn (1, 67, (juce::uint8) 100), 0);
                if (b == 4) m.addEvent (juce::MidiMessage::noteOff (1, 67), 0);
                if (b == 5) m.addEvent (juce::MidiMessage::noteOn (1, 64, (juce::uint8) 100), 0);
                p.processBlock (buf, m);
                if (out) out->insert (out->end(), buf.getReadPointer (0), buf.getReadPointer (0) + 512);
            }
        };
        auto withLab = [&] (bool unlocked, std::vector<float>* out, JingFangProcessor* keep = nullptr)
        {
            jflab::Lab::setUnlockedForTests (unlocked);
            JingFangProcessor local;
            JingFangProcessor& p = keep ? *keep : local;
            p.loadPresetXml (root.getChildFile ("presets/Pluck/Saw Pluck.xml").loadFileAsString());
            JingFangProcessor::LabState ls; ls.on = true; ls.a = dir; ls.b = dir;
            p.setLabState (ls);
            play (p, out);
            return p.labSounding();
        };
        std::vector<float> plain, locked;
        { JingFangProcessor p; p.loadPresetXml (root.getChildFile ("presets/Pluck/Saw Pluck.xml").loadFileAsString()); play (p, &plain); }
        withLab (false, &locked);
        float d = 0; for (size_t i = 0; i < plain.size(); ++i) d = std::max (d, std::abs (plain[i] - locked[i]));
        check (d == 0.0f && ! JingFangProcessor::labUnlocked(), "Lab switched on but locked: output identical to the plain plug-in (max diff " + juce::String (d) + ")");
        std::vector<float> unl;
        const auto snd = withLab (true, &unl);
        // owner 27 Dec 2026 ("jing fang'a da aynısını uygula"): the Lab is a guide, every key plays its piano pitch
        const bool fell = snd.size() == 1 && snd[0].first == 64 && std::abs (snd[0].second - 64.0f) < 1.0e-4f;
        check (fell, "Lab unlocked (a guide): E reached from G plays the piano's E 64.00 (" + (snd.empty() ? juce::String ("-") : juce::String (snd[0].second, 4)) + ")");
        float du = 0; for (size_t i = 0; i < plain.size(); ++i) du = std::max (du, std::abs (plain[i] - unl[i]));
        check (du < 1.0e-4f, "Lab unlocked (a guide): the E sounds as the plain E (max diff " + juce::String (du, 4) + ")");
        // the Lab with the arpeggiator and the sequencer, in a 24-step tuning (keys 60 and 62 = 60.0 and 61.0)
        auto pitchesWith = [&] (const std::function<void (JingFangProcessor&)>& setUp)
        {
            jflab::Lab::setUnlockedForTests (true);
            JingFangProcessor p;
            p.loadPresetXml (root.getChildFile ("presets/Pluck/Saw Pluck.xml").loadFileAsString());
            jflab::Tuning e24; e24.name = "24 equal"; e24.cents.clear();
            for (int i = 1; i <= 24; ++i) e24.cents.push_back (50.0 * i);
            JingFangProcessor::LabState ls; ls.on = true; ls.a = e24; ls.b = e24;
            p.setLabState (ls);
            setUp (p);
            p.setRateAndBufferSizeDetails (sr, 512); p.prepareToPlay (sr, 512);
            std::set<int> got;   // millisemitones of every voice that sounds
            juce::AudioBuffer<float> buf (2, 512);
            for (int b = 0; b < 200; ++b)
            {
                juce::MidiBuffer m;
                if (b == 0) m.addEvent (juce::MidiMessage::noteOn (1, 62, (juce::uint8) 100), 0);
                p.processBlock (buf, m);
                for (int v = 0; v < svl::kVoicePool; ++v)
                {
                    const auto vi = p.engineForTest().voiceInfo (v);
                    if (vi.active && vi.gate) got.insert (juce::roundToInt (vi.pitch * 1000.0f));
                }
            }
            jflab::Lab::setUnlockedForTests (false);
            juce::String txt;
            for (int g : got) txt << juce::String (g / 1000.0, 3) << " ";
            return std::make_pair (got, txt.trim());
        };
        auto setP = [] (JingFangProcessor& p, const char* id, float plain)
        { if (auto* hp = p.apvts.getParameter (id)) hp->setValueNotifyingHost (hp->convertTo0to1 (plain)); };
        const auto arp = pitchesWith ([&] (JingFangProcessor& p) { setP (p, "arp.on", 1); setP (p, "arp.octaves", 2); });
        check (arp.first == std::set<int> { 62000, 74000 }, "Lab (a guide) + arp in 24 steps: key 62 plays 62.000 and its octave 74.000 (" + arp.second + ")");
        const auto seqp = pitchesWith ([&] (JingFangProcessor& p) { setP (p, "seq.on", 1); setP (p, "seq.length", 2); setP (p, "seq.s2.note", 1); });
        check (seqp.first == std::set<int> { 62000, 63000 }, "Lab (a guide) + seq in 24 steps: step 2's +1 is the next key, 63.000 (" + seqp.second + ")");

        JingFangProcessor a;
        withLab (true, nullptr, &a);
        juce::MemoryBlock st; a.getStateInformation (st);
        JingFangProcessor b; b.setStateInformation (st.getData(), (int) st.getSize());
        const auto& bs = b.labState();
        check (bs.on && bs.a.directional() && std::abs (bs.a.fall[3] - 360.0) < 1.0e-3 && bs.a.name == "Falling E", "Lab state round trip keeps on, the tuning and its falling values");
        svl::Preset rp;
        check (svl::presetFromXml (st.toString().toStdString(), rp) && rp.warnings.empty(), "a state with the Lab is still a preset file svl reads");
        jflab::Lab::setUnlockedForTests (false);
    }

    // ---- built-in tunings + the Sequence - Lab presets (owner 19 Oct): a preset's <labtuning> puts the tuning on card A, the
    // Lab on; its phrase plays the tuning's pitches; an ordinary preset turns the Lab off again unless the user took the Lab
    {
        jflab::Lab::setUnlockedForTests (true);
        auto setP = [] (JingFangProcessor& p, const char* id, float plain)
        { if (auto* hp = p.apvts.getParameter (id)) hp->setValueNotifyingHost (hp->convertTo0to1 (plain)); };
        auto indexOf = [] (JingFangProcessor& p, const juce::String& fam, const juce::String& name)
        { for (size_t i = 0; i < p.presets().size(); ++i) if (p.presets()[i].family == fam && p.presets()[i].name == name) return (int) i; return -1; };
        const auto labDir = root.getChildFile ("presets/Sequence - Lab");
        const auto files = labDir.findChildFiles (juce::File::findFiles, false, "*.xml");
        {
            std::set<std::string> used;
            for (const auto& f : files) { const auto lt = svl::detail::elements (f.loadFileAsString().toStdString(), "labtuning"); if (! lt.empty()) used.insert (svl::detail::attr (lt.front(), "a")); }
            int missing = 0; for (auto& en : jflab::builtin::entries()) missing += used.count (en.id) ? 0 : 1;
            check (missing == 0 && files.size() >= (int) jflab::builtin::entries().size(), "Sequence - Lab: every built-in tuning has a preset (" + juce::String (files.size()) + " presets, " + juce::String (missing) + " tunings without)");
        }
        for (const auto& f : files)
        {
            const auto xml = f.loadFileAsString();
            svl::Preset sp;
            const bool reads = svl::presetFromXml (xml.toStdString(), sp) && sp.warnings.empty();
            const auto lt = svl::detail::elements (xml.toStdString(), "labtuning");
            jflab::Tuning want;
            const bool known = ! lt.empty() && jflab::builtin::find (svl::detail::attr (lt.front(), "a"), want);
            JingFangProcessor p;
            p.prepareToPlay (sr, 512);
            const int idx = indexOf (p, "Sequence - Lab", f.getFileNameWithoutExtension());
            const bool loaded = idx >= 0 && p.loadPresetIndex (idx);
            const auto& ls = p.labState();
            check (reads && known && loaded && ls.on && ls.a.name == want.name && p.labFromPreset(),
                   f.getFileNameWithoutExtension() + ": svl reads it, it loads " + juce::String (want.name) + " on card A, Lab on");
            // the phrase: every note the free sequence plays is the built-in table's pitch of key 60 + step note
            setP (p, "seq.mode", 1);
            const auto tab = want.table();
            std::set<int> wantP, gotP;
            const int seqLen = juce::roundToInt (p.apvts.getRawParameterValue ("seq.length")->load());   // steps past the length never play (the ethnic phrases are 6 .. 16 long)
            for (int s = 0; s < juce::jlimit (1, 16, seqLen); ++s)
                {
                    const auto* on = p.apvts.getRawParameterValue (("seq.s" + juce::String (s + 1) + ".on").toRawUTF8());
                    const auto* nt = p.apvts.getRawParameterValue (("seq.s" + juce::String (s + 1) + ".note").toRawUTF8());
                    if (on != nullptr && nt != nullptr && on->load() > 0.5f) wantP.insert (juce::roundToInt (tab[(size_t) (60 + juce::roundToInt (nt->load()))] * 1000.0f));
                }
            static const double kRateBeats[] = { 1.0, 0.5, 1.0 / 3, 0.25, 1.0 / 6, 0.125 };   // seq.rate: 1/4 .. 1/32, in beats; 120 BPM = 0.5 s a beat
            const double phraseSec = juce::jlimit (1, 16, seqLen) * kRateBeats[juce::jlimit (0, 5, juce::roundToInt (p.apvts.getRawParameterValue ("seq.rate")->load()))] * 0.5;
            juce::AudioBuffer<float> buf (2, 512);
            // JF_LAB_WAV=<dir>: also write 8.5 s of the phrase as a listening file (2 cycles at 120 BPM + the tail)
            const juce::File wavDir (juce::SystemStats::getEnvironmentVariable ("JF_LAB_WAV", {}));
            juce::AudioBuffer<float> rec (2, (int) (8.5 * sr) + 512);
            int recAt = 0;
            for (int b = 0; b < (int) ((wavDir != juce::File() ? 8.5 : juce::jmax (5.0, 1.3 * phraseSec + 1.0)) * sr / 512); ++b)
            {
                juce::MidiBuffer m;
                p.processBlock (buf, m);
                if (wavDir != juce::File())
                {
                    if (b == (int) (8.0 * sr / 512)) setP (p, "seq.mode", 0);     // stop: the last note rings out
                    for (int c = 0; c < 2; ++c) rec.copyFrom (c, recAt, buf, c, 0, 512);
                    recAt += 512;
                }
                for (int v = 0; v < svl::kVoicePool; ++v)
                {
                    const auto vi = p.engineForTest().voiceInfo (v);
                    if (vi.active && vi.gate) gotP.insert (juce::roundToInt (vi.pitch * 1000.0f));
                }
            }
            if (wavDir != juce::File())
            {
                wavDir.createDirectory();
                const auto out = wavDir.getChildFile (f.getFileNameWithoutExtension() + ".wav");
                out.deleteFile();
                juce::WavAudioFormat wf;
                std::unique_ptr<juce::AudioFormatWriter> w (wf.createWriterFor (new juce::FileOutputStream (out), sr, 2, 24, {}, 0));
                if (w != nullptr) w->writeFromAudioSampleBuffer (rec, 0, recAt);
            }
            juce::String txt;
            for (int g : gotP) txt << juce::String (g / 1000.0, 3) << " ";
            // the Indian / Chinese melodies (tag "world") glide and slide between their notes (legato, slides): there every table pitch of the phrase must be
            // reached exactly; the makam phrases stay strict: nothing else may sound
            const bool world = xml.contains (",world");
            // owner 27 Dec 2026 ("jing fang'a da aynısını uygula"): the Lab is a guide, every key plays its piano pitch: the phrase's notes sound on the keys
            std::set<int> wantK; for (int w : wantP) wantK.insert (juce::roundToInt (w / 1000.0) * 1000);
            bool reached = ! wantK.empty(); juce::String missed;
            for (int w : wantK) if (gotP.count (w) == 0) { reached = false; missed << juce::String (w / 1000.0, 3) << " "; }
            check (world ? reached : (! wantK.empty() && gotP == wantK), f.getFileNameWithoutExtension() + ": the phrase plays its keys' piano pitches" + (world ? " (each reached; glides allowed; missed: " + missed.trim() + ") " : " (") + txt.trim().substring (0, 600) + ")");
            // an ordinary preset afterwards: the Lab goes off
            p.loadPresetIndex (indexOf (p, "Winds", "Oboe"));
            check (! p.labState().on && ! p.labFromPreset(), f.getFileNameWithoutExtension() + ": the next ordinary preset turns the Lab off");
        }
        {   // the user took the Lab (a knob, LOAD, 12 EQUAL): the next preset leaves it as it is
            JingFangProcessor p;
            p.loadPresetIndex (indexOf (p, "Sequence - Lab", "Wide Second on A"));
            p.labTakenByUser();
            p.loadPresetIndex (indexOf (p, "Winds", "Oboe"));
            check (p.labState().on && p.labState().a.name == "Hicaz (53)", "a Lab the user touched stays on through the next preset");
        }
        {   // the project keeps where the Lab came from: after a restore an ordinary preset still turns it off
            JingFangProcessor a;
            a.loadPresetIndex (indexOf (a, "Sequence - Lab", "Neutral Third on G"));
            juce::MemoryBlock st; a.getStateInformation (st);
            JingFangProcessor b; b.setStateInformation (st.getData(), (int) st.getSize());
            const bool restored = b.labState().on && b.labState().a.name == "Rast (53)" && b.labFromPreset() && b.labState().a.directional();
            b.loadPresetIndex (indexOf (b, "Winds", "Oboe"));
            check (restored && ! b.labState().on, "state round trip: the preset's Lab comes back (with its falling F#) and still yields to the next preset");
        }
        jflab::Lab::setUnlockedForTests (false);
    }

    // ---- the sequencer's lanes reach the MIDI clip (work order 20 Oct, item 5): the drag-out runs the same NoteGen
    {
        auto onsets = [&] (const char* fam, const char* name)
        {
            JingFangProcessor p;
            int idx = -1;
            for (size_t i = 0; i < p.presets().size(); ++i) if (p.presets()[i].family == fam && p.presets()[i].name == name) idx = (int) i;
            if (idx < 0) return std::make_pair (-1, -1);
            p.loadPresetIndex (idx);
            juce::AudioBuffer<float> buf (2, 512); juce::MidiBuffer none; p.prepareToPlay (48000, 512); p.processBlock (buf, none);
            const auto mf = jfclip::make (p, 0);
            int n = 0;
            if (auto* t = mf.getTrack (0)) for (auto* e : *t) n += e->message.isNoteOn() ? 1 : 0;
            return std::make_pair (n, jfclip::bars (p, 0));
        };
        const auto base = onsets ("Sequence - Acid", "Busy Acid"), rat = onsets ("Sequence - Acid", "Ratchet Acid");
        check (base.first > 0 && rat.first > base.first && rat.second == base.second,
               "MIDI clip carries the ratchets: Busy Acid " + juce::String (base.first) + " notes, Ratchet Acid " + juce::String (rat.first)
                   + " (" + juce::String (rat.second) + " bar(s))");
    }

    // ---- AU state restoration (pluginval strictness 6+): a host that calls setStateInformation from a worker thread and reads the values
    // back at once (pluginval does for AU; for VST3 it calls on the message thread). The message thread keeps pumping, as in a host.
    {
        JingFangProcessor p;
        p.loadPresetXml (root.getChildFile ("presets/Pluck/Saw Pluck.xml").loadFileAsString());
        p.setRateAndBufferSizeDetails (sr, 512); p.prepareToPlay (sr, 512);
        auto pump = [] (int ms) { juce::MessageManager::getInstance()->runDispatchLoopUntil (ms); };
        pump (50);
        juce::MemoryBlock state; p.getStateInformation (state);
        auto* par = p.apvts.getParameter ("osc3.string_decay");
        const float original = par->getValue();
        par->setValueNotifyingHost (juce::jlimit (0.0f, 1.0f, original > 0.5f ? original - 0.4f : original + 0.4f));
        pump (50);
        std::atomic<bool> done { false };
        std::thread worker ([&] { p.setStateInformation (state.getData(), (int) state.getSize()); done = true; });
        std::this_thread::sleep_for (std::chrono::milliseconds (100));   // the message thread is busy for a moment, then pumps
        while (! done.load()) pump (5);
        const float after = par->getValue();   // read at once, no further message-thread work
        worker.join();
        check (std::abs (after - original) < 0.01f, "setStateInformation from a worker thread: the host value is back at once (" + juce::String (original, 3) + " -> " + juce::String (after, 3) + ")");
    }

    // ---- MPE (work order 1.x item 8): the MIDI input's zones and per-note expression, through the plug-in
    {
        const juce::File initXml = root.getChildFile ("presets/Saw Pluck.xml").existsAsFile() ? root.getChildFile ("presets/Saw Pluck.xml") : root.getChildFile ("presets/Pluck/Saw Pluck.xml");
        svl::Preset pr; svl::loadPreset (initXml.getFullPathName().toStdString(), pr);
        auto viaPlugin = [&] (bool mcm)
        {
            JingFangProcessor p;
            p.loadPresetXml (initXml.loadFileAsString());
            p.setRateAndBufferSizeDetails (sr, 512); p.prepareToPlay (sr, 512);
            juce::MidiBuffer m;
            if (mcm) { m.addEvent (juce::MidiMessage::controllerEvent (1, 101, 0), 0); m.addEvent (juce::MidiMessage::controllerEvent (1, 100, 6), 0); m.addEvent (juce::MidiMessage::controllerEvent (1, 6, 15), 0); }
            m.addEvent (juce::MidiMessage::pitchWheel (2, 12288), 0);                // +0.5 of the range
            m.addEvent (juce::MidiMessage::channelPressureChange (2, 100), 0);
            m.addEvent (juce::MidiMessage::controllerEvent (2, 74, 100), 0);
            m.addEvent (juce::MidiMessage::noteOn (2, 48, (juce::uint8) 100), 0);
            std::vector<float> out;
            juce::AudioBuffer<float> buf (2, 512);
            for (int b = 0; b < 40; ++b) { p.processBlock (buf, m); m.clear(); out.insert (out.end(), buf.getReadPointer (0), buf.getReadPointer (0) + 512); }
            return out;
        };
        auto viaEngine = [&] (bool mpe)
        {
            svl::Engine e; e.setParams (pr.params, true); e.prepare (sr);
            if (mpe) { e.setMemberBend (2, 0.5f * 48.0f); e.setMemberPressure (2, 100.0f / 127.0f); e.setMemberSlide (2, 100.0f / 127.0f); e.noteOnMpe (48, 100.0f / 127.0f, 2, 0); }
            else { e.setPitchBend (0.5f); e.setAftertouch (100.0f / 127.0f); e.noteOn (48, 100.0f / 127.0f, 0); }
            std::vector<float> out, L (512), R (512);
            for (int b = 0; b < 40; ++b) { e.process (L.data(), R.data(), 512); out.insert (out.end(), L.begin(), L.end()); }
            return out;
        };
        auto maxd = [] (const std::vector<float>& a, const std::vector<float>& b) { float d = 0; for (size_t i = 0; i < a.size(); ++i) d = std::max (d, std::abs (a[i] - b[i])); return d; };
        const auto mpeOut = viaPlugin (true), plainOut = viaPlugin (false);
        const float dMpe = maxd (mpeOut, viaEngine (true)), dPlain = maxd (plainOut, viaEngine (false)), dApart = maxd (mpeOut, plainOut);
        check (dMpe == 0.0f, "MPE zone on (MCM 15 members): channel 2's bend / pressure / slide / note = the engine's member state (max diff " + juce::String (dMpe) + ")");
        check (dPlain == 0.0f, "no MCM: the same messages keep the old global behaviour (max diff " + juce::String (dPlain) + ")");
        check (dApart > 0.01f, "the two paths sound different (max diff " + juce::String (dApart) + ")");
    }

    // ---- a switched-off FX stage keeps no memory (28 Oct, found by the learn film at 6:30): VA Lead's echo / reverb ring, a
    // preset without them loads, VA Lead loads again: before the fix the old tail came back at -27 dBFS with no key held
    {
        auto idxOf = [] (JingFangProcessor& p, const char* fam, const char* name) { for (size_t i = 0; i < p.presets().size(); ++i) if (p.presets()[i].family == fam && p.presets()[i].name == name) return (int) i; return -1; };
        float worst = 0;
        for (const char* mid : { "Init", "Boom Bap" })
        {
            JingFangProcessor p; p.setRateAndBufferSizeDetails (sr, 512); p.prepareToPlay (sr, 512);
            juce::AudioBuffer<float> b (2, 512);
            auto run = [&] (int blocks, juce::MidiBuffer m = {}) { float pk = 0; for (int n = 0; n < blocks; ++n) { p.processBlock (b, m); m.clear(); pk = std::max (pk, b.getMagnitude (0, 512)); } return pk; };
            p.loadPresetIndex (idxOf (p, "Lead", "VA Lead")); run (10);
            juce::MidiBuffer on; on.addEvent (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 100), 0); run (180, on);
            juce::MidiBuffer off; off.addEvent (juce::MidiMessage::noteOff (1, 60), 0); run (1, off);
            p.loadPresetIndex (std::string (mid) == "Init" ? idxOf (p, "Init", "Init") : idxOf (p, "Drum Machine", "Boom Bap")); run (2800);
            p.loadPresetIndex (idxOf (p, "Lead", "VA Lead"));
            worst = std::max (worst, run (28));
        }
        check (worst < 1.0e-5f, "a preset with echo / reverb after one without: no old tail with no key held (peak " + juce::String (juce::Decibels::gainToDecibels (worst, -240.0f), 1) + " dBFS)");
    }


    // ---- the licence gate (1.4.0, owner 7 Nov 2026: "sadece satın alanlar kullansın"; no trial, no free mode).
    // Grants: the production key compiled in, the throwaway key of tests/fixtures/grant_fixture_jingfang.json for the rest.
    {
        using namespace jf::rights;
        const auto fx = juce::JSON::parse (root.getChildFile ("tests/fixtures/grant_fixture_jingfang.json").loadFileAsString());
        const auto testKey = fx.getProperty ("publicKeyJuce", {}).toString();
        const auto machine = fx.getProperty ("machine", {}).toString();
        const juce::int64 t0 = (juce::int64) fx.getProperty ("now", 0);
        auto wire = [&] (const char* k) { return juce::JSON::toString (fx.getProperty (k, {}), true); };

        // production key: the same key as AHENK (one server signs both); a server-signed grant verifies, a test-key grant does not
        const auto ahenkKey = root.getChildFile ("../subverselab-fazilsay/Source/Licensing/GrantKey.h").loadFileAsString();
        const juce::String prodKey (grantPublicKey());
        check (! kGrantKeyIsDev && prodKey.startsWith ("10001,") && prodKey.length() > 500 && prodKey != testKey,
               "the compiled-in key is the production key (" + juce::String (prodKey.length()) + " chars), not the test key");
        if (ahenkKey.isNotEmpty())
            check (ahenkKey.contains (prodKey), "the compiled-in key is AHENK's production key (one server key signs both)");
        const auto prodSample = juce::JSON::parse (root.getChildFile ("tests/fixtures/grant_prod_sample_ahenk.json").loadFileAsString());
        check (verifySignature (prodSample.getProperty ("payload", {}).toString(), prodSample.getProperty ("sig", {}).toString(), prodKey),
               "the production key verifies a grant the production server key signed (grant_prod_sample_ahenk.json)");
        {
            auto bad = prodSample.getProperty ("payload", {}).toString().replace ("\"ends\":2", "\"ends\":3");
            check (! verifySignature (bad, prodSample.getProperty ("sig", {}).toString(), prodKey), "the production key refuses the same grant with one digit changed");
        }
        check (! parseGrantText (wire ("ownedActive"), prodKey).valid, "a grant signed with the test key is refused by the production key");
        check (parseGrantText (wire ("ownedActive"), testKey).valid && ! parseGrantText (wire ("tampered"), testKey).valid,
               "test key: the owned grant verifies, the tampered copy (one letter of the uid) is refused");

        const auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("jf_gate_check");
        dir.deleteRecursively();
        juce::int64 clock = t0;
        auto makeRights = [&]
        {
            Rights::Config c;
            c.publicKey = testKey; c.folder = dir; c.machine = machine; c.network = false;
            c.clock = [&clock] { return clock; };
            return std::make_shared<Rights> (c);
        };
        auto r = makeRights();
        check (! r->owned(), "nothing on disk: locked");
        int refused = 0;
        for (auto k : { "ownedOtherMachine", "ownedAhenk", "trialJingfang", "tampered" }) refused += r->adopt (wire (k)) ? 0 : 1;
        check (refused == 4 && ! r->owned() && ! dir.getChildFile ("owned.json").exists(),
               "refused: another computer's grant, AHENK's grant, a trial grant, a tampered grant (" + juce::String (refused) + " / 4); nothing written");
        check (r->adopt (wire ("ownedExpired")) && ! r->owned(), "an owned grant past its 45 days: locked");
        check (r->adopt (wire ("ownedActive")) && r->owned() && dir.getChildFile ("owned.json").existsAsFile(), "the owned grant: owned, written to owned.json");
        check (makeRights()->owned(), "a new start reads owned.json: owned (offline)");
        const auto g = parseGrantText (wire ("ownedActive"), testKey);
        clock = g.issued + 44 * Rights::kDay;  const bool day44 = makeRights()->owned();
        clock = g.ends;                         const bool day45 = makeRights()->owned();
        clock = g.starts - 2 * Rights::kDay;    const bool before = makeRights()->owned();
        check (day44 && ! day45 && ! before, "offline grace: owned on day 44, locked on day 45, locked with the clock set back before the grant");
        clock = g.issued + 2 * Rights::kDay;    const bool due2 = makeRights()->refreshDue();
        clock = g.issued + 4 * Rights::kDay;
        auto rr = makeRights();
        check (! due2 && rr->refreshDue(), "refresh: not due after 2 days, due after 4 (every 3 days)");
        rr->applyRefreshReply (503, "Service Unavailable");
        rr->applyRefreshReply (0, {});
        rr->applyRefreshReply (200, "{\"ok\":false,\"error\":\"rate\"}");
        check (rr->owned(), "refresh: a 503, no network or another error keep the grant (owned)");
        auto renewed = new juce::DynamicObject(); renewed->setProperty ("ok", true); renewed->setProperty ("grant", fx.getProperty ("ownedActive", {}));
        rr->applyRefreshReply (200, juce::JSON::toString (juce::var (renewed), true));
        check (rr->owned(), "refresh: ok + a new grant: owned");
        rr->applyRefreshReply (200, "{\"ok\":false,\"error\":\"not owned\"}");
        check (! rr->owned() && ! dir.getChildFile ("owned.json").exists() && ! makeRights()->owned(),
               "refresh after a refund (\"not owned\"): locked, owned.json removed, locked on the next start");

        // the processor: locked = silence and the state kept; owned = sound; a refund mid-note = silence
        clock = t0;
        auto locked = makeRights();
        JingFangProcessor::rightsForNewProcessorsForTest() = locked;
        {
            JingFangProcessor a;
            check (! a.unlocked(), "processor with no owned grant: locked");
            a.loadPresetXml (root.getChildFile ("presets/Pad/Warm Pad.xml").loadFileAsString());
            auto* cut = a.apvts.getParameter ("filter.cutoff");
            cut->setValueNotifyingHost (cut->convertTo0to1 (1234.0f));
            a.setRateAndBufferSizeDetails (sr, 512); a.prepareToPlay (sr, 512);
            juce::AudioBuffer<float> b (2, 512);
            auto run = [&] (int blocks, juce::MidiBuffer m = {}) { float pk = 0; for (int n = 0; n < blocks; ++n) { a.processBlock (b, m); m.clear(); pk = std::max (pk, b.getMagnitude (0, 512)); } return pk; };
            juce::MidiBuffer on; on.addEvent (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 100), 0);
            const float lockedPeak = run (100, on);
            a.uiNoteOn (64, 1, 1.0f);
            const float lockedPanel = run (40);
            check (lockedPeak == 0.0f && lockedPanel == 0.0f, "locked: a MIDI note and a panel note play silence (peak " + juce::String (lockedPeak) + ", " + juce::String (lockedPanel) + ")");
            a.uiAllNotesOff();
            juce::MemoryBlock st; a.getStateInformation (st);
            JingFangProcessor c;                                   // also locked
            c.setStateInformation (st.getData(), (int) st.getSize());
            juce::MemoryBlock st2; c.getStateInformation (st2);
            int diffs = 0;
            for (int i = 0; i < svl::kNumParams; ++i) if (a.exactValue (i) != c.exactValue (i)) ++diffs;
            check (diffs == 0 && std::abs (c.exactValue (svl::FLT_CUTOFF) - 1234.0f) < 0.5f && c.currentName() == "Warm Pad" && st == st2,
                   "locked: a project's state loads and saves back unchanged (" + juce::String (diffs) + " values differ, cutoff "
                       + juce::String (c.exactValue (svl::FLT_CUTOFF), 1) + " Hz, " + juce::String ((int) st.getSize()) + " B in = out)");

            ++clock;                                               // sign in: the owned grant arrives
            locked->adopt (wire ("ownedActive"));
            a.runMessageWorkForTest(); for (int i = 0; i < 10; ++i) a.runMessageWorkForTest();
            const float stale = run (20);
            // the engine's idle floor after it starts running again is ~1e-21 (-409 dBFS measured), not a note: under -120 dBFS
            check (a.unlocked() && stale < 1.0e-6f, "signed in: unlocked, and no note from the locked time sounds (peak "
                   + juce::String (juce::Decibels::gainToDecibels (stale, -500.0f), 1) + " dBFS)");
            const float ownedPeak = run (100, on);
            check (ownedPeak > 0.01f, "owned: a MIDI note sounds (peak " + juce::String (juce::Decibels::gainToDecibels (ownedPeak), 1) + " dBFS)");
            locked->applyRefreshReply (200, "{\"ok\":false,\"error\":\"not owned\"}");
            for (int i = 0; i < 11; ++i) a.runMessageWorkForTest();
            run (1);
            const float after = run (40);
            check (! a.unlocked() && after == 0.0f, "refund while a note holds: locked within 1/3 s, silence (peak " + juce::String (after) + ")");
        }
        JingFangProcessor::rightsForNewProcessorsForTest() = nullptr;
        {
            JingFangProcessor d;
            check (d.unlocked(), "the check tools' default processor is owned (no file, no network)");
        }
        dir.deleteRecursively();
    }

    } // only 2

    // ---- 7, 8. the keys (JING FANG 2.0, 22 Dec 2026): a press shorter than a step used to be swallowed by the arp, the sequence and
    // the drum machine (243 of 996, 83 of 288 and 25 of 360 clicks of 100 ms); an MPE note under a Lab tuning stayed on; no pedal
    if (only == 0 || only == 7 || only == 8)
    {
        struct Host : juce::AudioPlayHead
        {
            double bpm = 120, ppq = 0; bool playing = false;
            juce::Optional<PositionInfo> getPosition() const override { PositionInfo i; i.setBpm (bpm); i.setPpqPosition (ppq); i.setIsPlaying (playing); return i; }
        };
        struct Player
        {
            JingFangProcessor& p; Host* host; juce::AudioBuffer<float> buf { 2, 256 }; juce::MidiBuffer m; float peak = 0; bool glowed = false;
            Player (JingFangProcessor& pr, Host* h = nullptr) : p (pr), host (h)
            { p.setPlayHead (h); p.setRateAndBufferSizeDetails (48000, 256); p.prepareToPlay (48000, 256); }
            ~Player() { p.setPlayHead (nullptr); }
            void block()
            {
                p.processBlock (buf, m); m.clear();
                peak = juce::jmax (peak, buf.getMagnitude (0, 256)); glowed = glowed || p.waitingKey() >= 0;
                if (host != nullptr && host->playing) host->ppq += 256.0 / 48000.0 * host->bpm / 60.0;
            }
            void ms (double t) { for (int n = (int) std::ceil (t * 48.0 / 256.0); --n >= 0;) block(); }
            void send (const juce::MidiMessage& x) { m.addEvent (x, 0); }
        };
        jflab::Lab::setUnlockedForTests (true);
        const auto started = juce::Time::getMillisecondCounterHiRes();
        JingFangProcessor p;
        const auto list = p.presets();
        auto val = [&] (const char* id) { return p.exactValue (svl::findParam (id)); };
        auto set = [&] (const char* id, float v) { auto* q = p.apvts.getParameter (id); q->setValueNotifyingHost (q->convertTo0to1 (v)); };
        auto find = [&] (const char* fam, const char* name) { for (int i = 0; i < (int) list.size(); ++i) if (list[(size_t) i].family == fam && list[(size_t) i].name == name) return i; return -1; };
        const int oboe = find ("Winds", "Oboe");
        struct Pattern { int index, kind; };                  // 0 SEQ, 1 drums, 2 ARP
        std::vector<Pattern> pats;
        for (int i = 0; i < (int) list.size(); ++i)
        {
            p.loadPresetIndex (i);
            const bool dr = val ("drums.on") > 0.5f && val ("drums.mode") < 0.5f, sq = val ("seq.on") > 0.5f && val ("seq.mode") < 0.5f, ar = val ("arp.on") > 0.5f;
            if (dr || sq || ar) pats.push_back ({ i, dr ? 1 : sq ? 0 : 2 });
        }
        juce::Random rng (7);
        // own clock: twelve 100 ms clicks per preset, 0.55-1.25 s apart. Heard = the pattern plays a note of its own within the
        // click + 250 ms and the output passes -60 dBFS
        auto clicks = [&] (const Pattern& pt, int n, bool rule)
        {
            p.loadPresetIndex (pt.index); p.uiAllNotesOff();
            Player r (p); p.engineForTestMutable().setEveryPress (rule); r.ms (200);
            int silent = 0;
            for (int c = 0; c < n; ++c)
            {
                const auto before = p.engineForTest().patternNotes(); r.peak = 0;
                p.uiNoteOn (48, -1, 0.8f); r.ms (100); p.uiNoteOff (48, -1); r.ms (250);
                if (p.engineForTest().patternNotes() == before || r.peak < 0.001f) ++silent;
                r.ms (200 + rng.nextInt (700));
            }
            return silent;
        };
        if (only != 8)
        {
            int silent[3] {}, total[3] {}, lost = 0, n = 0; juce::StringArray bad;
            for (const auto& pt : pats)
            {
                const int was = clicks (pt, 12, true);
                silent[pt.kind] += was; total[pt.kind] += 12;
                if (was > 0) bad.add (list[(size_t) pt.index].name + " " + juce::String (was));
            }
            check (total[0] + total[1] >= 1284 && silent[0] + silent[1] + silent[2] == 0,
                   "every short click is heard: silent " + juce::String (silent[0]) + " of " + juce::String (total[0]) + " (SEQ), " + juce::String (silent[1]) + " of " + juce::String (total[1])
                       + " (drums), " + juce::String (silent[2]) + " of " + juce::String (total[2]) + " (ARP)" + (bad.isEmpty() ? juce::String() : ": " + bad.joinIntoString (", ")));
            // negative control: the same clicks with the rule off are swallowed (the test can fail)
            for (const auto& pt : pats) if (pt.kind == 0 && (n += 12) <= 240) lost += clicks (pt, 12, false);
            check (lost > 20, "negative control: with the rule off " + juce::String (lost) + " of 240 clicks are silent");
        }
        if (only != 7)
        {
            {   // a chord tapped on the arp is heard whole, and nothing plays on after it
                p.loadPresetIndex (oboe); p.uiAllNotesOff(); set ("arp.on", 1);
                Player r (p); r.ms (50);
                const auto before = p.engineForTest().patternNotes();
                for (int k : { 60, 64, 67 }) p.uiNoteOn (k, -1, 0.8f);
                r.ms (80); for (int k : { 60, 64, 67 }) p.uiNoteOff (k, -1);
                r.ms (900); const auto played = p.engineForTest().patternNotes() - before; r.ms (1500);
                const auto later = p.engineForTest().patternNotes() - before;
                check (played == 3 && later == 3, "a chord of three tapped for 80 ms on the arp: " + juce::String ((int) played) + " notes, " + juce::String ((int) (later - played)) + " after that");
                set ("arp.on", 0); r.ms (50);
            }
            {   // the host plays: the pattern stays on its bar, the press waits (its key glows) and sounds with the next step that is on
                Host h; int never = 0, late = 0, glow = 0, waitedClicks = 0, n = 0; double worst = 0; juce::StringArray lost;
                for (const auto& pt : pats)
                {
                    p.loadPresetIndex (pt.index); p.uiAllNotesOff();
                    h.playing = true; h.ppq = 0; Player r (p, &h); r.ms (200 + rng.nextInt (400));
                    const double len = pt.kind == 1 ? svl::kStepRateBeats[(int) val ("drums.rate")] * val ("drums.length")
                                     : pt.kind == 0 ? svl::kStepRateBeats[(int) val ("seq.rate")] * val ("seq.length") * 2 : svl::kStepRateBeats[(int) val ("arp.rate")] * 2;
                    for (int c = 0; c < 4; ++c, ++n)
                    {
                        const auto before = p.engineForTest().patternNotes(); r.glowed = false;
                        p.uiNoteOn (48, -1, 0.8f); double t = 0;
                        const double limit = len * 500.0 + 50;                   // a pattern length (120 BPM: a beat is 500 ms) and a little
                        bool up = false;
                        while (t < limit && p.engineForTest().patternNotes() == before)
                        {
                            r.block(); t += 256.0 / 48.0;
                            if (! up && t >= 60) { p.uiNoteOff (48, -1); up = true; }
                        }
                        if (! up) p.uiNoteOff (48, -1);
                        if (p.engineForTest().patternNotes() == before) { ++never; lost.addIfNotAlreadyThere (list[(size_t) pt.index].name); }
                        worst = juce::jmax (worst, t);
                        if (t > 60) { ++waitedClicks; glow += r.glowed ? 1 : 0; }
                        r.ms (400 + rng.nextInt (500));
                        late += p.waitingKey() >= 0 ? 1 : 0;                      // nothing may be left waiting
                    }
                }
                check (never == 0 && late == 0, "host playing: a 60 ms click waits for its step and is heard, never lost " + juce::String (never) + " of " + juce::String (n)
                           + " (longest wait " + juce::String (juce::roundToInt (worst)) + " ms), left waiting " + juce::String (late) + (lost.isEmpty() ? juce::String() : ": " + lost.joinIntoString (", ")));
                check (waitedClicks > 0 && glow == waitedClicks, "the waiting key glows: " + juce::String (glow) + " of " + juce::String (waitedClicks) + " clicks that had to wait");
            }
            // stuck notes: every key on every channel, plain and MPE, without and with a Lab tuning (a falling one, adaptive), through the arp too
            for (int mode = 0; mode < 6; ++mode)
            {
                const bool mpe = (mode & 1) != 0; const int with = mode / 2;      // 0 no tuning, 1 Rast rising / falling + adaptive, 2 the same with the arp on
                p.loadPresetIndex (oboe); p.uiAllNotesOff(); set ("arp.on", with == 2 ? 1.0f : 0.0f);
                auto st = p.labState(); jflab::Tuning t; if (jflab::builtin::find ("rast", t)) st.a = t; st.on = with > 0; st.directional = st.adaptive = with > 0; p.setLabState (st);
                Player r (p); r.ms (50);
                auto cc = [&] (int ch, int c, int v) { r.send (juce::MidiMessage::controllerEvent (ch, c, v)); };
                cc (1, 101, 0); cc (1, 100, 6); cc (1, 6, mpe ? 15 : 0); r.block();
                for (int k = 0; k < 128; ++k)
                {
                    for (int ch = 1; ch <= 16; ++ch) r.send (juce::MidiMessage::noteOn (ch, k, (juce::uint8) 100));
                    r.block(); r.block();
                    for (int ch = 1; ch <= 16; ++ch) r.send (juce::MidiMessage::noteOff (ch, k));
                    r.block();
                }
                r.ms (3000);
                check (p.live().voices == 0 && p.waitingKey() < 0 && p.labSounding().empty(),
                       juce::String (mpe ? "MPE" : "plain MIDI") + (with == 0 ? ", no tuning" : with == 1 ? ", Rast" : ", Rast + arp") + ": 16 channels x 128 keys pressed and let go, "
                           + juce::String (p.live().voices) + " voices left after 3 s");
                cc (1, 101, 0); cc (1, 100, 6); cc (1, 6, 0); r.block(); set ("arp.on", 0);
            }
            {   // the Lab switched off under a held key, and on again: the note-off still ends it. Esc empties the Lab's list of what sounds
                int left = 0;
                for (bool first : { false, true })
                {
                    p.loadPresetIndex (oboe); p.uiAllNotesOff();
                    auto st = p.labState(); st.on = first; p.setLabState (st);
                    Player r (p); r.ms (50);
                    r.send (juce::MidiMessage::noteOn (1, 62, (juce::uint8) 100)); r.ms (100);
                    st.on = ! first; p.setLabState (st); r.ms (50);
                    r.send (juce::MidiMessage::noteOff (1, 62)); r.ms (3000); left += p.live().voices;
                }
                auto st = p.labState(); st.on = true; p.setLabState (st);
                Player r (p); r.ms (50);
                r.send (juce::MidiMessage::noteOn (1, 62, (juce::uint8) 100)); r.ms (100);
                const int listed = (int) p.labSounding().size(); p.uiAllNotesOff(); r.ms (50); const int after = (int) p.labSounding().size(); r.ms (3000);
                check (left == 0, "the Lab switched on or off under a held key: " + juce::String (left) + " voices left");
                check (listed == 1 && after == 0 && p.live().voices == 0, "Esc with a MIDI key held: the Lab's list goes from " + juce::String (listed) + " to " + juce::String (after) + ", " + juce::String (p.live().voices) + " voices");
                st.on = false; p.setLabState (st);
            }
            {   // the sustain pedal (CC64)
                p.loadPresetIndex (oboe); p.uiAllNotesOff();
                Player r (p); r.ms (50);
                auto cc = [&] (int ch, int c, int v) { r.send (juce::MidiMessage::controllerEvent (ch, c, v)); r.block(); };
                auto on = [&] (int ch, int k) { r.send (juce::MidiMessage::noteOn (ch, k, (juce::uint8) 100)); r.block(); };
                auto off = [&] (int ch, int k) { r.send (juce::MidiMessage::noteOff (ch, k)); r.block(); };
                on (1, 60); r.ms (200); cc (1, 64, 127); off (1, 60); r.ms (2000);
                const int held = p.live().voices; cc (1, 64, 0); r.ms (3000); const int after = p.live().voices;
                check (held == 1 && after == 0, "pedal: the key let go with the pedal down sounds on (" + juce::String (held) + " voice after 2 s) and ends when it comes up (" + juce::String (after) + ")");
                on (1, 60); cc (1, 64, 127); off (1, 60); r.ms (100); on (1, 60); r.ms (200); cc (1, 64, 0); r.ms (500);
                const int again = p.live().voices; off (1, 60); r.ms (3000);
                check (again == 1 && p.live().voices == 0, "pedal: a key pressed again under the pedal is held by the finger after the pedal is up (" + juce::String (again) + "), and ends with it (" + juce::String (p.live().voices) + ")");
                cc (1, 101, 0); cc (1, 100, 6); cc (1, 6, 15);
                on (3, 64); r.ms (200); cc (1, 64, 127); off (3, 64); r.ms (1000);
                const int mheld = p.live().voices; cc (1, 64, 0); r.ms (3000);
                check (mheld == 1 && p.live().voices == 0, "pedal on the MPE master channel holds a member channel's note (" + juce::String (mheld) + ", then " + juce::String (p.live().voices) + ")");
                cc (1, 101, 0); cc (1, 100, 6); cc (1, 6, 0);
                on (1, 60); cc (1, 64, 127); off (1, 60); r.ms (100); r.send (juce::MidiMessage::allNotesOff (1)); r.ms (3000);
                const int panic = p.live().voices; on (1, 62); off (1, 62); r.ms (3000);
                check (panic == 0 && p.live().voices == 0, "all notes off lets the pedal go too (" + juce::String (panic) + ", next key " + juce::String (p.live().voices) + ")");
                on (1, 60); cc (1, 64, 127); off (1, 60); r.ms (100); r.send (juce::MidiMessage::allControllersOff (1)); r.ms (3000);
                check (p.live().voices == 0, "reset all controllers lifts the pedal (" + juce::String (p.live().voices) + " voices)");
            }
        }
        jflab::Lab::setUnlockedForTests (false);
        std::printf ("  keys: %d pattern presets, %.0f s\n", (int) pats.size(), (juce::Time::getMillisecondCounterHiRes() - started) / 1000.0);
    }

    // ---- 10. SAVE (2.0): the sound, the pattern, the kit and the Lab's tuning come back as they were
    if (only == 0 || only == 10)
    {
        jflab::Lab::setUnlockedForTests (true);
        const auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("jf_save_check");
        dir.deleteRecursively(); dir.createDirectory();
        JingFangProcessor::userFolderOverrideForTests() = dir;
        auto find = [] (JingFangProcessor& p, const juce::String& fam, const juce::String& name, bool factory)
        { const auto& l = p.presets(); for (int i = 0; i < (int) l.size(); ++i) if (l[(size_t) i].family == fam && l[(size_t) i].name == name && l[(size_t) i].factory == factory) return i; return -1; };
        auto maxDiff = [] (const jflab::Tuning& a, const jflab::Tuning& b)
        { double d = 0; for (bool f : { false, true }) { const auto x = a.table (f), y = b.table (f); for (size_t k = 0; k < 128; ++k) d = std::max (d, (double) std::abs (x[k] - y[k])); } return 100.0 * d; };
        JingFangProcessor p;
        auto oboe = [&find] (JingFangProcessor& x) { return find (x, "Winds", "Oboe", true); };      // asked each time: a save moves the list
        auto hicaz = [] (JingFangProcessor& x) { const auto& l = x.presets(); for (int i = 0; i < (int) l.size(); ++i) if (l[(size_t) i].factory && l[(size_t) i].xml.contains ("<labtuning a=\"hicaz\"/>")) return i; return -1; };
        {   // every built-in tuning, chosen by hand on a preset that has none
            int saved = 0, good = 0; double worst = 0; juce::StringArray bad;
            const auto& all = jflab::builtin::entries();
            for (const auto& e : all)
            {
                p.loadPresetIndex (oboe (p));
                auto st = p.labState(); st.a = jflab::builtin::make (e); st.on = true; p.setLabState (st); p.labTakenByUser();
                saved += p.saveUserPreset ("Winds", "T " + juce::String (e.id)).existsAsFile() ? 1 : 0;
            }
            JingFangProcessor q;                                       // a new start: another plug-in, the files only
            for (const auto& e : all)
            {
                const int i = find (q, "Winds", "T " + juce::String (e.id), false);
                if (i < 0 || ! q.loadPresetIndex (i)) { bad.add (e.id); continue; }
                const double d = maxDiff (q.labState().a, jflab::builtin::make (e)); worst = std::max (worst, d);
                if (q.labState().on && d == 0.0) ++good; else bad.add (e.id);
            }
            check (saved == (int) all.size() && good == saved, "SAVE keeps the Lab's tuning: " + juce::String (good) + " of " + juce::String ((int) all.size()) + " built-in tunings come back with the same table (largest difference "
                       + juce::String (worst, 6) + " ct)" + (bad.isEmpty() ? juce::String() : ": " + bad.joinIntoString (", ")));
        }
        {   // your own .scl, with falling values, its own reference and a name that needs escaping
            jflab::Tuning own;
            const bool read = jflab::scala::readScl ("! mine.scl\nMine <7> & \"more\"\n 7\n!\n 9/8\n 385.123\n 4/3\n 3/2\n 27/16\n 1088.4\n 2/1\n", own);
            own.fall = own.cents; own.fall[1] = 360.5; own.refHz = 432.0; own.refKey = 69; own.middleKey = 62;
            p.loadPresetIndex (oboe (p));
            auto st = p.labState(); st.a = own; st.on = true; st.directional = true; p.setLabState (st); p.labTakenByUser();
            const auto f = p.saveUserPreset ("My Sounds", "Own scale");
            JingFangProcessor q; q.loadPresetIndex (find (q, "My Sounds", "Own scale", false));
            const double d = maxDiff (q.labState().a, own);
            check (read && f.existsAsFile() && q.labState().on && d < 0.001 && q.labState().a.directional() && q.labState().a.name == own.name,
                   "SAVE keeps your own .scl: the same 128 keys up and down (largest difference " + juce::String (d, 6) + " ct), the name \"" + juce::String (q.labState().a.name) + "\"");
        }
        {   // a preset that brought Hicaz, changed to Rast; the switches; a tuning chosen by hand comes back after such a preset
            p.loadPresetIndex (hicaz (p));
            const bool brought = p.labState().on && p.labFromPreset();
            auto st = p.labState(); jflab::builtin::find ("rast", st.a); st.morph = 0.25f; jflab::builtin::find ("ussak", st.b); st.adaptive = true; st.window = 33; st.pull = 0.7f; st.directional = false;
            p.setLabState (st); p.labTakenByUser();
            p.saveUserPreset ("My Sounds", "Rast now");
            JingFangProcessor q; q.loadPresetIndex (find (q, "My Sounds", "Rast now", false));
            const auto& r = q.labState();
            check (brought && r.a.name == "Rast (53)" && r.b.name == "Ussak (53)" && r.on && r.adaptive && ! r.directional && r.morph == 0.25f && r.window == 33.0f && std::abs (r.pull - 0.7f) < 1.0e-6f,
                   "a Hicaz preset changed to Rast is saved as " + juce::String (r.a.name) + ", with morph, adaptive and the falling switch as they were");
            q.loadPresetIndex (oboe (q));
            check (! q.labState().on, "the next plain preset is without a tuning again");
            st = q.labState(); jflab::builtin::find ("ussak", st.a); st.on = true; st.directional = true; st.adaptive = false; st.morph = 0; q.setLabState (st); q.labTakenByUser();
            q.loadPresetIndex (hicaz (q)); const auto during = juce::String (q.labState().a.name); q.loadPresetIndex (oboe (q));
            check (during == "Hicaz (53)" && q.labState().on && q.labState().a.name == "Ussak (53)", "a tuning chosen by hand comes back after a preset that brings its own (" + during + " -> " + juce::String (q.labState().a.name) + ")");
        }
        {   // no tuning; a name that is taken; a FARABI copy's place in the list
            const int violin = find (p, "FARABI", "Violin", true);
            p.loadPresetIndex (violin); { auto st = p.labState(); st.on = false; p.setLabState (st); p.labTakenByUser(); }
            const bool before = JingFangProcessor::userPresetFile ("FARABI", "Violin").existsAsFile();
            auto* cut = p.apvts.getParameter ("filter.cutoff"); cut->setValueNotifyingHost (cut->convertTo0to1 (1234.0f));
            p.setRateAndBufferSizeDetails (sr, 512); p.prepareToPlay (sr, 512); { juce::AudioBuffer<float> b (2, 512); juce::MidiBuffer m; p.processBlock (b, m); }
            const auto f = p.saveUserPreset ("FARABI", "Violin");
            JingFangProcessor q; const int i = find (q, "FARABI", "Violin", false); q.loadPresetIndex (i);
            int diffs = 0; for (int k = 0; k < svl::kNumParams; ++k) if (k != svl::SEQ_SOURCE && k != svl::DRUMS_SOURCE && q.exactValue (k) != p.exactValue (k)) ++diffs;
            check (! before && f == JingFangProcessor::userPresetFile ("FARABI", "Violin") && f.existsAsFile(), "SAVE knows when a preset of yours has that name already (it asks before writing over it)");
            check (i >= 0 && q.presets()[(size_t) i].group == "Bowed" && JingFangProcessor::categoryOf (q.currentGroup()) == "Maqam" && diffs == 0,
                   "a copy of Violin stands with the bowed ones (" + (i >= 0 ? q.presets()[(size_t) i].group : juce::String ("missing")) + "), " + juce::String (diffs) + " values differ");
            check (! f.loadFileAsString().contains ("labtuning"), "saved with the Lab off: the file carries no tuning");
        }
        {   // FARABI's 16 measurement trials ("Wind ney exact / live" ...) are compiled in but never listed (22 Dec, finding F5)
            JingFangProcessor q; int listed = 0, trials = 0;
            for (const auto& e : q.presets())
                if (e.family == "FARABI" && e.factory) { ++listed; if (e.name.endsWith (" exact") || e.name.endsWith (" live")) ++trials; }
            juce::StringArray groups; for (const auto& e : q.presets()) if (e.family == "FARABI") groups.addIfNotAlreadyThere (e.group);
            check (trials == 0 && listed == 10 && groups.size() == 3,
                   "FARABI in the list: " + juce::String (listed) + " instruments, " + juce::String (trials) + " measurement trials, groups " + groups.joinIntoString (" "));
            juce::StringArray named;                          // the panel and SAVE name the group, never that product; a song that comes back too
            for (int i = 0; i < (int) q.presets().size(); ++i)
                if (const auto e = q.presets()[(size_t) i]; e.family == "FARABI")
                {
                    q.loadPresetIndex (i); juce::MemoryBlock m; q.getStateInformation (m);
                    JingFangProcessor r; r.setStateInformation (m.getData(), (int) m.getSize());
                    if (q.shownFamily() != e.group || r.shownFamily() != e.group) named.add (e.name + ": " + q.shownFamily() + " / " + r.shownFamily());
                }
            check (named.isEmpty(), "they are shown as Wind, Bowed or Plucked, also when a song comes back" + (named.isEmpty() ? juce::String() : " NOT " + named.joinIntoString (", ")));
        }
        JingFangProcessor::userFolderOverrideForTests() = juce::File();
        dir.deleteRecursively();
        jflab::Lab::setUnlockedForTests (false);
    }

    // ---- 11. the tail a host is told (2.0): it was always 2.0 s, so a bounce cut long reverbs and echoes
    if (only == 0 || only == 11)
    {
        JingFangProcessor p; juce::String text; bool ok = true;
        int at = -1; for (int i = 0; i < (int) p.presets().size(); ++i) if (p.presets()[(size_t) i].family == "Winds" && p.presets()[(size_t) i].name == "Oboe") at = i;
        auto set = [&p] (const char* id, float v) { auto* q = p.apvts.getParameter (id); q->setValueNotifyingHost (q->convertTo0to1 (v)); };
        auto run = [&p] (double sec, juce::MidiBuffer first = {}) { std::vector<float> x; juce::AudioBuffer<float> b (2, 256); for (int n = (int) std::ceil (sec * 48000 / 256); --n >= 0;) { p.processBlock (b, first); first.clear(); x.insert (x.end(), b.getReadPointer (0), b.getReadPointer (0) + 256); } return x; };
        auto rms = [] (const std::vector<float>& x, size_t a, size_t b) { double s = 0; for (size_t i = a; i < b; ++i) s += (double) x[i] * x[i]; return 10.0 * std::log10 (std::max (1.0e-30, s / (double) (b - a))); };
        auto key = [] (int k, bool on) { juce::MidiBuffer m; m.addEvent (on ? juce::MidiMessage::noteOn (1, k, (juce::uint8) 100) : juce::MidiMessage::noteOff (1, k), 0); return m; };
        struct T { const char* what; float rev, decay, echo, fb; };
        for (const auto& t : { T { "dry", 0, 1, 0, 0 }, T { "reverb 12 s", 1, 12, 0, 0 }, T { "echo 80 %", 0, 1, 1, 0.8f }, T { "both", 0.5f, 6, 0.5f, 0.6f } })
        {
            p.loadPresetIndex (at); set ("fx.reverb.mix", t.rev); set ("fx.reverb.decay", t.decay); set ("fx.echo.mix", t.echo); set ("fx.echo.feedback", t.fb);
            p.setRateAndBufferSizeDetails (48000, 256); p.prepareToPlay (48000, 256);
            const auto head = run (1.0, key (60, true)); const double loud = rms (head, 24000, 48000), told = p.getTailLengthSeconds();
            const auto x = run (told + 0.4, key (60, false)); const size_t end = (size_t) (told * 48000);
            const double atEnd = rms (x, end, end + 9600) - loud;
            // half way through, the sound must still be there: a tail far too long makes hosts write minutes of silence
            const double half = rms (x, end / 2, end / 2 + 9600) - loud;
            ok = ok && atEnd < -50.0 && (told < 1.0 || half > -90.0);
            text << (text.isEmpty() ? "" : "; ") << t.what << " " << juce::String (told, 1) << " s, " << juce::String (half, 1) << " dB half way, " << juce::String (atEnd, 1) << " dB left";
        }
        check (ok, "the tail told to the host: " + text);
    }

    // ---- 12. the selectors (2.0): an oscillator offers the types the panel has knobs for; a preset's bowed or plucked voice keeps its own
    if (only == 0 || only == 12)
    {
        JingFangProcessor p;
        auto find = [&p] (const char* fam, const char* name) { for (int i = 0; i < (int) p.presets().size(); ++i) if (p.presets()[(size_t) i].family == fam && p.presets()[(size_t) i].name == name) return i; return -1; };
        p.loadPresetIndex (find ("Winds", "Oboe"));
        std::set<int> seen;
        {
            jfui::TypeStepper s (p, "osc1.type");
            for (int i = 0; i < 24; ++i) { s.step (i < 12 ? 1 : -1); seen.insert (s.value()); }
        }
        check ((int) seen.size() == (int) svl::OscType::string + 1 && *seen.rbegin() == (int) svl::OscType::string, "OSC 1's arrows walk through " + juce::String ((int) seen.size()) + " types, off to string");
        p.loadPresetIndex (find ("FARABI", "Violin"));
        int own = -1, osc = 0;
        for (int o = 1; o <= 3 && own < 0; ++o)
            if (const int v = juce::roundToInt (p.apvts.getRawParameterValue ("osc" + juce::String (o) + ".type")->load()); v > (int) svl::OscType::string) { own = v; osc = o; }
        {
            jfui::TypeStepper s (p, "osc" + juce::String (osc) + ".type");
            s.step (1); const int away = s.value(); s.step (-1);
            check (own == (int) svl::OscType::bowed && away == 0 && s.value() == own && s.offered().size() == 9, "Violin's OSC " + juce::String (osc) + " is " + svl::kOscTypeNames[juce::jmax (0, own)] + ": one step on is off, one back is bowed again");
        }
        int outside = 0; juce::StringArray maqam;
        for (const auto& e : p.presets()) { if (e.factory && JingFangProcessor::categoryOf (e.group) == "Yours") ++outside; if (e.family == "FARABI") maqam.addIfNotAlreadyThere (e.group); }
        check (outside == 0 && maqam.size() == 3, "every factory preset has its place in the list; FARABI's stand under " + maqam.joinIntoString (", ") + " (" + juce::String (outside) + " outside)");
    }

    // ---- 13. the lists a VST3 host sees (2.0). It keeps a list in the song as a share of 0 to 1 (Ableton Live too), so the items 1.4.0 had must stay at their places
    if (only == 0 || only == 13)
    {
        const auto old = juce::JSON::parse (root.getChildFile ("tests/fixtures/vst3_lists_140.json").loadFileAsString()).getProperty ("lists", {});
        auto made = [] (juce::AudioProcessor::WrapperType t) { juce::AudioProcessor::setTypeOfNextNewPlugin (t); auto p = std::make_unique<JingFangProcessor>(); juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_Undefined); return p; };
        const auto vst3 = made (juce::AudioProcessor::wrapperType_VST3), au = made (juce::AudioProcessor::wrapperType_AudioUnit);
        auto text = [] (juce::AudioProcessorParameter* q, float v) { return q->getText (v, 64); };
        int lists = 0, places = 0, moved = 0, auMoved = 0, grown = 0, newItems = 0, unreachable = 0, byKnob = 0, trips = 0, lost = 0, defaults = 0; juce::String first;
        std::vector<juce::String> grownIds;
        for (const auto& id : JingFangProcessor::paramIds())
        {
            auto* v = vst3->apvts.getParameter (id); auto* a = au->apvts.getParameter (id);
            const auto* was = old[juce::Identifier (v->getName (64))].getArray();
            const auto* choice = dynamic_cast<juce::AudioParameterChoice*> (v);
            if (text (v, v->getDefaultValue()) != text (a, a->getDefaultValue())) ++defaults;
            if (choice == nullptr) continue;
            const int n = choice->choices.size();
            for (int i = 0; i < n; ++i)
            {   // every item can be set by the host and read back, in both
                ++trips;
                for (auto* q : { v, a }) { q->setValueNotifyingHost (q->convertTo0to1 ((float) i)); if (juce::roundToInt (q->convertFrom0to1 (q->getValue())) != i || q->getCurrentValueAsText() != choice->choices[i]) ++lost; }
            }
            if (was == nullptr) continue;
            const int m = was->size(); ++lists;
            for (int k = 0; k < m; ++k)
            {
                ++places;
                const auto want = (*was)[k].toString();
                if (const auto now = text (v, (float) k / (float) (m - 1)); now != want) { ++moved; if (first.isEmpty()) first = v->getName (64) + ": " + want + " is now " + now; }
                if (text (a, (float) k / (float) (n - 1)) != want) ++auMoved;                 // an AU host keeps the item's number
            }
            if (n == m) continue;
            ++grown; grownIds.push_back (id);
            juce::StringArray said, knob;
            for (int i = 0; i < v->getNumSteps(); ++i) said.addIfNotAlreadyThere (text (v, (float) i / (float) (v->getNumSteps() - 1)));
            for (int i = 0; i < 128; ++i) knob.addIfNotAlreadyThere (text (v, (float) i / 127.0f));
            for (int i = m; i < n; ++i) { ++newItems; if (! said.contains (choice->choices[i])) ++unreachable; if (! knob.contains (choice->choices[i])) ++byKnob; }
        }
        check (lists > 200 && moved == 0, "VST3: " + juce::String (lists) + " lists of 1.4.0, " + juce::String (places) + " places, " + juce::String (moved) + " say something else now" + (first.isEmpty() ? juce::String() : " (" + first + ")"));
        check (auMoved == 0, "AU: the items keep their numbers (" + juce::String (auMoved) + " moved)");
        check (grown == 131 && unreachable == 0 && byKnob == 0, "VST3: " + juce::String (grown) + " lists have grown; of their " + juce::String (newItems) + " new items " + juce::String (unreachable) + " have no place of their own and "
               + juce::String (byKnob) + " cannot be reached with a MIDI knob (128 places)");
        check (lost == 0 && defaults == 0, "every item of every list, set by the host and read back: " + juce::String (trips) + " x 2, " + juce::String (lost) + " lost; " + juce::String (defaults) + " other defaults");
        // a song saved with one format opens in the other: the state holds the items themselves
        {
            juce::Random r (20261222); juce::MemoryBlock mb; int other = 0;
            for (const auto& id : grownIds) { auto* q = vst3->apvts.getParameter (id); q->setValueNotifyingHost (q->convertTo0to1 ((float) r.nextInt (dynamic_cast<juce::AudioParameterChoice*> (q)->choices.size()))); }
            vst3->getStateInformation (mb); au->setStateInformation (mb.getData(), (int) mb.getSize());
            for (const auto& id : JingFangProcessor::paramIds()) if (std::abs (vst3->apvts.getRawParameterValue (id)->load() - au->apvts.getRawParameterValue (id)->load()) > 1.0e-4f) ++other;
            check (other == 0 && grownIds.size() == 131, "a VST3 song opened as AU: " + juce::String (other) + " of " + juce::String (JingFangProcessor::paramIds().size()) + " values differ");
        }
        // the panel's own controls in the VST3: the arrows of a list walk through every item once
        for (const char* id : { "osc1.type", "drums.t1.s1" })
        {
            auto* q = vst3->apvts.getParameter (id); q->setValueNotifyingHost (q->convertTo0to1 (0.0f));
            jfui::TypeStepper s (*vst3, id); juce::StringArray walk { q->getCurrentValueAsText() };
            for (int i = 1; i < (int) s.offered().size(); ++i) { s.step (1); walk.add (q->getCurrentValueAsText()); }
            const int seen = walk.size(); walk.removeDuplicates (false);
            check (walk.size() == seen && seen == (juce::String (id) == "osc1.type" ? 8 : 4), juce::String ("the panel in the VST3, ") + id + ": " + walk.joinIntoString (", "));
        }
    }

    // ---- 14. the desktop app's sound card (2.0, from FARABI's checks)
    if (only == 0 || only == 14)
    {
        // invented cards, 32000 to 96000 Hz, blocks of 16 to 1024
        using jf::SoundCard;
        auto same = [] (const juce::String& got, const juce::String& wanted, const juce::String& what) { check (got == wanted, "sound card, " + what + ": " + got + (got == wanted ? juce::String() : ", wanted " + wanted)); };
        auto saved = [] (const juce::String& name, double rate, int size)
        {
            juce::XmlElement x ("DEVICESETUP");
            x.setAttribute ("deviceType", "Invented"); x.setAttribute ("audioOutputDeviceName", name); x.setAttribute ("audioInputDeviceName", "");
            x.setAttribute ("audioDeviceRate", rate); x.setAttribute ("audioDeviceBufferSize", size);
            return x;
        };
        { CardRig m ({ "Speakers" }); m.initialise (0, 2, nullptr, true); same (m.now(), "Speakers 32000 Hz 16", "negative control, JUCE by itself on a first start"); }
        {
            CardRig m ({ "Speakers", "Interface" }); SoundCard c (m); c.open (nullptr);
            same (m.now(), "Speakers 48000 Hz 512", "first start, it keeps the rate it has");
            check (m.createStateXml() == nullptr && m.opened() == 1, "  opened once, and nothing is written as if somebody had picked it");
        }
        for (const int size : { 128, 16 })
        {
            CardRig m ({ "Speakers", "Interface" }); SoundCard c (m); const auto x = saved ("Interface", 96000, size); c.open (&x);
            same (m.now(), "Interface 96000 Hz " + juce::String (size), "the saved card comes back as it was picked");
        }
        {
            CardRig m ({ "Speakers" }); SoundCard c (m); const auto x = saved ("Interface", 96000, 128); c.open (&x);
            same (m.now(), "Speakers 48000 Hz 512", "the saved card is not plugged in");
            const auto kept = m.createStateXml();
            check (kept != nullptr && kept->getStringAttribute ("audioOutputDeviceName") == "Interface" && kept->getIntAttribute ("audioDeviceBufferSize") == 128, "  and it stays the saved one, for the next start");
        }
        for (const bool picked : { true, false })
        {
            CardRig m ({ "Interface", "Speakers" }); SoundCard c (m); m.cards->specs["Interface"].rate = 44100;
            const auto x = saved ("Interface", 44100, 256); c.open (picked ? &x : nullptr); m.now();
            m.cards->unplug ("Interface");
            same (m.now(), "Speakers 44100 Hz 512", juce::String ("pulled out while it plays, ") + (picked ? "a saved one" : "nothing saved"));
            const int n = m.opened(); m.now(); check (m.opened() == n, "  and no card is opened again and again");
            auto pick = m.getAudioDeviceSetup(); pick.bufferSize = 64; pick.sampleRate = 96000; m.setAudioDeviceSetup (pick, true);
            same (m.now(), "Speakers 96000 Hz 64", "  what is picked afterwards stays");
        }
        { CardRig m ({ "Small" }); SoundCard c (m); m.cards->specs["Small"].blocks = { 64, 128, 256 }; c.open (nullptr); same (m.now(), "Small 48000 Hz 256", "one with blocks up to 256"); }
        {
            CardRig m ({ "Only one" }); SoundCard c (m); c.open (nullptr); m.now(); m.cards->unplug ("Only one");
            same (m.now(), "none", "the only one is pulled out");
            const int n = m.opened(); m.now(); check (m.opened() == n, "  and nothing is tried again and again");
        }
        for (const bool quiet : { false, true })
        {   // on macOS the player's question for the workgroup, twice in every block, holds the audio thread for as long as the system loads a part of itself (50 to 65 ms in 8 of 14 starts, 22 Dec 2026)
            CardRig m ({ "Speakers" }); JingFangProcessor p; juce::AudioProcessorPlayer player;
            p.loadPresetIndex (0); player.setProcessor (&p); m.addAudioCallback (&player);
            std::unique_ptr<jf::QuietCallback> q; if (quiet) q = std::make_unique<jf::QuietCallback> (m, player);
            SoundCard c (m); c.open (nullptr); m.now();
            auto* card = dynamic_cast<InventedCard*> (m.getCurrentAudioDevice());
            juce::AudioBuffer<float> b (2, 512); float before = 0, during = 0;
            auto play = [&] (int blocks) { float pk = 0; for (int i = 0; i < blocks; ++i) { card->cb->audioDeviceIOCallbackWithContext (nullptr, 0, b.getArrayOfWritePointers(), 2, 512, {}); pk = std::max (pk, b.getMagnitude (0, 512)); } return pk; };
            const int asked = card->asked;
            before = play (50); p.uiNoteOn (60, -1, 0.8f); during = play (50); p.uiNoteOff (60, -1);
            const int now = card->asked - asked;
            check (now == (quiet ? 0 : 200) && before == 0.0f && during > 0.001f && p.getSampleRate() == 48000.0 && p.getBlockSize() == 512,
                   juce::String (quiet ? "the app's way: " : "negative control, JUCE's own way: ") + juce::String (now) + " questions to the card in 100 blocks; silent before the key, peak "
                   + juce::String (during, 3) + " with it, " + juce::String (p.getSampleRate(), 0) + " Hz in blocks of " + juce::String (p.getBlockSize()));
            q = nullptr; m.removeAudioCallback (&player); player.setProcessor (nullptr);
        }
        {   // no preset makes a sound by itself when it is only loaded
            JingFangProcessor p; p.setRateAndBufferSizeDetails (44100, 512); p.prepareToPlay (44100, 512);
            juce::AudioBuffer<float> b (2, 512); juce::MidiBuffer none; int loud = 0, tiny = 0; float worst = 0; juce::String which;
            for (int i = 0; i < (int) p.presets().size(); ++i)
            {
                p.loadPresetIndex (i); float pk = 0;
                for (int k = 0; k < 40; ++k) { b.clear(); p.processBlock (b, none); pk = std::max (pk, b.getMagnitude (0, 512)); }
                if (pk > 0.0f) { ++tiny; if (pk > worst) { worst = pk; which = p.currentName(); } }
                if (pk > 1.0e-6f) ++loud;
            }
            check (loud == 0, juce::String ((int) p.presets().size()) + " presets only loaded, no key: " + juce::String (tiny) + " not exactly zero, " + juce::String (loud) + " over -120 dB; the loudest "
                   + (tiny > 0 ? which + " " + juce::String (juce::Decibels::gainToDecibels (worst, -300.0f), 1) + " dB" : juce::String ("0")));
        }
    }

    // ---- 15. chords from a MIDI keyboard (owner 27 Dec: "midi klavye var ve akorlar klavyeye oturmuyor"). A keyboard sends a
    // chord's notes a few ms apart, in whatever order the fingers land; a maqam with falling values must give every key of the
    // chord the same pitch whatever that order is (a falling value only for a note that follows a higher one as a melody does).
    if (only == 0 || only == 15)
    {
        JingFangProcessor p;
        p.loadPresetIndex (0);
        p.setRateAndBufferSizeDetails (48000, 256); p.prepareToPlay (48000, 256);
        juce::AudioBuffer<float> buf (2, 256); juce::MidiBuffer m;
        auto blocks = [&] (int n) { for (int i = 0; i < n; ++i) { p.processBlock (buf, m); m.clear(); } };
        const std::vector<std::vector<int>> chords { { 57, 60, 64 }, { 60, 64, 67 }, { 62, 65, 69 }, { 64, 67, 71 }, { 55, 59, 62 }, { 59, 62, 65, 69 }, { 53, 57, 60, 64 }, { 62, 66, 69 }, { 59, 62, 66 }, { 54, 57, 62, 66 } };
        int makams = 0, chordsDiffer = 0, chordsTried = 0; float worst = 0; juce::String worstText;
        for (const char* id : { "ussak", "huzzam", "hicaz", "rast", "saba", "segah", "kurdi" })
        {
            auto st = p.labState(); jflab::Tuning t; if (! jflab::builtin::find (id, t)) continue;
            if (! t.directional()) continue;
            ++makams; st.a = t; st.on = true; st.directional = true; st.adaptive = false; st.morph = 0; p.setLabState (st); p.labTakenByUser();
            blocks (2);
            for (int lead : { -1, 72 })                                           // a new phrase; after a melody note (C5, 0.3 s before)
            for (const auto& c : chords)
            {
                std::map<int, float> got[2];
                for (int order = 0; order < 2; ++order)
                {
                    blocks (400);                                                  // > 1.5 s: a new phrase
                    if (lead >= 0) { m.addEvent (juce::MidiMessage::noteOn (1, lead, (juce::uint8) 100), 0); blocks (40); m.addEvent (juce::MidiMessage::noteOff (1, lead), 0); blocks (20); }
                    for (size_t i = 0; i < c.size(); ++i)
                        m.addEvent (juce::MidiMessage::noteOn (1, c[order == 0 ? i : c.size() - 1 - i], (juce::uint8) 100), (int) i * 72);   // 1.5 ms apart
                    blocks (4);
                    for (auto& [k, pitch] : p.labSounding()) got[order][k] = pitch;
                    for (int k : c) m.addEvent (juce::MidiMessage::noteOff (1, k), 0);
                    blocks (4);
                }
                ++chordsTried;
                float d = 0; juce::String txt;
                for (int k : c)
                {
                    const float a = got[0].count (k) ? got[0][k] : -1, b = got[1].count (k) ? got[1][k] : -1;
                    d = juce::jmax (d, std::abs (a - b) * 100.0f);
                    txt << k << ": " << juce::String (a, 3) << "/" << juce::String (b, 3) << " ";
                }
                if (d > 0.01f) ++chordsDiffer;
                if (d > worst) { worst = d; worstText = juce::String (id) + " " + txt; }
                std::printf ("  chord %-7s %s%s up/down: %s(%.2f ct)\n", id, lead < 0 ? "" : "after 72, ", juce::String (c[0]).toRawUTF8(), txt.toRawUTF8(), d);
            }
        }
        check (makams > 0 && chordsDiffer == 0, juce::String (makams) + " maqams with falling values, " + juce::String (chordsTried)
                   + " chords (new phrase and after a melody note) sent low-to-high and high-to-low 1.5 ms apart: " + juce::String (chordsDiffer) + " sound otherwise (largest "
                   + juce::String (worst, 1) + " ct" + (worstText.isEmpty() ? juce::String() : ", " + worstText) + ")");
    }

    std::printf ("\nplugin_check: %d passed, %d failed\n", gPass, gFail);
    return gFail == 0 ? 0 : 1;
}
