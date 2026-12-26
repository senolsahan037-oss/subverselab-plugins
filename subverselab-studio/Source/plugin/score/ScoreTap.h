// SCORE's LIVE source: what the synth plays from the player's hands (keys, MIDI, MPE, the panel's rows, and the arp or the sequence
// those keys drive), with the exact pitch each voice settles on. The audio thread looks at the engine's voices once per block (which
// ones are held, and which have started since) and pushes note starts / ends into a lock-free FIFO (no allocation, no lock); the message thread drains it into a LiveRecorder.
//
// Owner 20 Dec 2026: "score panelinin çalınan herşeyi üst üste kaydettiğini görüyorum her tıklamayı her oynatmayı". So a note is
// written only while SCORE's REC is on, and a pattern that runs by itself (PLAY) is a playback, never written: SCORE's SEQ page
// shows it. Decided per voice, when it starts. (First built for FARABI, 13 Dec 2026.)
//
// Pitch: a voice's pitch includes the reference offset (tuning.reference); the tap stores it relative to the tuning (A4 = 440 Hz
// units), the unit the score spells in. The reference travels separately (Feed::referenceHz) to the MIDI clip and the MusicXML.
// A note is written once its pitch has settled (a legato glide or a slide moves it for a few blocks) or when it ends.
#pragma once
#include <JuceHeader.h>
#include "SvlEngine.h"
#include "ScoreFeed.h"
#include <array>
#include <atomic>
#include <cmath>

namespace svlscore::feed
{
class ScoreTap
{
public:
    struct Event { bool on = true; double beat = 0; float pitch = 0; int vel = 100; };

    // ---- audio thread
    void prepare (double sampleRate) noexcept { sr = sampleRate > 0 ? sampleRate : 48000.0; }
    /** after a block. hostBeat >= 0: the host's beat at the block start (it plays), else the tap's own clock runs. armed: REC is on.
        ownRun: the sequence plays by itself (PLAY), not from the player's keys */
    void afterBlock (const svl::Engine& engine, int numSamples, double hostBeat, double bpm, float refSemis, bool armed, bool ownRun) noexcept
    {
        const double beat = hostBeat >= 0 ? hostBeat : ownBeat;
        const double next = (double) numSamples / sr * (bpm > 0 ? bpm : 120.0) / 60.0;
        for (int v = 0; v < svl::kVoicePool && v < (int) voices.size(); ++v)
        {
            const auto vi = engine.voiceInfo (v);
            auto& t = voices[(size_t) v];
            const bool sounding = vi.active && vi.gate && ! vi.fading;
            const bool begun = vi.start > t.start;               // it has started since the last look (the count never goes back)
            const bool fresh = sounding && (! t.open || begun || vi.id != t.id);
            if (t.open && (fresh || ! sounding))
            {
                if (t.keep && ! t.written) push ({ true, t.onBeat, t.pitch, t.vel });
                if (t.keep) push ({ false, beat, t.pitch, 0 });
                t.open = false;
            }
            const float rel = vi.pitch - refSemis;
            const bool mine = armed && ! (ownRun && vi.id >= svl::kGenIdBase);
            if (begun && ! sounding && vi.active && ! vi.fading && mine)
            {   // down and up inside this block, it only rings out now: a quick tap in a large buffer (22 Dec: it was heard and not written)
                push ({ true, beat, rel, velocity127 (vi.vel) });
                push ({ false, beat + next, rel, 0 });
            }
            t.start = vi.start;
            if (fresh)
            {
                t = Voice();
                t.open = true; t.start = vi.start; t.id = vi.id; t.onBeat = beat; t.pitch = rel; t.vel = velocity127 (vi.vel);
                t.keep = mine;
                continue;
            }
            if (t.open)
            {
                if (! t.written && std::abs (rel - t.pitch) < 0.002f) { if (t.keep) push ({ true, t.onBeat, rel, t.vel }); t.pitch = rel; t.written = true; }
                if (! t.written) t.pitch = rel;
            }
        }
        ownBeat += next;
        lastBeat.store (beat + next, std::memory_order_relaxed);
    }

    // ---- message thread
    /** moves what the audio thread found into the recorder; true when something arrived */
    bool drain (LiveRecorder& rec)
    {
        bool any = false;
        const auto scope = fifo.read (fifo.getNumReady());
        auto take = [&] (int start, int size)
        {
            for (int i = start; i < start + size; ++i)
            {
                const auto& e = events[(size_t) i];
                if (e.on) rec.noteOn (e.beat, e.pitch, e.vel); else rec.noteOff (e.beat, e.pitch);
                any = true;
            }
        };
        take (scope.startIndex1, scope.blockSize1);
        take (scope.startIndex2, scope.blockSize2);
        return any;
    }
    /** the engine's 0..1 velocity as MIDI 1..127 (a note on with velocity 0 would be a note off) */
    static int velocity127 (float v) noexcept { return juce::jlimit (1, 127, (int) std::lround (v * 127.0f)); }
    double nowBeat() const noexcept { return lastBeat.load (std::memory_order_relaxed); }
    int dropped() const noexcept { return lost.load (std::memory_order_relaxed); }

private:
    struct Voice { bool open = false, written = false, keep = false; uint64_t start = 0; int id = -1; double onBeat = 0; float pitch = 0; int vel = 100; };
    void push (const Event& e) noexcept
    {
        if (fifo.getFreeSpace() < 1) { lost.fetch_add (1, std::memory_order_relaxed); return; }
        const auto scope = fifo.write (1);
        if (scope.blockSize1 > 0) events[(size_t) scope.startIndex1] = e;
        else if (scope.blockSize2 > 0) events[(size_t) scope.startIndex2] = e;
    }
    static constexpr int kCap = 1024;
    juce::AbstractFifo fifo { kCap };
    std::array<Event, kCap> events {};
    std::array<Voice, 64> voices {};
    double sr = 48000.0, ownBeat = 0;
    std::atomic<double> lastBeat { 0 };
    std::atomic<int> lost { 0 };
};
} // namespace svlscore::feed
