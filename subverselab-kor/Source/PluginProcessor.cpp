#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "SvlParamText.h"

namespace
{
juce::String pctText (float v, int) { return juce::String (juce::roundToInt (v * 100.0f)) + " %"; }
juce::String dbText (float v, int) { if (std::abs (v) < 0.05f) return "0.0 dB"; return (v > 0.0f ? "+" : "") + juce::String (v, 1) + " dB"; }
juce::String hzText (float v, int) { return v >= 1000.0f ? juce::String (v / 1000.0f, v >= 9995.0f ? 0 : 1) + " kHz" : juce::String (juce::roundToInt (v)) + " Hz"; }
juce::String dynText (float v, int) { const int p = juce::roundToInt (v * 100.0f); return (p > 0 ? "+" : "") + juce::String (p) + " %"; }

juce::NormalisableRange<float> logRange (float lo, float hi)
{
    return { lo, hi, [lo, hi] (float, float, float t) { return lo * std::pow (hi / lo, t); },
                     [lo, hi] (float, float, float v) { return std::log (v / lo) / std::log (hi / lo); },
                     [] (float, float, float v) { return v; } };
}
}

KorAudioProcessor::KorAudioProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput ("Input", juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "ALEV", createLayout())
{
    for (int b = 0; b < 3; ++b)
    {
        raw.drive[b] = apvts.getRawParameterValue (kBand[b]);
        raw.type[b]  = apvts.getRawParameterValue (typeId (b));
        raw.bmix[b]  = apvts.getRawParameterValue (bmixId (b));
        raw.lvl[b]   = apvts.getRawParameterValue (lvlId (b));
        raw.solo[b]  = apvts.getRawParameterValue (soloId (b));
        raw.byp[b]   = apvts.getRawParameterValue (bypId (b));
    }
    raw.mix = apvts.getRawParameterValue ("mix");
    raw.xlo = apvts.getRawParameterValue ("xlo");
    raw.xhi = apvts.getRawParameterValue ("xhi");
    raw.in  = apvts.getRawParameterValue ("in");
    raw.out = apvts.getRawParameterValue ("out");
    raw.autoGain = apvts.getRawParameterValue ("auto");
    raw.dyn = apvts.getRawParameterValue ("dyn");
    raw.glue = apvts.getRawParameterValue ("glue");
    setLatencySamples (kor::Multiband::latencySamples());
}

