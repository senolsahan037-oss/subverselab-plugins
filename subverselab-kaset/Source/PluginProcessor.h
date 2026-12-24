#pragma once

#include <JuceHeader.h>
#include "SvlUndo.h"
#include "SvlConnect.h"
#if SVL_LICENSING
#include "LicenseConfig.h"
#endif
#include "KasetEngine.h"
#include "KasetDeck.h"

class KasetProcessor : public juce::AudioProcessor,
                       private juce::AudioProcessorValueTreeState::Listener,
                       private juce::AsyncUpdater
{
public:
    KasetProcessor();
    ~KasetProcessor() override;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout&) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.05; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
    static const juce::StringArray generationNames, tapeNames;

    kaset::Controls controls() const;

    /** Which tape this instance runs: the 2.0 one, or the one of 1.1.0 when the session was saved with it (its sound must not change under a finished mix). */
    std::atomic<bool> strongTape { true };

    juce::AudioProcessorValueTreeState apvts;
    svl::ParamUndo undo { *this };   // Cmd+Z / Cmd+Shift+Z: editor edits only, never host automation (SvlUndo.h)
    juce::SharedResourcePointer<svl::connect::Connect> connect;   // crash reports and the update notice (SvlConnect.h, CONNECT.md)
#if SVL_LICENSING
    svl::License license { kasetLicenseConfig() };   // no licence: audio passes through untouched
#endif

    // The one set of keys under the four cassettes (owner, 24 Dec 2026). They move the tape, and with it every cassette that plays; how many
    // play follows COPIES (cassettesPlaying). STOP, TANGLE, FLIP, HALF and CRINKLE are parameters (momentary, so a host can play them);
    // the rest are plain presses. Message thread.
    enum class DeckKey { rew, play, ffwd, stop, tangle, flip, half, crinkle };
    /** The held keys, each a momentary parameter; null for the plain presses. */
    static const char* heldKeyId (DeckKey);
    void pressDeckKey (DeckKey);
    void releaseDeckKey (DeckKey);    // only the held keys act on it
    /** "master da hepsi çalsın 1 dubda biri 2 dubda 2 3 dubda 3": MASTER runs all four, a dub as many as it has copies. */
    static int cassettesPlaying (int generation) { return generation == 0 ? 4 : juce::jlimit (1, 4, generation); }
    std::atomic<int> uiWind { 0 };          // the tape is winding: -1 REW, +1 F.FWD
    std::atomic<float> uiReelSpeed { 1.0f };   // 1 = playing, signed

    // Read by the editor.
    std::atomic<float> uiLevel[2] { { 0.0f }, { 0.0f } };   // output RMS, linear
    std::atomic<float> uiAutoGainDb { 0.0f };
    std::atomic<bool> uiRunning { false };                  // signal is passing: the reels turn
    std::atomic<double> uiTapeSeconds { 0.0 };              // how far the tape has run: the reels turn by it

private:
    // TRACK: the latency follows the switch (set from the message thread: directly when we are on it, else through an async update).
    void parameterChanged (const juce::String& id, float newValue) override;
    void handleAsyncUpdate() override;
    std::atomic<int> pendingLatency { 0 };

    kaset::KasetEngine engine;
    kaset::Deck deck;
    bool keyGesture[8] {};              // a held key held on the panel, by DeckKey
    std::atomic<int> deckPress { 0 };   // the last key pressed, for the audio thread: 1 F.FWD, 2 REW, 3 PLAY
    // Switching modes, sample-exact so the result does not depend on the host's block size: 10 ms fade out, the engine switches at the end of
    // the fade (inside the block if need be), the dry tap moves to the new latency, silence while the new path fills once, 10 ms fade in.
    // switchPhase 0 = steady (the output is not touched), 1 = fading out, 3 = filling / fading in.
    int agWarm = 0, agWarmLen = 14400;   // auto gain: samples measured since the session began, and how many glide in
    float agStep = 0.0003f;
    int switchPhase = 0, fadeLen = 480, fadeLeft = 0, fillLeft = 0, inCount = 0, latNow = 660;
    bool trackApplied = false;      // the mode the engine is in
    bool switchFrom = false;        // the mode it was in when the fade-out began
    bool switchTarget = false;      // the mode it switches to
    bool engineSwitchPending = false;   // the fade ended on the last sample of a block: the engine switches at the start of the next one
    juce::AudioBuffer<float> wet;
    std::vector<float> dryDelay[2];
    int dw = 0;

    juce::SmoothedValue<float> inGain, outGain, mixSmooth;
    double inPower = 0.0, outPower = 0.0, powerCoef = 0.0;
    float autoGain = 1.0f, playGain = 1.0f, playStep = 0.001f;
    double sampleRate = 44100.0;
    int silentBlocks = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (KasetProcessor)
};
