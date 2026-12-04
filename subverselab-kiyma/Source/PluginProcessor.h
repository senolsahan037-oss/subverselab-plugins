#pragma once

#include <JuceHeader.h>
#include "KiymaEngine.h"
#include "Presets.h"
#include "SvlUndo.h"

namespace kiymaIds
{
    inline constexpr const char* glitch = "glitch";
    inline constexpr const char* brutal = "brutal";
    inline constexpr const char* offset = "offset";
    inline constexpr const char* envelope = "envelope";
    inline constexpr const char* attack = "attack";
    inline constexpr const char* release = "release";
    inline constexpr const char* mix = "mix";
    inline constexpr const char* crank = "crank";
    inline constexpr const char* output = "output";
    inline constexpr const char* hold = "hold";     // 2.0 buttons: HOLD, REV, ROLL
    inline constexpr const char* rev = "rev";
    inline constexpr const char* roll = "roll";
}

class KiymaProcessor : public juce::AudioProcessor
{
public:
    KiymaProcessor();
    ~KiymaProcessor() override;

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
    double getTailLengthSeconds() const override { return tailSeconds; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();

    juce::AudioProcessorValueTreeState apvts;
    svl::ParamUndo undo { *this };   // Cmd+Z / Cmd+Shift+Z: editor edits only, never host automation (SvlUndo.h)

    // ---- the sweet-spot preset bank (not a parameter: it lives in the state tree) ----
    /** -1 = none, 0..4 = LEAN, MINCE, CHUNK, GRISTLE, BONE. Drops to -1 by itself when a preset parameter moves more than 0.01 away. */
    int getActivePreset() const noexcept { return activePreset.load(); }
    /** Writes the preset's values (and CRANK = 0) as ONE undo step, then makes it the active one. */
    void recallPreset (int index);
    void clearPreset() noexcept { activePreset.store (-1); lastLoaded.store (-1); }
    /** The preset loaded last (stays after a knob trips the switch; -1 once the switch is dropped by hand or nothing was loaded):
        a knob's double-click returns to this preset's value (UI signature 2). */
    int getLoadedPreset() const noexcept { return lastLoaded.load(); }
    /** Counts recalls, so the editor can tell a preset write (the knobs glide) from a hand or host move (they jump). */
    uint32_t getRecallCount() const noexcept { return recallCount.load(); }
    /** The 2.0 sound options (KiymaEngine.h Options); set before processing (render tool, listening comparison). */
    void setEngineOptions (const kiyma::Options& o) noexcept { engine.setOptions (o); }
    float presetNormalised (int index, int slot) const;   // slot = position in kiyma::kPresetParamIds
    void forceActivePresetForTest (int index) noexcept { activePreset.store (index); }

    // Read by the tests and the editor.
    const kiyma::Engine& getEngine() const noexcept { return engine; }
    std::atomic<bool> uiHolding { false };    // HOLD is actually holding (it starts at the bar line after the press)
    std::atomic<float> uiEnvelope { 0.0f };   // the echo's attack/release gain right now, 0..1
    std::atomic<double> uiBpm { 120.0 };
    std::atomic<float> uiInputRms { 0.0f }, uiOutputRms { 0.0f };   // per block, written by the audio thread
    std::atomic<uint32_t> uiBlocks { 0 };                            // counts blocks, so the UI can tell when audio stopped

    static constexpr int kVizSize = 2048, kVizDecimate = 16;
    /** Lock-free: one writer (the audio thread, or the UI itself for a fake signal), any reader. Values are the output
        decimated by kVizDecimate (a box average), newest last. */
    void pushViz (float v) noexcept
    {
        const auto w = vizPos.load (std::memory_order_relaxed);
        viz[w & (kVizSize - 1)].store (v, std::memory_order_relaxed);
        vizPos.store (w + 1, std::memory_order_release);
    }
    void readViz (float* dst, int n) const noexcept
    {
        const auto w = vizPos.load (std::memory_order_acquire);
        for (int i = 0; i < n; ++i)
            dst[i] = viz[(w - (uint32_t) n + (uint32_t) i) & (kVizSize - 1)].load (std::memory_order_relaxed);
    }

private:
    struct PresetWatch : juce::AudioProcessorValueTreeState::Listener
    {
        explicit PresetWatch (KiymaProcessor& o) : owner (o) {}
        void parameterChanged (const juce::String& id, float newPlain) override;
        KiymaProcessor& owner;
    };
    PresetWatch presetWatch { *this };
    std::atomic<int> activePreset { -1 }, lastLoaded { -1 };
    std::atomic<uint32_t> recallCount { 0 };
    std::atomic<bool> recalling { false };
    kiyma::Engine engine;
    std::array<std::atomic<float>, kVizSize> viz {};
    std::atomic<uint32_t> vizPos { 0 };
    float vizAcc = 0.0f;
    int vizCount = 0;
    double tailSeconds = 6.0;
    std::atomic<float>* pGlitch = nullptr; std::atomic<float>* pBrutal = nullptr; std::atomic<float>* pOffset = nullptr;
    std::atomic<float>* pEnvelope = nullptr; std::atomic<float>* pAttack = nullptr; std::atomic<float>* pRelease = nullptr;
    std::atomic<float>* pMix = nullptr; std::atomic<float>* pCrank = nullptr; std::atomic<float>* pOutput = nullptr;
    std::atomic<float>* pHold = nullptr; std::atomic<float>* pRev = nullptr; std::atomic<float>* pRoll = nullptr;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (KiymaProcessor)
};
