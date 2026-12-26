#pragma once

#include <JuceHeader.h>
#include "SvlUndo.h"
#include "SvlConnect.h"
#if SVL_LICENSING
#include "LicenseConfig.h"
#endif
#include "ReverbEngine2.h"

class KubbeProcessor : public juce::AudioProcessor
{
public:
    KubbeProcessor();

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
    double getTailLengthSeconds() const override { return 30.0; }   // Cistern at DECAY x3 has an RT60 of about 18 s

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
    static const juce::StringArray placeNames, placeLines, noteNames;
    static double noteBeats (int index);   // pre-delay sync; 0 = off

    /** The engine controls the parameters ask for right now, at a given tempo. */
    svrb::Controls controlsFor (double bpm) const;

    juce::AudioProcessorValueTreeState apvts;
    svl::ParamUndo undo { *this };   // Cmd+Z / Cmd+Shift+Z: editor edits only, never host automation (SvlUndo.h)
    juce::SharedResourcePointer<svl::connect::Connect> connect;   // crash reports and the update notice (SvlConnect.h, CONNECT.md)
#if SVL_LICENSING
    svl::License license { kubbeLicenseConfig() };   // no licence: audio passes through untouched
#endif

    /** The engine this instance runs. New instances get the second one; a project saved by 1.1.0 or before carries no
        number and keeps the first, so it sounds the way it was mixed. Saved with the state. */
    bool secondEngine() const { return engineTwo.load(); }

    std::atomic<float> uiDuck { 0.0f };    // how far the wet is ducked, 0..1
    std::atomic<double> uiBpm { 120.0 };

private:
    void processFirst (int wanted, const svrb::Controls&, int n);    // 1.1.0, bit for bit
    void processSecond (int wanted, const svrb::Controls&, int n);

    std::atomic<bool> engineTwo { true };
    bool runningTwo = true;

    svrb::ReverbEngine engines[svrb::kNumCharacters];
    int current = 0, fading = -1;
    float fadeGain = 0.0f, fadeStep = 0.0f;

    svrb::ReverbEngine2 engines2[svrb::kNumCharacters];
    float placeGain[svrb::kNumCharacters] {};    // every place left behind rings out by itself, however often the place is switched

    juce::AudioBuffer<float> dry, wet, fadeWet, silence;
    juce::SmoothedValue<float> mixSmooth;
    juce::SmoothedValue<float> duckSmooth;   // DUCK is read once per block; applied as it came it is a 24 dB x env staircase at the block rate (controlproof, check 3)
    float duckEnv = 0.0f, duckAttack = 0.0f, duckRelease = 0.0f;
    double sampleRate = 44100.0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (KubbeProcessor)
};
