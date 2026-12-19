#pragma once
#include <JuceHeader.h>
#include <array>
#include <atomic>
#include <map>
#include <mutex>
#include "Export.h"
#include "SenseiCore.h"
#include "SvlConnect.h"

class SenseiProcessor : public juce::AudioProcessor, private juce::Timer
{
public:
    SenseiProcessor();
    ~SenseiProcessor() override;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout&) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using juce::AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return true; }
    bool isMidiEffect() const override { return JucePlugin_IsMidiEffect != 0; }
    double getTailLengthSeconds() const override { return 0.0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return "Default"; }
    void changeProgramName (int, const juce::String&) override {}
    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    // ---- pattern control (message thread) ----
    void generateNew();          // GENERATE: a new random seed, the mutate chain is dropped
    void mutateNow();            // MUTATE: the current pattern mutated by the MUTATE amount
    bool rebuildIfNeeded();      // the timer calls this; the offline check calls it directly. true = a new pattern went out
    const sensei_plugin::Compiled* getCompiled() const noexcept { return bus.get(); }
    void housekeeping();         // the 30 Hz timer: rebuildIfNeeded + the EVOLVE service (adopt a swapped pattern, prepare the next one); the offline check calls it directly
    sensei::NoteMap currentNoteMap() const;

    // ---- sounds (message thread). The selection is the C++ port of the prototype's sound system (engine/cpp/sound): same style, TYPE, source, seed, locks
    //      and pick history give the same kit and the same files as the JS. ----
    struct SoundInfo
    {
        bool ready = false;                       // the bank was found and loaded
        int src = 0;                              // 0 = MIX, else a kit (index into the bank's sources)
        std::string srcName;                      // "MIX" or "PACK > KIT"
        bool srcLock = false;
        int type = -1;                            // -1 = ANY
        std::array<int, sensei::kNumVoices> kit {};                   // sound id per voice, -1 none
        std::array<std::string, sensei::kNumVoices> file, name, pack; // file path (as in the bank), sound name, pack
        std::array<bool, sensei::kNumVoices> borrowed {}, any {};
        std::array<bool, sensei::sound::kRows> rowLock {};
        uint32_t sseed = 0;
    };
    SoundInfo soundInfo() const;
    std::shared_ptr<const sensei::sound::Bank> getBank() const { return bank; }
    void soundsNow();                             // SOUNDS: re-roll the sounds (the kit too unless the source is locked), the pattern stays
    void soundsSeeded (uint32_t seed);            // the same with an explicit sound seed (tests)
    void generateSeeded (int seed);               // GENERATE with an explicit pattern seed (1..999999); the sounds roll from the same seed
    void pickSource (int srcIndex);               // 0 = MIX or a kit; locks the source and rolls its sounds with a new seed
    void pickSourceSeeded (int srcIndex, uint32_t seed);
    void setSourceLock (bool);
    void setSoundLock (int row, bool);
    void stepSound (int voice, int dir);          // next / previous sound of the source's pool for one voice
    int rowVoice (int row) const;                 // the voice a multi-voice row shows: the one with most hits in the pattern
    std::string soundStateText() const;           // every field of the sound state as one line (tests, golden replay)
    void testResetSounds();                       // tests only: a fresh sound state (no kit, no history) for the current style
    void testSetType (int bankType);              // tests only: the TYPE key without a parameter change (-1 = ANY); rolls even when unchanged

    // ---- the panel's keys (P1c-2; message thread). Behaviour is the prototype's (proto2/app.js), the pattern comes from the C++ engine ----
    struct SoundLabel { std::string text, from, help; bool borrowed = false, any = false; };
    SoundLabel soundLabel (int row) const;         // what a row shows under its name: the sound's own name or "k / N", "from <PACK>" when borrowed
    int rowSel (int row) const;                    // index into the row's voices the sound line shows (a multi-voice row: the voice with most hits unless clicked)
    void cycleRowSel (int row);
    void patternNew();                             // PATTERN: a new seed, tempo roll, AUTO knobs; the sounds stay
    void patternSeeded (int seed);                 // the same with an explicit seed (tests)
    bool rowLocked (int row) const;                // pattern lock of a row
    void setRowLock (int row, bool on);            // on: the row keeps the hits on screen through GENERATE / PATTERN / MUTATE / knob changes
    bool muted (int row) const { return (muteMask.load() >> row) & 1u; }
    bool soloed (int row) const { return (soloMask.load() >> row) & 1u; }
    void setMute (int row, bool on);
    void setSolo (int row, bool on);
    void soloOnly (int row);                       // double-click on S
    bool audibleRow (int row) const;               // not muted and, if any row is soloed, soloed: audio and MIDI out use this one test
    bool audibleVoice (int voice) const { return audibleRow (rowOfVoice[(size_t) voice]); }
    enum class Edit { Add, Remove, Velocity, Ghost };
    bool editHit (int row, int stepIndex, Edit op, int velocity = 100);   // lamp editing (D28): the row's pattern lock goes on and the hits stay through GENERATE
    void audition (int voice, int velocity);       // one hit of the rolled sound, no MIDI
    void commitStyle (int genre, double pos);      // the STYLE fader / GENRE selector let go: genre + position (0..n-1) -> parameters, tempo to the style's median unless locked, swing to the style's own
    int genreIndex() const;
    double stylePos() const;                       // 0..n-1 inside the genre
    sensei_plugin::DnaInfo dnaInfo() const;                       // facts of the style the pattern was written in
    sensei::Dna currentDna() const;
    bool hostMode() const { return hostBpmSeen.load() > 0.0; }
    int bpmShown() const;                          // the host tempo or the tempo parameter, as the VFD shows it
    void setBpmByHand (int bpm);                   // drag / wheel on the BPM cell: sets the tempo and turns the BPM lock on
    void resetBpm();                               // double-click: the style's median, lock off
    bool bpmLocked() const { return apvts.getRawParameterValue ("bpmlock")->load() > 0.5f; }
    void setBpmLock (bool);
    bool autoOn() const { return apvts.getRawParameterValue ("auto")->load() > 0.5f; }
    void holdRebuild (bool on) { holdCount += on ? 1 : -1; if (holdCount < 0) holdCount = 0; }   // a knob is held: the pattern is written again on release
    uint32_t shownSeed() const;                    // the seed of the pattern on screen (a mutation has its own)
    double playQuarterNow() const { return playQuarter.load(); }   // position inside the loop in quarter notes, < 0 when stopped
    std::string kitNameText() const;

    // ---- HISTORY (D29): the last 32 rolls (pattern recipe + sounds + style + tempo + knobs); Cmd-Z / Shift-Cmd-Z. The current entry follows later changes (knobs, edits, kit steps) ----
    int historySize() const;
    int historyIndex() const;                      // 0-based, -1 = empty
    bool historyCan (int dir) const;
    bool historyGo (int dir);                      // dir -1 back, +1 forward; restores exactly (in HOST mode the pattern is written again for the host tempo)
    void historyPush();                            // one entry for the state on screen (called by every roll)
    static constexpr int kHistoryMax = 32;

    // ---- EVOLVE (D37): a state key (parameter "evolve"); while playing, at every 4th bar line the pattern evolves by the MUTATE amount (locked rows and the kit stay) ----
    bool evolveOn() const { return apvts.getRawParameterValue ("evolve")->load() > 0.5f; }
    void setEvolve (bool on);
    int evolveSteps() const;                       // EVOLVE steps in the chain of the pattern on screen
    int evolveBarsCounted() const { return evoCountA.load(); }

    // ---- CUSTOM note map (D39): one note per voice, saved with the session; the map of the CUSTOM key (parameter "notemap" = 3) ----
    int customNote (int voice) const { return customNoteA[(size_t) voice].load(); }
    void setCustomNote (int voice, int note);
    bool noteMapIsCustom() const { return (int) std::lround (apvts.getRawParameterValue ("notemap")->load()) == 3; }

    // ---- export (D27 / D38): MIDI clip, AUDIO, STEMS. Muted rows are left out; with a solo only the soloed rows go in ----
    std::vector<uint8_t> midiBytes() const;        // the engine's MIDI writer on the pattern on screen, the chosen note map, audible rows only
    juce::String midiFileName() const;
    juce::File writeMidiTempFile();                // the clip as a file in the export folder (for a drag); empty File on failure
    struct ExportStatus
    {
        enum class State { NoRow, Idle, Rendering, Ready } state = State::Idle;
        float progress = 0;
        juce::File wav, zip;
        juce::String base;
        double gainDb = 0, peakDb = -200;
        int rows = 0;
        long samples = 0;
    };
    ExportStatus exportStatus() const;
    void requestExport();                          // AUDIO / STEMS: start rendering the files of what is on screen (a background thread), unless they are ready or rendering
    void wantExport (bool on) { exWant.store (on); }
    juce::String exportBaseName() const;
    juce::File exportFolder() const { return exDir; }
    bool exportBusy() const { return exBusy.load(); }

    // lamp animation (D-lamps, proto2 install()): the panel reads these to flicker and land the lamps
    std::atomic<unsigned> rollCount { 0 };
    std::atomic<int> rollKind { 0 };               // 1 = a whole new pattern (GENERATE / PATTERN), 2 = a change of some hits (MUTATE / EVOLVE / HISTORY)

    juce::AudioProcessorValueTreeState apvts;
    std::atomic<double> playQuarter { -1.0 };
    std::atomic<bool> internalPlaying { false };   // PLAY of the standalone (no host transport)
    std::atomic<double> hostBpmSeen { 0.0 };        // 0 = no host transport
    std::atomic<int> activeVoices { 0 };

    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
    static constexpr int kMaxTrig = 1024;

