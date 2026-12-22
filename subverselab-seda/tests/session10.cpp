/*  A session saved with SEDA 1.0.0 must open in this version on CIRCUIT 1.0 and give the same samples, bit for bit.
    One source, two programs:
        session10_released <folder>          compiled with the released processor (tests/released_1.0.0): writes per case the state a host would store and what a 1.0.0 that opens it plays
        session10_now <folder>               compiled with this processor: opens those states, plays the same and compares
        session10_now <folder> <SEDA.component>   the same comparison for an installed 1.0.0 AU, through its own session loading: shows that the reference is the plug-in people have
    52 cases of 6 s: the defaults, the four SOURCE programs, then random settings of all 23 parameters; 44.1 / 48 / 96 kHz, five block sizes, state loaded before or after prepareToPlay,
    host playing or standing, tempo changes and automation on the way, a mono track in every eighth case. Exit code 0 only if everything is equal. */
#if defined (__APPLE__) && ! SEDA_RELEASED
 #include <CoreFoundation/CoreFoundation.h>   // before JUCE: both have a Point
#endif
#include <JuceHeader.h>
#include "PluginProcessor.h"
#include <cmath>
#include <cstdio>

namespace
{
using Audio = std::vector<std::vector<float>>;
constexpr int kCases = 52;
constexpr double kSeconds = 6.0;

struct Rng
{
    juce::uint64 s;
    explicit Rng (juce::uint64 seed) : s (seed * 0x9E3779B97F4A7C15ull + 1) {}
    double uni() { s ^= s >> 12; s ^= s << 25; s ^= s >> 27; return (double) ((s * 0x2545F4914F6CDD1Dull) >> 11) / 9007199254740992.0; }
};

struct Move { int block; juce::String id; float value; };
struct Case
{
    double sr = 48000.0, bpm = 120.0, bpm2 = 120.0; int block = 512, channels = 2, program = 0; bool playing = true, stateFirst = true;
    std::vector<std::pair<juce::String, float>> set;   // normalised
    std::vector<Move> moves;
};

/** The 23 parameters of 1.0.0 in their order. */
juce::StringArray ids()
{
    return { "voice", "time", "sync", "note", "noteAuto", "feedback", "mix", "age", "comp", "tone", "rate", "depth", "shape", "stereo", "width", "listen", "source", "duck", "throw", "wetHp", "bypass", "runaway", "chaos" };
}

Case makeCase (int n)
{
    Case c; Rng r ((juce::uint64) n + 11);
    const double srs[] = { 48000.0, 44100.0, 96000.0 }; const int blocks[] = { 512, 64, 333, 1024, 128 };
    c.sr = srs[n % 3]; c.block = blocks[n % 5]; c.stateFirst = n % 2 == 0; c.playing = n % 7 != 3; c.channels = n % 8 == 7 ? 1 : 2;
    c.bpm = 60.0 + std::floor (r.uni() * 120.0); c.bpm2 = n % 4 == 1 ? 60.0 + std::floor (r.uni() * 120.0) : c.bpm;
    if (n == 0) return c;
    if (n <= 4) { c.program = n; c.set = { { "listen", 1.0f }, { "sync", n % 2 == 0 ? 1.0f : 0.0f } }; }
    else
        for (auto& id : ids())
        {
            float v = (float) r.uni();
            if (id == "bypass") v = n % 13 == 6 ? 1.0f : 0.0f;
            if (id == "mix") v = 0.25f + 0.75f * v;
            c.set.push_back ({ id, v });
        }
    const int total = (int) (kSeconds * c.sr) / c.block;
    for (int m = 0; m < (n % 3 == 0 ? 0 : 6); ++m)
    {
        const auto id = ids()[(int) (r.uni() * 23.0)];
        c.moves.push_back ({ (int) ((0.15 + 0.8 * r.uni()) * total), id, id == "mix" ? 0.6f : (float) r.uni() });
    }
    return c;
}

/** Phrases, plucks and a noise burst with silence in between, so that duck, throw, NOTE AUTO and the tails all have something to do. */
Audio programme (const Case& c, int n)
{
    Audio a ((size_t) c.channels, std::vector<float> ((size_t) (kSeconds * c.sr), 0.0f)); Rng r ((juce::uint64) n + 501);
    const int len = (int) a[0].size(); double t0 = 0.05; int note = n;
    while (t0 < kSeconds - 1.2)
    {
        const int kind = (int) (r.uni() * 3.0), words = 2 + (int) (r.uni() * 5.0); const double level = 0.05 + 0.4 * r.uni();
        for (int w = 0; w < words; ++w)
        {
            const double f0 = 110.0 * std::pow (2.0, (double) ((note++ * 5) % 24) / 12.0), dur = kind == 1 ? 0.12 : 0.32;
            for (int i = 0; i < (int) (dur * c.sr); ++i)
            {
                const int k = (int) (t0 * c.sr) + i; if (k >= len) break;
                const double t = (double) i / c.sr, env = kind == 1 ? std::exp (-t * 30.0) : std::min (1.0, t / 0.01) * std::min (1.0, (dur - t) / 0.03);
                for (size_t ch = 0; ch < a.size(); ++ch)
                {
                    double v = 0.0;
                    if (kind == 2) v = 2.0 * r.uni() - 1.0; else for (int h = 1; h <= 4; ++h) v += std::sin (2.0 * juce::MathConstants<double>::pi * f0 * h * t + 0.7 * h * (double) ch) / h;
                    a[ch][(size_t) k] += (float) (level * env * v * (ch == 0 ? 1.0 : 0.8));
                }
            }
            t0 += dur + 0.04;
        }
        t0 += 0.2 + 0.9 * r.uni();
    }
    return a;
}

struct Head : juce::AudioPlayHead
{
    double bpm = 120.0, ppq = 0.0; juce::int64 sample = 0; bool playing = true;
    juce::Optional<PositionInfo> getPosition() const override
    {
        PositionInfo i; i.setBpm (bpm); i.setPpqPosition (ppq); i.setPpqPositionOfLastBarStart (std::floor (ppq / 4.0) * 4.0); i.setTimeSignature (TimeSignature { 4, 4 });
        i.setIsPlaying (playing); i.setTimeInSamples (sample);
        return i;
    }
};

juce::AudioProcessorParameter* findParam (juce::AudioProcessor& p, const juce::String& id)
{
    for (auto* q : p.getParameters()) if (auto* w = dynamic_cast<juce::AudioProcessorParameterWithID*> (q)) if (w->paramID == id) return q;
    return nullptr;
}

/** Plays the case through a processor that was already told its layout. `move` sets a parameter as the host's automation would. */
Audio play (juce::AudioProcessor& p, const Case& c, const Audio& in, std::function<void (const Move&)> move)
{
    Head head; head.bpm = c.bpm; head.playing = c.playing; p.setPlayHead (&head);
    Audio out = in; juce::AudioBuffer<float> buf (c.channels, c.block); juce::MidiBuffer midi; const int n = (int) in[0].size(); int b = 0;
    for (int pos = 0; pos < n; pos += c.block, ++b)
    {
        const int len = juce::jmin (c.block, n - pos);
        if (pos > n * 2 / 3) head.bpm = c.bpm2;
        for (auto& m : c.moves) if (m.block == b) move (m);
        buf.setSize (c.channels, len, false, false, true);
        for (int ch = 0; ch < c.channels; ++ch) std::copy (in[(size_t) ch].begin() + pos, in[(size_t) ch].begin() + pos + len, buf.getWritePointer (ch));
        p.processBlock (buf, midi);
        if (c.playing) { head.ppq += (double) len * head.bpm / (60.0 * c.sr); head.sample += len; }
        for (int ch = 0; ch < c.channels; ++ch) std::copy (buf.getReadPointer (ch), buf.getReadPointer (ch) + len, out[(size_t) ch].begin() + pos);
    }
    p.setPlayHead (nullptr);
    return out;
}

void layOut (juce::AudioProcessor& p, const Case& c)
{
    const auto set = c.channels == 1 ? juce::AudioChannelSet::mono() : juce::AudioChannelSet::stereo();
    auto l = p.getBusesLayout(); l.inputBuses.set (0, set); l.outputBuses.set (0, set);
    if (! p.setBusesLayout (l)) { std::printf ("setBusesLayout refused\n"); std::exit (2); }
    p.setRateAndBufferSizeDetails (c.sr, c.block);
}

/** A session is opened: a new instance, the stored state, prepareToPlay (hosts do the last two in either order), then playback. */
Audio open (SedaAudioProcessor& p, const Case& c, const juce::MemoryBlock& state, const Audio& in)
{
    layOut (p, c);
    if (! c.stateFirst) p.prepareToPlay (c.sr, c.block);
    p.setStateInformation (state.getData(), (int) state.getSize());
    if (c.stateFirst) p.prepareToPlay (c.sr, c.block);
    return play (p, c, in, [&p] (const Move& m) { findParam (p, m.id)->setValueNotifyingHost (m.value); });
}

juce::File file (const juce::File& dir, int n, const char* what) { return dir.getChildFile ("case" + juce::String (n).paddedLeft ('0', 2) + what); }
} // namespace

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI init; std::setvbuf (stdout, nullptr, _IOLBF, 0);
    if (argc < 2) { std::printf ("%s <folder>\n", argv[0]); return 2; }
    const auto dir = juce::File::getCurrentWorkingDirectory().getChildFile (argv[1]); dir.createDirectory();

