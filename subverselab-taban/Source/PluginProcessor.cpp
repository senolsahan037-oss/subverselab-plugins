#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "ParamText.h"

// SvlConnect (CONNECT.md): site slug, the name on the panel, the version, the binary's name in a crash report.
svl::connect::Product svl::connect::product() { return { "taban", "TABAN", JucePlugin_VersionString, "TABAN" }; }

TabanAudioProcessor::TabanAudioProcessor()
    : AudioProcessor (BusesProperties()
                        .withInput  ("Input",  juce::AudioChannelSet::stereo(), true)
                        .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "Parameters", createLayout())
{
}

juce::AudioProcessorValueTreeState::ParameterLayout TabanAudioProcessor::createLayout()
{
    std::vector<std::unique_ptr<juce::RangedAudioParameter>> params;
    using A = juce::AudioParameterFloatAttributes;
    namespace tx = taban::ptext;

    // TARGET: the short-term level the ride holds. Linear in dB.
    params.push_back (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "target", 2 }, "Target",
        juce::NormalisableRange<float> (-40.0f, 0.0f, 0.1f), -18.0f,
        A().withStringFromValueFunction ([] (float v, int) { return tx::db (v, "dBFS"); })
           .withValueFromStringFunction ([] (const juce::String& t) { return tx::parseDb (t, -18.0f); })));

    params.push_back (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "lift", 2 }, "Lift",
        juce::NormalisableRange<float> (0.0f, 24.0f, 0.1f), 12.0f,
        A().withStringFromValueFunction ([] (float v, int) { return tx::range (v); })
           .withValueFromStringFunction ([] (const juce::String& t) { return tx::parseRange (t, 12.0f); })));

    params.push_back (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "cut", 2 }, "Cut",
        juce::NormalisableRange<float> (0.0f, 24.0f, 0.1f), 12.0f,
        A().withStringFromValueFunction ([] (float v, int) { return tx::range (v); })
           .withValueFromStringFunction ([] (const juce::String& t) { return tx::parseRange (t, 12.0f); })));

    juce::NormalisableRange<float> speedRange (20.0f, 2000.0f, 1.0f);
    speedRange.setSkewForCentre (200.0f);
    params.push_back (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "speed", 2 }, "Speed", speedRange, 250.0f,
        A().withStringFromValueFunction ([] (float v, int) { return tx::time (v); })
           .withValueFromStringFunction ([] (const juce::String& t) { return tx::parseTime (t, 250.0f); })));

    params.push_back (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "output", 1 }, "Output",
        juce::NormalisableRange<float> (-12.0f, 12.0f, 0.1f), 0.0f,
        A().withStringFromValueFunction ([] (float v, int) { return tx::db (v, "dB", true); })
           .withValueFromStringFunction ([] (const juce::String& t) { return tx::parseDb (t, 0.0f); })));

    params.push_back (std::make_unique<juce::AudioParameterBool> (
        juce::ParameterID { "in", 1 }, "In", true));

    return { params.begin(), params.end() };
}

bool TabanAudioProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto& mainIn  = layouts.getMainInputChannelSet();
    const auto& mainOut = layouts.getMainOutputChannelSet();

    if (mainIn != mainOut) return false;
    return (mainIn == juce::AudioChannelSet::mono() || mainIn == juce::AudioChannelSet::stereo());
}

void TabanAudioProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    engine.prepare (sampleRate, samplesPerBlock);
    setLatencySamples (0);
}

svl::TabanEngine::Parameters TabanAudioProcessor::readParams() const noexcept
{
    svl::TabanEngine::Parameters p;
    p.targetDb = apvts.getRawParameterValue ("target")->load();
    p.liftDb   = apvts.getRawParameterValue ("lift")->load();
    p.cutDb    = apvts.getRawParameterValue ("cut")->load();
    p.speedMs  = apvts.getRawParameterValue ("speed")->load();
    p.outputDb = apvts.getRawParameterValue ("output")->load();
    p.enabled  = apvts.getRawParameterValue ("in")->load() > 0.5f;
    return p;
}

void TabanAudioProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;
    const int totalNumInputChannels  = getTotalNumInputChannels();
    const int totalNumOutputChannels = getTotalNumOutputChannels();
    const int numSamples = buffer.getNumSamples();

    for (int i = totalNumInputChannels; i < totalNumOutputChannels; ++i)
        buffer.clear (i, 0, numSamples);

    auto p = readParams();
    const float* const* inPtrs = buffer.getArrayOfReadPointers();
    float* const* outPtrs = buffer.getArrayOfWritePointers();

    engine.process (inPtrs, outPtrs, totalNumInputChannels, numSamples, p);

    gainDb.store   (engine.getGainDb(), std::memory_order_relaxed);
    inputDb.store  (engine.getInputLevelDb(), std::memory_order_relaxed);
    outputDb.store (engine.getOutputLevelDb(), std::memory_order_relaxed);
    holding.store  (engine.isHolding(), std::memory_order_relaxed);
}

void TabanAudioProcessor::processBlockBypassed (juce::AudioBuffer<float>&, juce::MidiBuffer&)
{
    gainDb.store   (0.0f, std::memory_order_relaxed);
    holding.store  (false, std::memory_order_relaxed);
    inputDb.store  (-200.0f, std::memory_order_relaxed);
    outputDb.store (-200.0f, std::memory_order_relaxed);
}

void TabanAudioProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    auto state = apvts.copyState();
    std::unique_ptr<juce::XmlElement> xml (state.createXml());
    copyXmlToBinary (*xml, destData);
}

void TabanAudioProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    std::unique_ptr<juce::XmlElement> xmlState (getXmlFromBinary (data, sizeInBytes));
    if (xmlState != nullptr && xmlState->hasTagName (apvts.state.getType()))
    {
        auto vt = juce::ValueTree::fromXml (*xmlState);
        const auto saved = vt.createCopy();   // replaceState adds the missing 2.0 parameters to vt itself
        apvts.replaceState (vt);
        migrateFromFloor (saved);
    }
}

/*  A session saved with TABAN 1.x holds FLOOR (sample peak, -60 = OFF) and none of the 2.0 controls. It opens doing
    what it did: lift only (CUT 0, LIFT 24 as the 1.x cap), the 1.x 60 ms timing, TARGET at the floor less the 3 dB a
    sine's RMS sits under its peak. FLOOR at OFF opens with both ranges at 0, which passes the signal through. */
void TabanAudioProcessor::migrateFromFloor (const juce::ValueTree& saved)
{
    auto valueOf = [&] (const char* id, float& out)
    {
        for (const auto& child : saved)
            if (child.hasType ("PARAM") && child.getProperty ("id").toString() == id)
            {
                out = (float) child.getProperty ("value");
                return true;
            }
        return false;
    };
    float floorDb = 0.0f, unused = 0.0f;
    if (! valueOf ("floor", floorDb) || valueOf ("target", unused))
        return;

    auto set = [&] (const char* id, float v)
    {
        if (auto* p = apvts.getParameter (id))
            p->setValueNotifyingHost (p->convertTo0to1 (v));
    };
    if (floorDb <= -59.95f)
    {
        set ("lift", 0.0f);
        set ("cut", 0.0f);
    }
    else
    {
        set ("target", juce::jlimit (-40.0f, 0.0f, floorDb - 3.0f));
        set ("lift", 24.0f);
        set ("cut", 0.0f);
        set ("speed", 60.0f);
    }
}

juce::AudioProcessorEditor* TabanAudioProcessor::createEditor()
{
    return new TabanAudioProcessorEditor (*this);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new TabanAudioProcessor();
}
