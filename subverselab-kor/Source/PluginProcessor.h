// ALEV processor: parameters and host glue around kor::Multiband (Source/KorMultiband.h). 2.0.0: per-band TYPE (CONSOLE /
// CLASSIC), BLEND, LEVEL, SOLO, BYPASS; movable crossovers, INPUT, OUTPUT, AUTO, DYN. See SPEC_V2.md section 6.
// 2026-12-20: GLUE (id "glue", version hint 3), the broadband stage after the band sum; default 0 = the 2.0 sound.
#pragma once

#include <JuceHeader.h>
#include "KorMultiband.h"
#include "SvlConnect.h"

class KorAudioProcessor final : public juce::AudioProcessor
{
public:
    KorAudioProcessor();

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    /** Host bypass: the input delayed by the plug-in's latency (so nothing shifts in time), crossfaded over 20 ms both
        ways (no click). The engine keeps running underneath so it is warm when the bypass is released. */
    void processBlockBypassed (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;
    using AudioProcessor::processBlockBypassed;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    juce::AudioProcessorValueTreeState apvts;

    // Parameter ids. The 1.x ids (low, mid, high, mix, link) are kept so old sessions load.
    static constexpr const char* kBand[3] { "low", "mid", "high" };
    static juce::String typeId (int b)  { return juce::String ("type_") + kBand[b]; }
    static juce::String bmixId (int b)  { return juce::String ("bmix_") + kBand[b]; }
    static juce::String lvlId (int b)   { return juce::String ("lvl_") + kBand[b]; }
    static juce::String soloId (int b)  { return juce::String ("solo_") + kBand[b]; }
    static juce::String bypId (int b)   { return juce::String ("byp_") + kBand[b]; }

    /** Display values from the engine (read by the editor's 30 Hz timer). */
    float glow (int band) const noexcept { return engine.glowOf (band); }
    float vuDb (int band) const noexcept { return engine.vuDb (band); }
    float driveReductionDb (int band) const noexcept { return engine.driveReductionDb (band); }

    /** True when the last loaded state came from ALEV 1.x (its bands were set to CLASSIC). For tests. */
    bool loadedLegacyState() const noexcept { return legacyLoaded; }

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
    kor::MbParams readParams() const;
    void render (juce::AudioBuffer<float>&, bool bypassed) noexcept;

    kor::Multiband engine;
    juce::SharedResourcePointer<svl::connect::Connect> connect;   // crash reports and the update notice (CONNECT.md); never touches the audio thread
    static constexpr int kChunk = 1024;
    std::vector<float> delayLine[2], dryChunk[2];   // latency-sized ring per channel; one chunk of delayed input
    int delayPos = 0;
    float wet = 1.0f, wetStep = 0.0f;               // 1 = processed, 0 = bypassed; ramps over 20 ms
    bool wetPrimed = false, legacyLoaded = false;

    struct Raw
    {
        std::atomic<float>* drive[3] {};
        std::atomic<float>* type[3] {};
        std::atomic<float>* bmix[3] {};
        std::atomic<float>* lvl[3] {};
        std::atomic<float>* solo[3] {};
        std::atomic<float>* byp[3] {};
        std::atomic<float>* mix = nullptr;
        std::atomic<float>* xlo = nullptr;
        std::atomic<float>* xhi = nullptr;
        std::atomic<float>* in = nullptr;
        std::atomic<float>* out = nullptr;
        std::atomic<float>* autoGain = nullptr;
        std::atomic<float>* dyn = nullptr;
        std::atomic<float>* glue = nullptr;
    } raw;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (KorAudioProcessor)
};
