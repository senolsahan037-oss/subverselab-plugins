// TUTKAL plug-in shell (phase 3, DEV build). Wraps the header-only engine in TutkalEngine.h; no DSP lives here.
#pragma once

#include <JuceHeader.h>
#include <array>
#include <atomic>
#include <vector>
#include "TutkalEngine.h"
#include "SvlUndo.h"
#include "SvlConnect.h"

class TutkalAudioProcessor : public juce::AudioProcessor
{
public:
    TutkalAudioProcessor();
    ~TutkalAudioProcessor() override = default;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    void processBlockBypassed (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using juce::AudioProcessor::processBlock;
    using juce::AudioProcessor::processBlockBypassed;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "TUTKAL"; }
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

    /** The largest gain reduction (dB, >= 0) the engine reported in the last block. Real: read from the engine's
        per-sample gain reduction output, not derived from levels. */
    float getGainReductionDb() const noexcept { return grMaxDb.load (std::memory_order_relaxed); }

    /** What the panel shows besides the gain reduction. Written by the audio thread, read by the editor's timer. */
    float getHostBpm() const noexcept { return hostBpm.load (std::memory_order_relaxed); }                 // 0: the host gave no tempo (the engine then uses 120)
    bool  isSidechainConnected() const noexcept { return scConnected.load (std::memory_order_relaxed); }    // the sidechain bus is enabled in the host
    bool  isKeyHeard() const noexcept { return keyHeardFlag.load (std::memory_order_relaxed); }             // signal has arrived on the sidechain bus (KEY AUTO)

    /** 1.0.3 projects carry no engine number and keep the GLUE they were mixed with; a new instance gets the second one. */
    bool secondEngine() const noexcept { return engineTwo.load(); }
    // TOLERANCE: this instance's part spread (tutkal::Params::tolSeed), drawn once, kept in the project; 0 in a project saved before it.
    uint32_t toleranceSeed() const noexcept { return tolSeed.load(); }
    void setToleranceSeed (uint32_t s) noexcept { tolSeed = s; }
    /** The last seconds for the panel's screen: one column every 20 ms. Written by the audio thread only. */
    struct Column { std::atomic<float> inPeak { 0.0f }, grDb { 0.0f }; };
    static constexpr int kColumns = 512;
    static constexpr double kColumnS = 0.02;
    std::array<Column, (size_t) kColumns> history;
    std::atomic<uint32_t> historyCount { 0 };
    /** For the circuit drawing on the screen (Scheme.h): levels along the way, as of the last block. */
    struct Live { std::atomic<float> key { 0.0f }, out { 0.0f }, autoDb { 0.0f }, beat { -1.0f }; } live;
    /** What is not let go between the hits: the smallest gain reduction of the last 0.7 s (one beat down to 86 bpm). */
    float heldDb() const noexcept
    {
        const auto n = historyCount.load (std::memory_order_acquire);
        if (n < 35) return 0.0f;
        float h = 1000.0f;
        for (uint32_t i = 1; i <= 35; ++i) h = juce::jmin (h, history[(n - i) % (uint32_t) kColumns].grDb.load (std::memory_order_relaxed));
        return h;
    }

    std::atomic<int> editorWidth { 1280 };   // the scalable panel's last width, kept in the state

    juce::AudioProcessorValueTreeState apvts;
    svl::ParamUndo undo { *this };   // Cmd+Z / Cmd+Shift+Z: editor edits only, never host automation (SvlUndo.h)
    juce::SharedResourcePointer<svl::connect::Connect> connect;   // crash report + update notice, own low-priority thread (SvlConnect.h, CONNECT.md)

    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();

private:
    tutkal::Params readParams (bool sidechainEnabled, bool keyHeard, double bpm, double beat) const noexcept;
    bool sidechainBusEnabled() const;

    tutkal::Engine engine;
    std::vector<float> grScratch, inScratch;
    std::array<std::vector<float>, 2> bypassLine;
    int bypassPos = 0;
    bool engineNeedsReset = false;
    std::atomic<bool> engineTwo { true };
    std::atomic<uint32_t> tolSeed { 0 };
    float colPeak = 0.0f, colGr = 0.0f;
    int colLeft = 0;
    std::atomic<float> grMaxDb { 0.0f };
    std::atomic<float> hostBpm { 0.0f };
    std::atomic<bool> scConnected { false };
    std::atomic<bool> keyHeardFlag { false };
    bool keyHeard = false;   // audio thread: set when the sidechain carries signal; cleared after kKeyLetGoS of silence, when the bus goes away, on prepare
    int64_t keySilent = 0;
    static constexpr double kKeyLetGoS = 4.0;

    std::atomic<float>* pVoicing = nullptr; std::atomic<float>* pThreshold = nullptr; std::atomic<float>* pRatio = nullptr;
    std::atomic<float>* pAttack = nullptr;  std::atomic<float>* pRelease = nullptr;   std::atomic<float>* pAuto = nullptr;
    std::atomic<float>* pMakeup = nullptr;  std::atomic<float>* pMix = nullptr;       std::atomic<float>* pScHpf = nullptr;
    std::atomic<float>* pExt = nullptr;     std::atomic<float>* pDrive = nullptr;     std::atomic<float>* pIn = nullptr;
    std::atomic<float>* pPeakRed = nullptr; std::atomic<float>* pLimit = nullptr;     std::atomic<float>* pPumpNote = nullptr;
    std::atomic<float>* pPumpShape = nullptr; std::atomic<float>* pDepth = nullptr;
    std::atomic<float>* pAutoGain = nullptr; std::atomic<float>* pPumpClock = nullptr;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (TutkalAudioProcessor)
};
