// SENSEI plug-in core (P1b): pattern recipe -> engine pattern -> sample-accurate event list, the kit, and a lock-free hand-off.
#pragma once
#include <JuceHeader.h>
#include <array>
#include <atomic>
#include <memory>
#include <mutex>
#include <string>
#include <vector>
#include "sensei/sensei.h"
#include "sensei/sound.h"

namespace sensei_plugin
{
struct Knobs
{
    double density = 0.5, complexity = 0.5, swing = 0.5, humanize = 0.5, fill = 0.5, energy = 0.75;
};

/** Everything that decides the pattern. Same recipe + same engine = same pattern (state stores only this). */
struct DnaInfo   // what the panel needs to know about the style the engine is playing (the blend of the two neighbours)
{
    double swing = 50, tempoMin = 80, tempoMax = 140, tempoDef = 100;
    bool designed = false;   // the style has no source loops: its step maps were written by hand
};

/** Swing knob % (50..75) <-> engine 0..1: the style's own swing is engine 0.5 (JS swingToEngine in proto2/app.js). */
double swingPctToEngine (double pct, double dnaSwing);
double swingEngineToPct (double engine, double dnaSwing);
/** GENERATE / PATTERN tempo: integer BPM in the style's range, triangular around the median, drawn from the seed (JS bpmRoll). -1 = the style has one tempo. */
int bpmRoll (double tempoMin, double tempoMax, double tempoDef, uint32_t seed);

struct Recipe
{
    int genre = 0;
    double stylePos01 = 0.0;   // 0..1 along the genre's styles
    int bars = 4;
    uint32_t seed = 1;
    Knobs live;                // current knob values
    Knobs baseKnobs;           // knobs of the first generate when a mutate chain exists
    double hostBpm = 0;        // > 0: tempo fit against the host
    double bpm = 0;            // used when there is no host
    /** One step of the chain after the first roll: a MUTATE ('m') or an EVOLVE step ('e', D37: the engine's evolve() on the pattern so far; `bar` = bars played, `lockMask` = the rows it left alone). */
    struct Step { uint32_t seed = 0; double amount = 0.2; Knobs k; char kind = 'm'; int bar = 0; unsigned lockMask = 0; };
    std::vector<Step> steps;   // MUTATE / EVOLVE chain
    std::string typeName;      // TYPE ("" = ANY): nudges the feel a little (SPEC 13)
    unsigned lockMask = 0;     // pattern locks, one bit per panel row
    std::shared_ptr<const sensei::Pattern> held;   // the pattern the locked rows copy their hits from (hand edits live here)
};

/** The engine's pattern for a recipe; `info` (optional) gets the style facts of the DNA used. */
sensei::Pattern buildPattern (const Recipe&, DnaInfo* info = nullptr);
/** One EVOLVE step (proto2 evolveStep + holdLocked): the engine's evolve() on `prev`; the rows in `step.lockMask` keep exactly the hits they had. Deterministic. */
sensei::Pattern applyEvolve (const sensei::Pattern& prev, const Recipe::Step& step, const sensei::Dna& dna);
sensei::Dna dnaFor (int genre, double stylePos01);   // the blend the style fader position stands for

struct Ev { double pos; bool on; int note; int vel; int voice; };   // pos in quarter notes inside the loop

struct Compiled
{
    std::vector<Ev> evs;       // sorted by pos, note-offs before note-ons at the same position
    double loopQuarters = 16.0;
    int bars = 0;
    std::string label;         // "TRAP - DOUBLE"
    std::string styleName;
    DnaInfo dna;
    sensei::Pattern pattern;
    uint64_t serial = 0;       // set by PatternBus
    uint64_t baseSerial = 0;   // an EVOLVE candidate: the serial of the pattern it was made from
    bool hasEvoStep = false;
    Recipe::Step evoStep;      // the chain step that turns the base into this pattern
};
std::unique_ptr<Compiled> compile (const sensei::Pattern&, const sensei::NoteMap&, const std::string& label, const DnaInfo& dna = {});

/** Sample offset of an event `ppqDelta` quarters after the block start: the first sample at or after it. */
inline int eventSample (double ppqDelta, double samplesPerQuarter) { return (int) std::ceil (ppqDelta * samplesPerQuarter - 1e-6); }

/** One decoded sound file (mono float). Shared between the cache and every kit that uses it. */
struct SoundData { std::vector<float> data; double sampleRate = 44100.0; };
/** The kit the audio thread plays: one sound per voice with the level table's gain (linear). */
struct Kit
{
    std::array<std::shared_ptr<const SoundData>, sensei::kNumVoices> s;
    std::array<float, sensei::kNumVoices> gain {};
    std::array<int, sensei::kNumVoices> id {};   // bank sound id per voice, -1 = none
};

/** Where the sound bank lives: the plug-in bundle's Contents/Resources/Bank (sensei_bank.txt + sounds/...), or the source tree for the console check. */
struct BankFiles
{
    juce::File bankFile, soundRoot;
    bool ok() const { return bankFile.existsAsFile() && soundRoot.isDirectory(); }
};
BankFiles findBank();
/** Loaded once per process and shared by every instance (read only after loading; the selection runs on the message thread). */
std::shared_ptr<const sensei::sound::Bank> sharedBank();
/** Decoded sounds, shared by all instances; entries no kit uses any more are dropped when the cache is large. */
std::shared_ptr<const SoundData> loadSound (const sensei::sound::Bank&, int soundId);
std::unique_ptr<Kit> buildKit (const sensei::sound::Bank&, const std::array<int, sensei::kNumVoices>& ids);
/** velocity -> gain, same curve as the prototype (VEL_CURVE): (v / 127) ^ 1.6 */
float velocityGain (int vel);

/** One writer (message thread), one reader (audio thread). The reader never frees; retired objects live 15 s. */
template <typename T>
class Handoff
{
public:
    ~Handoff() { for (auto& r : retired) delete r.p; delete cur.load(); }
    T* get() const noexcept { return cur.load (std::memory_order_acquire); }
    void publish (std::unique_ptr<T> n)
    {
        T* old = cur.exchange (n.release(), std::memory_order_acq_rel);
        const auto now = juce::Time::getMillisecondCounter();
        if (old != nullptr) retired.push_back ({ old, now });
        while (! retired.empty() && now - retired.front().t > 15000) { delete retired.front().p; retired.erase (retired.begin()); }
    }
private:
    struct R { T* p; juce::uint32 t; };
    std::atomic<T*> cur { nullptr };
    std::vector<R> retired;
};

/** The pattern the panel shows and the audio thread plays, plus the EVOLVE hand-off (D37).
    Message thread: publish() a new pattern, prepare() the next EVOLVE candidate, adopt() what the audio thread swapped in.
    Audio thread: get() / takeCandidate(); no allocation, no lock. Objects are never freed while the audio thread may still hold them (15 s). */
class PatternBus
{
public:
    ~PatternBus() { for (auto& e : all) delete e.p; }
    const Compiled* get() const noexcept { return cur.load (std::memory_order_acquire); }
    const Compiled* candidate() const noexcept { return next.load (std::memory_order_acquire); }
    void publish (std::unique_ptr<Compiled> c)
    {
        adopt();
        c->serial = ++counter;
        Compiled* raw = c.release();
        all.push_back ({ raw, 0 });
        markGone (cur.exchange (raw, std::memory_order_acq_rel));
        markGone (next.exchange (nullptr, std::memory_order_acq_rel));
        sweep();
    }
    void prepare (std::unique_ptr<Compiled> c)
    {
        c->serial = ++counter;
        Compiled* raw = c.release();
        all.push_back ({ raw, 0 });
        markGone (next.exchange (raw, std::memory_order_acq_rel));
        sweep();
    }
    /** true when the audio thread has swapped a candidate in and it is now the current pattern. */
    bool adopt()
    {
        Compiled* t = taken.exchange (nullptr, std::memory_order_acq_rel);
        if (t == nullptr) return false;
        Compiled* c = cur.load();
        if (c != nullptr && t->baseSerial == c->serial) { markGone (c); cur.store (t, std::memory_order_release); return true; }
        markGone (t);
        return false;
    }
    /** Audio thread: the prepared candidate when it was made from the pattern now playing (then it is handed to the message thread). */
    const Compiled* takeCandidate (const Compiled* playing) noexcept
    {
        Compiled* nx = next.load (std::memory_order_acquire);
        if (nx == nullptr || playing == nullptr || nx->baseSerial != playing->serial) return nullptr;
        if (! next.compare_exchange_strong (nx, nullptr, std::memory_order_acq_rel)) return nullptr;
        taken.store (nx, std::memory_order_release);
        return nx;
    }
private:
    struct E { Compiled* p; juce::uint32 gone; };
    void markGone (Compiled* p) { if (p == nullptr) return; for (auto& e : all) if (e.p == p && e.gone == 0) e.gone = juce::jmax<juce::uint32> (1u, juce::Time::getMillisecondCounter()); }
    void sweep()
    {
        const auto now = juce::Time::getMillisecondCounter();
        for (size_t i = 0; i < all.size();)
        {
            auto& e = all[i];
            if (e.gone != 0 && now - e.gone > 15000 && e.p != cur.load() && e.p != next.load() && e.p != taken.load()) { delete e.p; all.erase (all.begin() + (long) i); }
            else ++i;
        }
    }
    std::atomic<Compiled*> cur { nullptr }, next { nullptr }, taken { nullptr };
    std::vector<E> all;
    uint64_t counter = 0;
};

extern const char* const kTypeNames[13];   // the 13 sound types; the type parameter is ANY followed by these
}