private:
    void timerCallback() override
    {
        // The AU wrapper attaches its listener after construction, so the "program 0" notice is sent on the first tick
        // (sent from the constructor or prepareToPlay it was lost, and the MIDI AU reported program -1 to hosts).
        if (! programAnnounced) { programAnnounced = true; updateHostDisplay (juce::AudioProcessorListener::ChangeDetails().withProgramChanged (true)); }
        housekeeping();
    }
    bool programAnnounced = false;
    sensei_plugin::Recipe readRecipe() const;
    std::vector<double> signature (const sensei_plugin::Recipe&, int& structHash) const;
    void flushActive (juce::MidiBuffer& out, int offset);
    void trigger (int voice, int vel, int offset);

    juce::SharedResourcePointer<svl::connect::Connect> connect;   // crash reports and the update notice (CONNECT.md)
    mutable std::mutex mx;
    sensei_plugin::PatternBus bus;
    sensei_plugin::Handoff<sensei_plugin::Kit> kit;
    std::shared_ptr<const sensei::sound::Bank> bank;          // the sound bank (null when not found)
    sensei::sound::State snd;                                 // the sound selection (guarded by mx)
    bool soundInit = false;                                   // false until the first roll or a restore
    void syncSounds();                                        // style / TYPE parameter changes -> sound selection (mx held)
    void publishKit();                                        // build the kit of `snd` and hand it to the audio thread (mx held)
    int currentStyleIndex() const;
    static constexpr int kHistParams = 13;
    std::vector<sensei_plugin::Recipe::Step> chain;
    // panel state
    std::atomic<unsigned> muteMask { 0 }, soloMask { 0 };
    unsigned lockMask = 0;                                    // pattern locks (mx)
    std::shared_ptr<const sensei::Pattern> held;              // the pattern the locked rows copy from (mx)
    std::array<int, sensei::sound::kRows> selOverride {};     // clicked voice of a multi-voice row, -1 = the one with most hits
    std::array<int, sensei::kNumVoices> rowOfVoice {};
    std::array<std::atomic<float>*, sensei::sound::kRows> lvlParam {};
    int holdCount = 0;
    // history
    struct HistEntry
    {
        std::array<float, 13> pv {};                              // parameter values (kHistParams)
        std::vector<sensei_plugin::Recipe::Step> chain;
        sensei_plugin::Knobs base;
        unsigned lockMask = 0;
        std::shared_ptr<const sensei::Pattern> held;
        sensei::sound::State snd;
        bool hasSnd = false;
        bool hostSeen = false;
    };
    std::vector<HistEntry> hist;
    int histI = -1;
    HistEntry snapshotNow() const;                            // mx held
    void restoreHist (const HistEntry&);                      // message thread, mx not held
    // evolve
    std::atomic<int> evoCountA { 0 };                         // bar lines counted since play started / EVOLVE went on (audio thread writes)
    std::atomic<bool> audioPlaying { false };
    std::atomic<bool> evoEdge { false };
    double candAmount = -1; unsigned candLocks = 0xffffffffu; // what the prepared candidate was made with (mx)
    void serviceEvolve();
    void prepareCandidate();                                  // mx held
    std::vector<double> lastCore;
    int lastMapHash = 0;
    // custom note map
    std::array<std::atomic<int>, sensei::kNumVoices> customNoteA;
    int noteMapHash() const;
    // export
    juce::File exDir;
    mutable std::mutex exMx;
    struct ExReady { juce::String key; juce::File wav, zip; double gainDb = 0, peakDb = -200; int rows = 0; long samples = 0; juce::String base; } exReady;
    std::atomic<float> exProgress { 0.0f };
    std::atomic<bool> exBusy { false }, exWant { false }, exCancel { false };
    std::unique_ptr<juce::Thread> exThread;
    int exCounter = 0;
    juce::String exportKey() const;                           // cheap identity of what an export would render now
    sensei_export::Job makeJob() const;
    std::vector<sensei_export::RowDef> audibleRowDefs() const;
    void startExport();
    void runExport (const sensei_export::Job&, int dirNo);   // on the export thread
    void writeSnd (const sensei::sound::State&, juce::XmlElement&) const;
    bool readSnd (const juce::XmlElement&, int styleIdx, int typeIdx, sensei::sound::State&) const;
    int styleIndexFor (int genre, double style01) const;
    void adoptLocked();                                       // mx held: take a pattern the audio thread swapped in (EVOLVE) into the chain and the history
    void historyPushLocked();
    void historyTouchLocked() { if (histI >= 0 && histI < (int) hist.size()) hist[(size_t) histI] = snapshotNow(); }   // the entry on show takes what was changed since (knobs, edits, stepped sounds)
    void historyTouch() { std::lock_guard<std::mutex> l (mx); adoptLocked(); historyTouchLocked(); }
    std::atomic<float>* evolveParam = nullptr;
    mutable std::map<std::string, std::vector<int>> variants;   // sound ids sharing a pack and voice (the "k / N" line)
    struct Aud { std::atomic<int> voice { -1 }, vel { 0 }; };
    std::array<Aud, 16> audQ;
    std::atomic<unsigned> audW { 0 };
    unsigned audR = 0;
    void rollBpm (uint32_t seed);
    void autoKnobs();
    void setParam (const char* id, double real);
    sensei_plugin::Knobs chainBase;
    std::vector<double> lastSig;
    std::vector<double> lastStruct;
    double hostBpmUsed = 0;
    bool forceRebuild = true;

    // audio thread
    const sensei_plugin::Compiled* audioC = nullptr;          // what the audio thread plays: the bus's pattern, or the candidate it swapped in at a bar line
    const sensei_plugin::Compiled* lastBusPtr = nullptr;
    long lastBarIdx = -1;
    bool evoWasOn = false;
    int evoCount = 0;
    double sr = 44100.0;
    bool wasPlaying = false;
    double expectedPpq = 0, internalPpq = 0;
    bool wasInternalPlaying = false;
    std::array<uint8_t, 128> active {};
    juce::MidiBuffer scratch;
    struct Trig { int off, voice, vel; };
    std::array<Trig, kMaxTrig> trigs {};
    int numTrigs = 0;
    struct Vox { const sensei_plugin::SoundData* s = nullptr; double pos = 0, step = 0; float gain = 0; bool on = false; };
    std::array<Vox, sensei::kNumVoices> vox {};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SenseiProcessor)
};