#if SEDA_RELEASED
    for (int n = 0; n < kCases; ++n)
    {
        const auto c = makeCase (n); const auto in = programme (c, n); juce::MemoryBlock state, raw, sound;
        {
            SedaAudioProcessor made; layOut (made, c); made.prepareToPlay (c.sr, c.block);
            for (auto& s : c.set) findParam (made, s.first)->setValueNotifyingHost (s.second);
            if (c.program > 0) made.applyProgram (c.program);
            made.getStateInformation (state);
        }
        SedaAudioProcessor opened; const auto out = open (opened, c, state, in);
        SedaAudioProcessor still; still.setStateInformation (state.getData(), (int) state.getSize());
        for (auto& id : ids()) { const float v = still.apvts.getRawParameterValue (id)->load(); raw.append (&v, sizeof v); }
        const double tail = still.getTailLengthSeconds(); raw.append (&tail, sizeof tail);
        for (auto& ch : out) sound.append (ch.data(), ch.size() * sizeof (float));
        file (dir, n, ".state").replaceWithData (state.getData(), state.getSize());
        file (dir, n, ".raw").replaceWithData (raw.getData(), raw.getSize());
        file (dir, n, ".f32").replaceWithData (sound.getData(), sound.getSize());
    }
    std::printf ("session10_released: SEDA %s, %d cases written\n", JucePlugin_VersionString, kCases);
    return 0;