juce::AudioProcessorValueTreeState::ParameterLayout KorAudioProcessor::createLayout()
{
    using namespace juce;
    std::vector<std::unique_ptr<RangedAudioParameter>> p;
    // Type-in: "25", "25 %", "25%" -> 25 % (family batch 2026-10-12; JUCE's default read "25 %" as a raw 25 and clamped to 100 %).
    const auto pct = svl::paramtext::percent (AudioParameterFloatAttributes().withStringFromValueFunction (pctText), 0.0f, 1.0f, 0.0f);
    const NormalisableRange<float> unit (0.0f, 1.0f, 0.001f);
    // 1.x parameters (ids and version hint 1 kept so saved sessions and automation still find them).
    p.push_back (std::make_unique<AudioParameterFloat> (ParameterID { "low", 1 }, "LOW DRIVE", unit, 0.30f, pct));
    p.push_back (std::make_unique<AudioParameterFloat> (ParameterID { "mid", 1 }, "MID DRIVE", unit, 0.30f, pct));
    p.push_back (std::make_unique<AudioParameterFloat> (ParameterID { "high", 1 }, "HIGH DRIVE", unit, 0.20f, pct));
    p.push_back (std::make_unique<AudioParameterFloat> (ParameterID { "mix", 1 }, "MIX", unit, 1.00f, pct));
    // How the DRIVE knobs move together (owner, 8 Oct): FREE = each on its own; LINK = the neighbouring bands follow 30 %
    // behind per step; GANG = all three together. A panel setting, saved with the session, not automatable.
    p.push_back (std::make_unique<AudioParameterChoice> (ParameterID { "link", 1 }, "LINK", StringArray { "FREE", "LINK", "GANG" }, 0,
                                                         AudioParameterChoiceAttributes().withAutomatable (false)));
    // 2.0.0 (SPEC_V2.md section 6), version hint 2.
    const char* names[3] { "LOW", "MID", "HIGH" };
    const auto db = svl::paramtext::decibels (AudioParameterFloatAttributes().withStringFromValueFunction (dbText), -12.0f, 12.0f, 0.0f);
    for (int b = 0; b < 3; ++b)
    {
        const String n (names[b]);
        p.push_back (std::make_unique<AudioParameterChoice> (ParameterID { typeId (b), 2 }, n + " TYPE", StringArray { "CONSOLE", "CLASSIC" }, 0));
        p.push_back (std::make_unique<AudioParameterFloat> (ParameterID { bmixId (b), 2 }, n + " BLEND", unit, 1.0f, pct));
        p.push_back (std::make_unique<AudioParameterFloat> (ParameterID { lvlId (b), 2 }, n + " LEVEL", NormalisableRange<float> (-12.0f, 12.0f, 0.01f), 0.0f, db));
        p.push_back (std::make_unique<AudioParameterBool> (ParameterID { soloId (b), 2 }, n + " SOLO", false));
        p.push_back (std::make_unique<AudioParameterBool> (ParameterID { bypId (b), 2 }, n + " BYPASS", false));
    }
    p.push_back (std::make_unique<AudioParameterFloat> (ParameterID { "xlo", 2 }, "LOW / MID", logRange (60.0f, 600.0f), 200.0f,
                     svl::paramtext::frequency (AudioParameterFloatAttributes().withStringFromValueFunction (hzText), 60.0f, 600.0f, 200.0f)));
    p.push_back (std::make_unique<AudioParameterFloat> (ParameterID { "xhi", 2 }, "MID / HIGH", logRange (1500.0f, 10000.0f), 3000.0f,
                     svl::paramtext::frequency (AudioParameterFloatAttributes().withStringFromValueFunction (hzText), 1500.0f, 10000.0f, 3000.0f)));
    p.push_back (std::make_unique<AudioParameterFloat> (ParameterID { "in", 2 }, "INPUT", NormalisableRange<float> (-12.0f, 12.0f, 0.01f), 0.0f, db));
    p.push_back (std::make_unique<AudioParameterFloat> (ParameterID { "out", 2 }, "OUTPUT", NormalisableRange<float> (-12.0f, 12.0f, 0.01f), 0.0f, db));
    p.push_back (std::make_unique<AudioParameterBool> (ParameterID { "auto", 2 }, "AUTO GAIN", true));
    p.push_back (std::make_unique<AudioParameterFloat> (ParameterID { "dyn", 2 }, "DYNAMICS", NormalisableRange<float> (-1.0f, 1.0f, 0.001f), 0.0f,
                     svl::paramtext::percent (AudioParameterFloatAttributes().withStringFromValueFunction (dynText), -1.0f, 1.0f, 0.0f)));
    // 2026-12-20, version hint 3: GLUE, one broadband saturator over the band sum (KorMultiband.h). 0 = off, so a
    // session saved before it (no "glue" in its state) keeps its sound.
    p.push_back (std::make_unique<AudioParameterFloat> (ParameterID { "glue", 3 }, "GLUE", unit, 0.0f, pct));
    return { p.begin(), p.end() };
}

bool KorAudioProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto in = layouts.getMainInputChannelSet(), out = layouts.getMainOutputChannelSet();
    if (in != out) return false;
    return out == juce::AudioChannelSet::mono() || out == juce::AudioChannelSet::stereo();
}

kor::MbParams KorAudioProcessor::readParams() const
{
    kor::MbParams p;
    p.low = raw.drive[0]->load(); p.mid = raw.drive[1]->load(); p.high = raw.drive[2]->load(); p.mix = raw.mix->load();
    for (int b = 0; b < 3; ++b)
    {
        p.type[b] = raw.type[b]->load() > 0.5f ? kor::BandType::Classic : kor::BandType::Console;
        p.bmix[b] = raw.bmix[b]->load();
        p.lvlDb[b] = raw.lvl[b]->load();
        p.solo[b] = raw.solo[b]->load() > 0.5f;
        p.byp[b] = raw.byp[b]->load() > 0.5f;
    }
    p.xoLowHz = raw.xlo->load(); p.xoHighHz = raw.xhi->load();
    p.inDb = raw.in->load(); p.outDb = raw.out->load();
    p.autoGain = raw.autoGain->load() > 0.5f;
    p.dyn = raw.dyn->load();
    p.glue = raw.glue->load();
    return p;
}

void KorAudioProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    engine.prepare (sampleRate, samplesPerBlock, juce::jmax (1, getTotalNumOutputChannels()));
    engine.setParams (readParams());
    engine.reset();
    setLatencySamples (kor::Multiband::latencySamples());
    for (int c = 0; c < 2; ++c)
    {
        delayLine[c].assign ((size_t) kor::Multiband::latencySamples(), 0.0f);
        dryChunk[c].assign ((size_t) kChunk, 0.0f);
    }
    delayPos = 0;
    wetStep = 1.0f / (float) (0.020 * sampleRate);
    wetPrimed = false;
}

void KorAudioProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    render (buffer, false);
}

void KorAudioProcessor::processBlockBypassed (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    render (buffer, true);
}

void KorAudioProcessor::render (juce::AudioBuffer<float>& buffer, bool bypassed) noexcept
{
    juce::ScopedNoDenormals noDenormals;
    const int numIn = getTotalNumInputChannels(), numOut = getTotalNumOutputChannels();
    for (int c = numIn; c < numOut; ++c) buffer.clear (c, 0, buffer.getNumSamples());
    const int ch = juce::jmin (numOut, kor::Engine::kMaxChannels, 2);
    const int L = (int) delayLine[0].size();
    if (ch <= 0 || L == 0) return;
    const float target = bypassed ? 0.0f : 1.0f;
    if (! wetPrimed) { wet = target; wetPrimed = true; }
    engine.setParams (readParams());

    for (int off = 0; off < buffer.getNumSamples(); off += kChunk)
    {
        const int n = juce::jmin (kChunk, buffer.getNumSamples() - off);
        // The input delayed by the latency (taken before the engine overwrites the buffer).
        int pos = delayPos;
        for (int c = 0; c < ch; ++c)
        {
            const float* x = buffer.getReadPointer (c, off);
            auto& ring = delayLine[c];
            auto& dry = dryChunk[c];
            pos = delayPos;
            for (int i = 0; i < n; ++i)
            {
                dry[(size_t) i] = ring[(size_t) pos];
                ring[(size_t) pos] = x[i];
                if (++pos == L) pos = 0;
            }
        }
        delayPos = pos;

        float* ptrs[2] { buffer.getWritePointer (0, off), ch > 1 ? buffer.getWritePointer (1, off) : nullptr };
        engine.process (ptrs, ch, n);

        if (wet == target && target == 1.0f) continue;
        if (wet == target && target == 0.0f)
        {
            for (int c = 0; c < ch; ++c) std::copy (dryChunk[c].begin(), dryChunk[c].begin() + n, ptrs[c]);
            continue;
        }
        float w = wet;
        for (int i = 0; i < n; ++i)
        {
            w = target > w ? juce::jmin (target, w + wetStep) : juce::jmax (target, w - wetStep);
            for (int c = 0; c < ch; ++c) ptrs[c][i] = dryChunk[c][(size_t) i] + w * (ptrs[c][i] - dryChunk[c][(size_t) i]);
        }
        wet = w;
    }
}

juce::AudioProcessorEditor* KorAudioProcessor::createEditor()
{
    return new KorEditor (*this);
}

void KorAudioProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    auto state = apvts.copyState();
    state.setProperty ("alevVersion", 2, nullptr);
    if (auto xml = state.createXml()) copyXmlToBinary (*xml, destData);
}

void KorAudioProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    auto xml = getXmlFromBinary (data, sizeInBytes);
    if (xml == nullptr || ! xml->hasTagName (apvts.state.getType())) return;
    // A 1.x session has no type_low: its bands keep the 1.x sound (CLASSIC), every new control stays at its default,
    // so an update never changes a mix that was already made (SPEC_V2.md section 6, migration).
    bool hasType = false, hasGlue = false;
    for (auto* e : xml->getChildIterator())
    {
        if (e->getStringAttribute ("id") == typeId (0)) hasType = true;
        if (e->getStringAttribute ("id") == "glue") hasGlue = true;
    }
    apvts.replaceState (juce::ValueTree::fromXml (*xml));
    // A session saved before GLUE (2026-12-20) has none: GLUE 0, its sound (replaceState would keep the current value).
    if (! hasGlue)
        if (auto* prm = apvts.getParameter ("glue")) prm->setValueNotifyingHost (0.0f);
    legacyLoaded = ! hasType;
    if (legacyLoaded)
        for (int b = 0; b < 3; ++b)
            if (auto* prm = apvts.getParameter (typeId (b))) prm->setValueNotifyingHost (prm->convertTo0to1 (1.0f));
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new KorAudioProcessor(); }

svl::connect::Product svl::connect::product() { return { "alev", "ALEV", JucePlugin_VersionString, "ALEV" }; }
