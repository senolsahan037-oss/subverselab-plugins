#pragma once

#include <JuceHeader.h>
#include <atomic>
#include "JoggerEngine.h"
#include "Presets.h"
#include "SvlUndo.h"
#include "SvlConnect.h"

/*  JOGGERNOISE plug-in: the engine (Source/JoggerEngine.h) in a JUCE shell. An audio effect: dirt made from the input
    (DRIVE, TRACE, GRIT, CRUSH) whose amount the JOG gate moves on the host's beat. No input, no dirt. 3 ms latency, no tail.
    The panel reads the gate, the beat position, the dirt level and the newest dirt samples through atomics; the audio thread
    never locks or allocates. */
class JoggerProcessor : public juce::AudioProcessor
{
public:
    JoggerProcessor();
    ~JoggerProcessor() override = default;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "JOGGERNOISE"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    juce::AudioProcessorValueTreeState apvts;
    svl::ParamUndo undo { *this };
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
    static const juce::StringArray& modeNames();
    static const juce::StringArray& rateNames();

    svl::jogger::Controls readControls() const noexcept;

    // ---- factory presets (message thread; not a parameter, kept in the session's state) ----
    int preset() const noexcept { return current; }
    void loadPreset (int index);                                     // one undo step; IN stays as it is
    float presetValue (int index, const juce::String& id) const;     // plain value; what a double-click returns to
    bool matches (int index) const;                                  // every knob still where the preset put it
    void followUndo();                                               // after undo / redo: the station whose values are back, if one is

    struct Display { float gate = 1.0f; double beats = 0.0, bpm = 120.0; bool synced = false; float dirtDb = -120.0f, in = 0.0f; };
    Display display() const noexcept { return { dGate.load(), dBeats.load(), dBpm.load(), dSynced.load(), dDirtDb.load(), dIn.load() }; }
    /** The newest dirt samples (what the CRT shows), oldest first: copies n of them into 'to'. */
    static constexpr unsigned kCrt = 16384;
    void copyDirt (float* to, int n) const noexcept
    {
        const unsigned w = crtPos.load (std::memory_order_acquire);
        for (int i = 0; i < n; ++i) to[i] = crt[(w - (unsigned) n + (unsigned) i) % kCrt].load (std::memory_order_relaxed);
    }

    /** The newest input samples (what plays the picture on the tube), mono, oldest first. */
    void copyInput (float* to, int n) const noexcept
    {
        const unsigned w = crtPos.load (std::memory_order_acquire);
        for (int i = 0; i < n; ++i) to[i] = heard[(w - (unsigned) n + (unsigned) i) % kCrt].load (std::memory_order_relaxed);
    }

    /** The newest clean samples: what of the input is still in the output (left), oldest first. Dirt against this is the snow. */
    void copyClean (float* to, int n) const noexcept
    {
        const unsigned w = crtPos.load (std::memory_order_acquire);
        for (int i = 0; i < n; ++i) to[i] = kept[(w - (unsigned) n + (unsigned) i) % kCrt].load (std::memory_order_relaxed);
    }

private:
    svl::jogger::Engine engine;
    juce::SharedResourcePointer<svl::connect::Connect> connect;   // crash reports and the update notice (CONNECT.md); its own thread, never the audio one
    int current = 0;
    std::atomic<float> dGate { 1.0f }, dDirtDb { -120.0f };
    std::atomic<float> dIn { 0.0f }, crt[kCrt] {}, heard[kCrt] {}, kept[kCrt] {};
    std::atomic<unsigned> crtPos { 0 };
    std::atomic<double> dBeats { 0.0 }, dBpm { 120.0 };
    std::atomic<bool> dSynced { false };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (JoggerProcessor)
};