#else
    int pass = 0, fail = 0;
    auto check = [&] (bool ok, const juce::String& t) { std::printf ("[%s] %s\n", ok ? "PASS" : "FAIL", t.toRawUTF8()); (ok ? pass : fail)++; };
    const juce::String component = argc > 2 ? argv[2] : "";
    juce::AudioPluginFormatManager fm; juce::OwnedArray<juce::PluginDescription> found;
   #if JUCE_MAC
    if (component.isNotEmpty())
    {
        fm.addFormat (new juce::AudioUnitPluginFormat());
        for (auto* f : fm.getFormats()) f->findAllTypesForFile (found, juce::File::getCurrentWorkingDirectory().getChildFile (component).getFullPathName());
        if (found.isEmpty()) { std::printf ("no AU found at %s\n", component.toRawUTF8()); return 2; }
        std::printf ("AU: %s %s, %s\n", found[0]->name.toRawUTF8(), found[0]->version.toRawUTF8(), found[0]->fileOrIdentifier.toRawUTF8());
        if (found[0]->version != "1.0.0") { std::printf ("that is not 1.0.0: nothing compared\n"); return 2; }
    }
   #endif
    for (int n = 0; n < kCases; ++n)
    {
        const auto c = makeCase (n); const auto in = programme (c, n);
        juce::MemoryBlock state, raw, sound;
        if (! file (dir, n, ".state").loadFileAsData (state) || ! file (dir, n, ".raw").loadFileAsData (raw) || ! file (dir, n, ".f32").loadFileAsData (sound)) { check (false, "case " + juce::String (n) + ": run session10_released first"); continue; }
        const juce::String what = juce::String::formatted ("case %02d (%.1f kHz, block %d, %s, %s%s)", n, c.sr / 1000.0, c.block, c.channels == 1 ? "mono" : "stereo", n == 0 ? "defaults" : c.program > 0 ? "SOURCE program" : "random settings",
                                                           c.moves.empty() ? "" : ", automation");
        auto difference = [&] (const Audio& out)
        {
            const float* ref = static_cast<const float*> (sound.getData()); double worst = 0.0; size_t k = 0, other = 0;
            if (sound.getSize() != out.size() * out[0].size() * sizeof (float)) return std::pair<size_t, double> { (size_t) 1, 1.0e9 };
            for (auto& ch : out) for (float v : ch) { if (std::memcmp (&v, ref + k, sizeof v) != 0) { ++other; worst = std::max (worst, (double) std::abs (v - ref[k])); } ++k; }
            return std::pair<size_t, double> { other, worst };
        };
        auto say = [] (std::pair<size_t, double> d) { return d.first == 0 ? juce::String ("bit for bit") : juce::String ((juce::int64) d.first) + " samples differ, by at most " + juce::String (20.0 * std::log10 (d.second + 1.0e-30), 1) + " dBFS"; };
       #if JUCE_MAC
        if (component.isNotEmpty())
        {
            if (c.channels == 1) continue;   // the AU is opened as stereo
            juce::String err; auto p = fm.createPluginInstance (*found[0], c.sr, c.block, err); if (p == nullptr) { check (false, what + ": " + err); continue; }
            p->setPlayConfigDetails (2, 2, c.sr, c.block);
            auto load = [&]
            {   // the AU keeps the plug-in's own state inside its property list
                juce::MemoryBlock now; p->getStateInformation (now);
                auto d = CFDataCreate (nullptr, static_cast<const UInt8*> (now.getData()), (CFIndex) now.getSize());
                auto list = (CFMutableDictionaryRef) CFPropertyListCreateWithData (nullptr, d, kCFPropertyListMutableContainers, nullptr, nullptr);
                auto ours = CFDataCreate (nullptr, static_cast<const UInt8*> (state.getData()), (CFIndex) state.getSize());
                CFDictionarySetValue (list, CFSTR ("jucePluginState"), ours);
                auto packed = CFPropertyListCreateData (nullptr, list, kCFPropertyListBinaryFormat_v1_0, 0, nullptr);
                p->setStateInformation (CFDataGetBytePtr (packed), (int) CFDataGetLength (packed));
                for (auto* o : { (CFTypeRef) d, (CFTypeRef) list, (CFTypeRef) ours, (CFTypeRef) packed }) CFRelease (o);
            };
            if (! c.stateFirst) p->prepareToPlay (c.sr, c.block);
            load();
            if (c.stateFirst) p->prepareToPlay (c.sr, c.block);
            if (! c.moves.empty()) { p->releaseResources(); continue; }   // automation goes through the AU's own ramps: only the cases without it are compared
            const auto d = difference (play (*p, c, in, [] (const Move&) {}));
            check (d.first == 0, what + ": installed 1.0.0 AU = reference, " + say (d));
            p->releaseResources();
            continue;
        }
       #endif
        SedaAudioProcessor still; still.setStateInformation (state.getData(), (int) state.getSize());
        const auto* ref = static_cast<const float*> (raw.getData()); int off = 0, k = 0; juce::StringArray which;
        for (auto& id : ids()) if (const float v = still.apvts.getRawParameterValue (id)->load(); std::memcmp (&v, ref + k++, sizeof v) != 0) { ++off; which.add (id); }
        double tail = 0.0; std::memcpy (&tail, ref + ids().size(), sizeof tail);
        const bool old = still.apvts.getRawParameterValue ("circuit")->load() == 0.0f;
        check (old && off == 0 && still.getLatencySamples() == 0 && (still.getTailLengthSeconds() == tail || (std::isinf (tail) && std::isinf (still.getTailLengthSeconds()))),
               what + ": opens on CIRCUIT " + (old ? "1.0" : "2.0") + ", " + juce::String (23 - off) + " of 23 values as saved" + (off ? " (" + which.joinIntoString (", ") + ")" : ""));
        SedaAudioProcessor now; const auto d = difference (open (now, c, state, in));
        check (d.first == 0, what + ": sounds as in 1.0.0, " + say (d));
        if (n % 4 == 0)
        {   // saved again by this version, closed and opened: still the same sound
            juce::MemoryBlock again; still.getStateInformation (again);
            SedaAudioProcessor third; const auto e = difference (open (third, c, again, in));
            check (e.first == 0, what + ": saved again and opened again, " + say (e));
        }
    }
    std::printf ("session10_now: %d passed, %d failed\n", pass, fail);
    return fail == 0 && pass > 0 ? 0 : 1;
#endif
}
