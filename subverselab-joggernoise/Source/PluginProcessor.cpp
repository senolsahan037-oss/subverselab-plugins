#include "PluginProcessor.h"
#include "PluginEditor.h"

svl::connect::Product svl::connect::product() { return { "joggernoise", "JOGGERNOISE", JucePlugin_VersionString, "JOGGERNOISE" }; }

const juce::StringArray& JoggerProcessor::modeNames()
{
    static const juce::StringArray n { "NOISE", "WIDE", "SINE" };
    return n;
}

const juce::StringArray& JoggerProcessor::rateNames()
{
    static const juce::StringArray n { "1/2", "1/4", "1/8", "1/16", "1/32", "1/8T", "1/16T" };
    return n;
}

JoggerProcessor::JoggerProcessor()
    : AudioProcessor (BusesProperties()
                        .withInput  ("Input",  juce::AudioChannelSet::stereo(), true)
                        .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "Parameters", createLayout())
{
}

juce::AudioProcessorValueTreeState::ParameterLayout JoggerProcessor::createLayout()
{
    using namespace juce;
    std::vector<std::unique_ptr<RangedAudioParameter>> p;
    auto pct = [] (float v, int) { return String (roundToInt (v)); };
    auto hz = [] (float v, int) { return v >= 1000.0f ? String (v / 1000.0f, v >= 10000.0f ? 1 : 2) + "k" : String (roundToInt (v)); };
    auto percent = [&] (const char* id, const char* name, float def)
    {
        p.push_back (std::make_unique<AudioParameterFloat> (ParameterID { id, 1 }, name, NormalisableRange<float> (0.0f, 100.0f, 1.0f), def,
            AudioParameterFloatAttributes().withLabel ("%").withStringFromValueFunction (pct)));
    };
    auto freq = [&] (const char* id, const char* name, float lo, float hi, float def)
    {
        NormalisableRange<float> r (lo, hi, 1.0f);
        r.setSkewForCentre (std::sqrt (lo * hi));
        p.push_back (std::make_unique<AudioParameterFloat> (ParameterID { id, 1 }, name, r, def,
            AudioParameterFloatAttributes().withLabel ("Hz").withStringFromValueFunction (hz)));
    };
    percent ("drive", "Drive", 40.0f);
    percent ("bias", "Bias", 25.0f);
    percent ("trace", "Trace", 40.0f);
    freq ("tone", "Tone", 200.0f, 8000.0f, 2500.0f);
    percent ("pinch", "Pinch", 0.0f);
    percent ("crackle", "Crackle", 0.0f);
    percent ("grit", "Grit", 35.0f);
    freq ("freq", "Grit Freq", 100.0f, 12000.0f, 3000.0f);
    p.push_back (std::make_unique<AudioParameterChoice> (ParameterID { "mode", 1 }, "Grit Mode", modeNames(), 0));
    percent ("crush", "Crush", 30.0f);
    freq ("down", "Down", 500.0f, 48000.0f, 11025.0f);
    p.push_back (std::make_unique<AudioParameterFloat> (ParameterID { "bits", 1 }, "Bits", NormalisableRange<float> (1.0f, 16.0f, 0.1f), 10.0f,
        AudioParameterFloatAttributes().withStringFromValueFunction ([] (float v, int) { return String (v, 1); })));
    percent ("jitter", "Jitter", 0.0f);
    percent ("jog", "Jog", 50.0f);
    p.push_back (std::make_unique<AudioParameterChoice> (ParameterID { "rate", 1 }, "Rate", rateNames(), 2));
    percent ("shape", "Shape", 30.0f);
    percent ("swing", "Swing", 0.0f);
    percent ("mix", "Mix", 100.0f);
    p.push_back (std::make_unique<AudioParameterFloat> (ParameterID { "out", 1 }, "Out", NormalisableRange<float> (-18.0f, 6.0f, 0.1f), 0.0f,
        AudioParameterFloatAttributes().withLabel ("dB").withStringFromValueFunction ([] (float v, int) { return (v > 0.05f ? "+" : "") + String (v, 1); })));
    p.push_back (std::make_unique<AudioParameterBool> (ParameterID { "in", 1 }, "In", true));
    return { p.begin(), p.end() };
}

bool JoggerProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto& in = layouts.getMainInputChannelSet();
    if (in != layouts.getMainOutputChannelSet()) return false;
    return in == juce::AudioChannelSet::mono() || in == juce::AudioChannelSet::stereo();
}

void JoggerProcessor::prepareToPlay (double sampleRate, int)
{
    engine.prepare (sampleRate);
    setLatencySamples (engine.latency());
}

svl::jogger::Controls JoggerProcessor::readControls() const noexcept
{
    auto v = [this] (const char* id) { return apvts.getRawParameterValue (id)->load(); };
    svl::jogger::Controls c;
    c.in       = v ("in") > 0.5f;
    c.drive    = v ("drive") * 0.01f;
    c.bias     = v ("bias") * 0.01f;
    c.trace    = v ("trace") * 0.01f;
    c.tone     = v ("tone");
    c.pinch    = v ("pinch") * 0.01f;
    c.crackle  = v ("crackle") * 0.01f;
    c.grit     = v ("grit") * 0.01f;
    c.gritFreq = v ("freq");
    c.gritMode = juce::jlimit (0, svl::jogger::kNumModes - 1, (int) v ("mode"));
    c.crush    = v ("crush") * 0.01f;
    c.down     = v ("down");
    c.bits     = v ("bits");
    c.jitter   = v ("jitter") * 0.01f;
    c.jog      = v ("jog") * 0.01f;
    c.rate     = juce::jlimit (0, svl::jogger::kNumRates - 1, (int) v ("rate"));
    c.shape    = v ("shape") * 0.01f;
    c.swing    = v ("swing") * 0.01f;
    c.mix      = v ("mix") * 0.01f;
    c.outDb    = v ("out");
    return c;
}

void JoggerProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;
    const int n = buffer.getNumSamples();
    const int numCh = std::min (2, getTotalNumOutputChannels());
    for (int c = getTotalNumInputChannels(); c < getTotalNumOutputChannels(); ++c) buffer.clear (c, 0, n);
    if (numCh == 0 || n == 0) return;

    svl::jogger::Transport tr;
    if (auto* ph = getPlayHead())
        if (auto pos = ph->getPosition())
        {
            if (auto bpm = pos->getBpm()) tr.bpm = *bpm;
            if (auto ppq = pos->getPpqPosition()) { tr.ppq = *ppq; tr.playing = pos->getIsPlaying(); }
        }

    float* l = buffer.getWritePointer (0);
    float* r = numCh > 1 ? buffer.getWritePointer (1) : l;
    const auto controls = readControls();
    const double rate = getSampleRate() > 0.0 ? getSampleRate() : 48000.0;
    double sum = 0.0; float inPk = 0.0f;
    float spare[512], dirt[512], clean[512];
    for (int s = 0; s < n; s += 512)
    {
        const int len = std::min (512, n - s);
        const unsigned at = crtPos.load (std::memory_order_relaxed);
        for (int i = 0; i < len; ++i) heard[(at + (unsigned) i) % kCrt].store (numCh > 1 ? 0.5f * (l[s + i] + r[s + i]) : l[s + i], std::memory_order_relaxed);
        // mono: one channel in and out; the engine's right side is thrown away
        engine.process (l + s, r + s, l + s, numCh > 1 ? r + s : spare, len, controls, tr, dirt, clean);
        tr.ppq += (double) len * tr.bpm / 60.0 / rate;
        sum += (double) engine.dirtRms() * engine.dirtRms() * len; inPk = std::max (inPk, engine.inputPeak());
        unsigned w = crtPos.load (std::memory_order_relaxed);
        for (int i = 0; i < len; ++i) { kept[(w + (unsigned) i) % kCrt].store (clean[i], std::memory_order_relaxed); }
        for (int i = 0; i < len; ++i) crt[w++ % kCrt].store (dirt[i], std::memory_order_relaxed);
        crtPos.store (w, std::memory_order_release);
    }

    dGate = engine.gate();
    dBeats = engine.position();
    dBpm = tr.bpm;
    dSynced = tr.playing;
    const float rms = (float) std::sqrt (sum / n);
    dDirtDb = rms > 1e-6f ? 20.0f * std::log10 (rms) : -120.0f;
    dIn = inPk;
}

//==============================================================================
float JoggerProcessor::presetValue (int index, const juce::String& id) const
{
    auto* prm = apvts.getParameter (id);
    const auto& list = svl::jogger::presets();
    if (index <= 0 || index >= (int) list.size() || id == "in") return prm->convertFrom0to1 (prm->getDefaultValue());
    for (const auto& [k, v] : list[(size_t) index].values) if (id == k) return v;
    for (const auto& [k, v] : svl::jogger::presetRest()) if (id == k) return v;
    return prm->convertFrom0to1 (prm->getDefaultValue());
}

void JoggerProcessor::loadPreset (int index)
{
    index = juce::jlimit (0, (int) svl::jogger::presets().size() - 1, index);
    svl::ParamUndo::Group step (undo, juce::String ("Preset ") + svl::jogger::presets()[(size_t) index].name);
    for (const auto& [id, rest] : svl::jogger::presetRest())
    {
        juce::ignoreUnused (rest);
        auto* prm = apvts.getParameter (id);
        const float v = prm->convertTo0to1 (presetValue (index, id));
        if (juce::exactlyEqual (v, prm->getValue())) continue;
        prm->beginChangeGesture(); prm->setValueNotifyingHost (v); prm->endChangeGesture();
    }
    current = index;
    updateHostDisplay (ChangeDetails().withNonParameterStateChanged (true));
}

bool JoggerProcessor::matches (int index) const
{
    for (const auto& [id, rest] : svl::jogger::presetRest())
    {
        juce::ignoreUnused (rest);
        auto* prm = apvts.getParameter (id);
        if (std::abs (prm->getValue() - prm->convertTo0to1 (presetValue (index, id))) > 1.0e-3f) return false;
    }
    return true;
}

void JoggerProcessor::followUndo()
{
    if (matches (current)) return;
    for (int i = 0; i < (int) svl::jogger::presets().size(); ++i) if (matches (i)) { current = i; return; }
}

void JoggerProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    auto state = apvts.copyState();
    state.setProperty ("preset", svl::jogger::presets()[(size_t) current].name, nullptr);   // by name: the order may change in a later version
    std::unique_ptr<juce::XmlElement> xml (state.createXml());
    copyXmlToBinary (*xml, destData);
}

void JoggerProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    std::unique_ptr<juce::XmlElement> xml (getXmlFromBinary (data, sizeInBytes));
    if (xml != nullptr && xml->hasTagName (apvts.state.getType()))
    {
        apvts.replaceState (juce::ValueTree::fromXml (*xml));
        undo.clear();
        const auto name = apvts.state.getProperty ("preset", "Default").toString();
        current = 0;
        for (int i = 0; i < (int) svl::jogger::presets().size(); ++i) if (name == svl::jogger::presets()[(size_t) i].name) current = i;
    }
}

juce::AudioProcessorEditor* JoggerProcessor::createEditor() { return new JoggerEditor (*this); }

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new JoggerProcessor(); }
