#include "PluginProcessor.h"
#include "PluginEditor.h"
#include <chrono>
#include <algorithm>
#include <cctype>
#include <cmath>

using namespace sensei_plugin;

namespace
{

constexpr int kMidiChannel = 10;

float softCeiling (float x)   // below 0.5 untouched, above it a smooth curve that never passes -1 dBFS (0.8913)
{
    constexpr float t = 0.5f, c = 0.8912509f;
    const float a = std::abs (x);
    if (a <= t) return x;
    const float y = t + (c - t) * std::tanh ((a - t) / (c - t));
    return x < 0 ? -y : y;
}
}

juce::AudioProcessorValueTreeState::ParameterLayout SenseiProcessor::createLayout()
{
    using namespace juce;
    using PF = AudioParameterFloat;
    AudioProcessorValueTreeState::ParameterLayout l;
    auto knob = [&] (const char* id, const char* name, float def)
    {
        l.add (std::make_unique<PF> (ParameterID { id, 1 }, name, NormalisableRange<float> (0.0f, 1.0f), def));
    };
    knob ("density", "Density", 0.5f);
    knob ("complexity", "Complexity", 0.5f);
    knob ("swing", "Swing", 0.5f);
    knob ("humanize", "Humanize", 0.5f);
    knob ("fill", "Fill", 0.5f);
    knob ("energy", "Energy", 0.75f);
    knob ("mutate", "Mutate", 0.25f);

    const auto fixed = AudioParameterChoiceAttributes().withAutomatable (false);
    l.add (std::make_unique<AudioParameterChoice> (ParameterID { "bars", 1 }, "Bars", StringArray { "1", "2", "4", "8" }, 2, fixed));
    StringArray genres;
    for (int g = 0; g < sensei::genreCount(); ++g) genres.add (String (sensei::genreName (g)));
    l.add (std::make_unique<AudioParameterChoice> (ParameterID { "genre", 1 }, "Genre", genres, 0, fixed));
    l.add (std::make_unique<PF> (ParameterID { "style", 1 }, "Style", NormalisableRange<float> (0.0f, 1.0f), 0.0f));
    StringArray types { "ANY" };
    for (auto* t : kTypeNames) types.add (t);
    l.add (std::make_unique<AudioParameterChoice> (ParameterID { "type", 1 }, "Type", types, 0, fixed));
    l.add (std::make_unique<AudioParameterInt> (ParameterID { "seed", 1 }, "Seed", 1, 999999, 1, AudioParameterIntAttributes().withAutomatable (false)));
    l.add (std::make_unique<AudioParameterChoice> (ParameterID { "notemap", 1 }, "Note Map", StringArray { "GM", "Drum Rack", "FPC", "Custom" }, 0, fixed));
    l.add (std::make_unique<PF> (ParameterID { "bpm", 1 }, "Tempo (no host)", NormalisableRange<float> (40.0f, 240.0f, 0.1f), 120.0f,
                                 AudioParameterFloatAttributes().withAutomatable (false)));
    l.add (std::make_unique<PF> (ParameterID { "level", 1 }, "Level", NormalisableRange<float> (-30.0f, 0.0f, 0.1f), -6.0f,
                                 AudioParameterFloatAttributes().withLabel ("dB")));
    // the panel's keys that are settings of the session (not automatable): BPM lock, AUTO, and the output level of each row (80 = unity, as the prototype)
    l.add (std::make_unique<AudioParameterBool> (ParameterID { "bpmlock", 1 }, "BPM Lock", false, AudioParameterBoolAttributes().withAutomatable (false)));
    l.add (std::make_unique<AudioParameterBool> (ParameterID { "auto", 1 }, "Auto", true, AudioParameterBoolAttributes().withAutomatable (false)));
    l.add (std::make_unique<AudioParameterBool> (ParameterID { "evolve", 1 }, "Evolve", false, AudioParameterBoolAttributes().withAutomatable (false)));
    static const char* const rowNames[sensei::sound::kRows] = { "Kick", "Snare", "Clap", "Hat Closed", "Hat Open", "Perc", "Tom", "Cymbal" };
    for (int r = 0; r < sensei::sound::kRows; ++r)
        l.add (std::make_unique<PF> (ParameterID { juce::String ("lvl") + juce::String (r), 1 }, juce::String (rowNames[r]) + " Level", NormalisableRange<float> (0.0f, 100.0f, 1.0f), 80.0f));
    return l;
}

SenseiProcessor::SenseiProcessor()
    : AudioProcessor (
#if JucePlugin_IsMidiEffect
          BusesProperties()
#else
          BusesProperties().withOutput ("Output", juce::AudioChannelSet::stereo(), true)
#endif
          ),
      apvts (*this, nullptr, "SENSEI", createLayout())
{
    scratch.ensureSize (8192);
    selOverride.fill (-1);
    {
        const auto gm = sensei::noteMap (sensei::NOTEMAP_GM);
        for (int v = 0; v < sensei::kNumVoices; ++v) customNoteA[(size_t) v].store (gm.note[(size_t) v]);
        evolveParam = apvts.getRawParameterValue ("evolve");
        exDir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("SENSEI-export").getChildFile (juce::String::toHexString (juce::Random::getSystemRandom().nextInt64()));
    }
    for (int r = 0; r < sensei::sound::kRows; ++r)
    {
        for (int v : sensei::sound::rowVoices (r)) rowOfVoice[(size_t) v] = r;
        lvlParam[(size_t) r] = apvts.getRawParameterValue (juce::String ("lvl") + juce::String (r));
    }
#if ! JucePlugin_IsMidiEffect
    bank = sharedBank();   // the MIDI effect makes no sound and needs no bank
#endif
    rebuildIfNeeded();
    historyPush();
    startTimerHz (30);
}

SenseiProcessor::~SenseiProcessor()
{
    stopTimer();
    exCancel.store (true);
    if (exThread != nullptr) exThread->stopThread (15000);
    exThread.reset();
    exDir.deleteRecursively();
}

bool SenseiProcessor::isBusesLayoutSupported (const BusesLayout& l) const
{
#if JucePlugin_IsMidiEffect
    juce::ignoreUnused (l);
    return true;
#else
    return l.getMainOutputChannelSet() == juce::AudioChannelSet::stereo();
#endif
}

void SenseiProcessor::prepareToPlay (double sampleRate, int)
{
    sr = sampleRate;
    audioC = nullptr; lastBusPtr = nullptr; lastBarIdx = -1; evoCount = 0; evoCountA.store (0);
    updateHostDisplay (juce::AudioProcessorListener::ChangeDetails().withProgramChanged (true));   // the AU reports program 0, not -1
    for (auto& v : vox) v.on = false;
    active.fill (0);
    wasPlaying = false;
    wasInternalPlaying = false;
}

// ------------------------------------------------------------------------------------------------ recipe / rebuild

Recipe SenseiProcessor::readRecipe() const
{
    auto v = [this] (const char* id) { return (double) apvts.getRawParameterValue (id)->load(); };
    Recipe r;
    r.genre = (int) std::lround (v ("genre"));
    r.stylePos01 = v ("style");
    r.bars = 1 << (int) std::lround (v ("bars"));
    r.seed = (uint32_t) std::lround (v ("seed"));
    r.live = { v ("density"), v ("complexity"), v ("swing"), v ("humanize"), v ("fill"), v ("energy") };
    r.bpm = v ("bpm");
    const int ti = (int) std::lround (v ("type")) - 1;
    r.typeName = ti >= 0 && ti < 13 ? kTypeNames[ti] : "";
    r.lockMask = lockMask;
    r.held = held;
    return r;
}

sensei::NoteMap SenseiProcessor::currentNoteMap() const
{
    const int m = (int) std::lround (apvts.getRawParameterValue ("notemap")->load());
    if (m == 3)
    {
        sensei::NoteMap nm;
        for (int v = 0; v < sensei::kNumVoices; ++v) nm.note[(size_t) v] = customNoteA[(size_t) v].load();
        return nm;
    }
    return sensei::noteMap (m == 1 ? sensei::NOTEMAP_ABLETON : m == 2 ? sensei::NOTEMAP_FPC : sensei::NOTEMAP_GM);
}

int SenseiProcessor::currentStyleIndex() const
{
    return styleIndexFor ((int) std::lround (apvts.getRawParameterValue ("genre")->load()), (double) apvts.getRawParameterValue ("style")->load());
}

int SenseiProcessor::styleIndexFor (int genre, double style01) const
{
    // the nearest detent of the genre's style fader (JS Math.round), as the bank's style index
    const int g = juce::jlimit (0, sensei::genreCount() - 1, genre);
    const int n = sensei::genreStyleCount (g);
    const double pos = juce::jlimit (0.0, 1.0, style01) * (double) (n - 1);
    const int i = juce::jlimit (0, n - 1, (int) std::floor (pos + 0.5));
    return bank != nullptr ? bank->styleIndex (sensei::styleEntry (sensei::genreFirstStyle (g) + i).style) : -1;
}

std::vector<double> SenseiProcessor::signature (const Recipe& r, int&) const
{
    return { (double) r.genre, r.stylePos01, (double) r.bars, (double) r.seed, (double) apvts.getRawParameterValue ("type")->load() };
}

int SenseiProcessor::noteMapHash() const
{
    const int m = (int) std::lround (apvts.getRawParameterValue ("notemap")->load());
    int h = m;
    if (m == 3) for (int v = 0; v < sensei::kNumVoices; ++v) h = h * 131 + customNoteA[(size_t) v].load() + 1;
    return h;
}

// a pattern the audio thread swapped in at a bar line (EVOLVE, D37): its step joins the chain, the history gets one entry, the signature follows so nothing is rebuilt
void SenseiProcessor::adoptLocked()
{
    if (! bus.adopt()) return;
    const Compiled* c = bus.get();
    if (c == nullptr || ! c->hasEvoStep) return;
    historyTouchLocked();
    const Recipe r0 = readRecipe();
    if (chain.empty()) chainBase = r0.live;
    else if (chain.back().kind == 'm') chain.back().k = r0.live;
    chain.push_back (c->evoStep);
    if (chain.size() > 200) chain.erase (chain.begin());   // after 200 steps (about 27 minutes of 4-bar steps at 120 bpm) the oldest merges into the base (approximate)
    Recipe r = r0;
    r.hostBpm = hostBpmUsed; r.steps = chain; r.baseKnobs = chainBase;
    int d = 0;
    auto st = signature (r, d);
    lastStruct = st;
    std::vector<double> core = st;
    for (double x : { r.live.density, r.live.complexity, r.live.swing, r.live.humanize, r.live.fill, r.live.energy, r.hostBpm, r.hostBpm > 0 ? 0.0 : r.bpm }) core.push_back (x);
    lastCore = core;
    std::vector<double> sig = core;
    sig.push_back ((double) chain.size());
    if (! chain.empty()) sig.push_back (chain.back().seed);
    lastSig = sig;
    rollKind.store (2); rollCount.fetch_add (1);
    historyPushLocked();
}

bool SenseiProcessor::rebuildIfNeeded()
{
    int fixType = -2;   // a TYPE the style does not offer is written back after the lock is released (a host may call back into getStateInformation)
    bool published = false;
    if (holdCount > 0 && ! forceRebuild) return false;   // a knob is held: the pattern is written again when it is let go
    {
    std::lock_guard<std::mutex> l (mx);
    adoptLocked();
    Recipe r = readRecipe();
    int dummy = 0;
    const auto structSig = signature (r, dummy);
    const double hb = hostBpmSeen.load();
    if (forceRebuild || structSig != lastStruct)
    {
        if (! forceRebuild) chain.clear();   // another style / seed / length: a new pattern, the mutations are gone
        lastStruct = structSig;
    }
    if (std::abs (hb - hostBpmUsed) >= 0.5 || (hb > 0) != (hostBpmUsed > 0)) hostBpmUsed = hb;
    r.hostBpm = hostBpmUsed;

    std::vector<double> core = structSig;
    for (double x : { r.live.density, r.live.complexity, r.live.swing, r.live.humanize, r.live.fill, r.live.energy, r.hostBpm, r.hostBpm > 0 ? 0.0 : r.bpm })
        core.push_back (x);
    // a knob, the tempo or the host tempo changed: the pattern is written again from the recipe, the EVOLVE steps are gone (proto2); MUTATE steps stay
    if (! forceRebuild && core != lastCore && std::any_of (chain.begin(), chain.end(), [] (const Recipe::Step& s) { return s.kind == 'e'; }))
        chain.erase (std::remove_if (chain.begin(), chain.end(), [] (const Recipe::Step& s) { return s.kind == 'e'; }), chain.end());
    r.steps = chain;
    r.baseKnobs = chainBase;

    std::vector<double> sig = core;
    sig.push_back ((double) chain.size());
    if (! chain.empty()) sig.push_back (chain.back().seed);

    if (forceRebuild || sig != lastSig)
    {
        DnaInfo info;
        auto p = buildPattern (r, &info);
        if (p.valid)
        {
            std::string label = p.meta.style;
            if (p.meta.hasTempoFit && ! p.meta.tempoLabel.empty()) label += " - " + p.meta.tempoLabel;
            bus.publish (compile (p, currentNoteMap(), label, info));
            lastSig = sig; lastCore = core;
            lastMapHash = noteMapHash();
            published = true;
            selOverride.fill (-1);
        }
    }
    if (! published)
    {
        const int mh = noteMapHash();
        if (mh != lastMapHash)   // another note map: the same pattern, its notes written again
        {
            lastMapHash = mh;
            if (auto* c = bus.get()) { bus.publish (compile (c->pattern, currentNoteMap(), c->label, c->dna)); published = true; }
        }
    }
    if (bank != nullptr)
    {
        const int before = snd.type;
        syncSounds();
        const int paramType = (int) std::lround (apvts.getRawParameterValue ("type")->load());
        if (paramType != snd.type + 1 || before != snd.type) fixType = snd.type + 1;
    }
    forceRebuild = false;
    }
    if (fixType != -2)
    {
        auto* p = apvts.getParameter ("type");
        if ((int) std::lround (apvts.getRawParameterValue ("type")->load()) != fixType) p->setValueNotifyingHost (p->convertTo0to1 ((float) fixType));
    }
    return published;
}

void SenseiProcessor::housekeeping()
{
    rebuildIfNeeded();
    serviceEvolve();
    if (exWant.load() && ! exBusy.load())   // the pointer rests on AUDIO / STEMS: render again when what is on screen changed
    {
        const auto k = exportKey();
        bool need;
        { std::lock_guard<std::mutex> l (exMx); need = k.isNotEmpty() && exReady.key != k; }
        if (need) startExport();
    }
}

// ------------------------------------------------------------------------------------------------ EVOLVE (D37)

void SenseiProcessor::setEvolve (bool on) { setParam ("evolve", on ? 1.0 : 0.0); }

int SenseiProcessor::evolveSteps() const
{
    std::lock_guard<std::mutex> l (mx);
    return (int) std::count_if (chain.begin(), chain.end(), [] (const Recipe::Step& s) { return s.kind == 'e'; });
}

// the next pattern is written here, on the message thread, ahead of time; the audio thread only swaps a pointer at the bar line
void SenseiProcessor::prepareCandidate()
{
    const Compiled* c = bus.get();
    if (c == nullptr) return;
    Recipe::Step s;
    s.kind = 'e';
    const int n = (int) std::count_if (chain.begin(), chain.end(), [] (const Recipe::Step& x) { return x.kind == 'e'; }) + 1;
    const uint32_t seedParam = (uint32_t) std::lround (apvts.getRawParameterValue ("seed")->load());
    s.seed = (seedParam ^ ((uint32_t) n * 0x9E3779B1u)) | 0u;
    if (s.seed == 0) s.seed = 1;
    s.amount = (double) apvts.getRawParameterValue ("mutate")->load();
    s.bar = (evoCountA.load() / 4 + 1) * 4;
    s.lockMask = lockMask;
    auto nc = compile (applyEvolve (c->pattern, s, currentDna()), currentNoteMap(), c->label, c->dna);
    nc->baseSerial = c->serial; nc->hasEvoStep = true; nc->evoStep = s;
    candAmount = s.amount; candLocks = lockMask;
    bus.prepare (std::move (nc));
}

void SenseiProcessor::serviceEvolve()
{
    std::lock_guard<std::mutex> l (mx);
    adoptLocked();
    if (! evolveOn() || ! audioPlaying.load()) return;
    const Compiled* c = bus.get();
    if (c == nullptr) return;
    const Compiled* cand = bus.candidate();
    if (cand == nullptr || cand->baseSerial != c->serial || candAmount != (double) apvts.getRawParameterValue ("mutate")->load() || candLocks != lockMask) prepareCandidate();
}

// ------------------------------------------------------------------------------------------------ HISTORY (D29)

static const char* const kHistIds[13] = { "genre", "style", "type", "seed", "bars", "bpm", "density", "complexity", "swing", "humanize", "fill", "energy", "mutate" };

SenseiProcessor::HistEntry SenseiProcessor::snapshotNow() const
{
    HistEntry e;
    for (int k = 0; k < kHistParams; ++k) e.pv[(size_t) k] = apvts.getRawParameterValue (kHistIds[k])->load();
    e.chain = chain; e.base = chainBase; e.lockMask = lockMask; e.held = held;
    if (bank != nullptr && soundInit) { e.snd = snd; e.hasSnd = true; }
    return e;
}

void SenseiProcessor::historyPushLocked()
{
    if (histI + 1 < (int) hist.size()) hist.erase (hist.begin() + histI + 1, hist.end());
    hist.push_back (snapshotNow());
    while ((int) hist.size() > kHistoryMax) hist.erase (hist.begin());
    histI = (int) hist.size() - 1;
}

void SenseiProcessor::historyPush()
{
    std::lock_guard<std::mutex> l (mx);
    adoptLocked();
    historyPushLocked();
}

int SenseiProcessor::historySize() const { std::lock_guard<std::mutex> l (mx); return (int) hist.size(); }
int SenseiProcessor::historyIndex() const { std::lock_guard<std::mutex> l (mx); return histI; }
bool SenseiProcessor::historyCan (int dir) const { std::lock_guard<std::mutex> l (mx); const int j = histI + dir; return histI >= 0 && j >= 0 && j < (int) hist.size(); }

bool SenseiProcessor::historyGo (int dir)
{
    HistEntry e;
    {
        std::lock_guard<std::mutex> l (mx);
        adoptLocked();
        const int j = histI + dir;
        if (histI < 0 || j < 0 || j >= (int) hist.size()) return false;
        hist[(size_t) histI] = snapshotNow();   // the entry we leave keeps what was done since
        histI = j;
        e = hist[(size_t) j];
    }
    restoreHist (e);
    return true;
}

void SenseiProcessor::restoreHist (const HistEntry& e)
{
    holdRebuild (true);
    for (int k = 0; k < kHistParams; ++k)
    {
        if (std::string (kHistIds[k]) == "bpm" && hostMode()) continue;   // HOST: the tempo is the host's; the pattern is written again for it
        setParam (kHistIds[k], (double) e.pv[(size_t) k]);
    }
    {
        std::lock_guard<std::mutex> l (mx);
        chain = e.chain; chainBase = e.base; lockMask = e.lockMask; held = e.held;
        if (bank != nullptr && e.hasSnd) { snd = e.snd; soundInit = true; publishKit(); }
        forceRebuild = true;
        lastStruct.clear();
    }
    holdRebuild (false);
    rollKind.store (2); rollCount.fetch_add (1);
    rebuildIfNeeded();
}

// ------------------------------------------------------------------------------------------------ CUSTOM note map (D39)

void SenseiProcessor::setCustomNote (int voice, int note)
{
    if (voice < 0 || voice >= sensei::kNumVoices) return;
    customNoteA[(size_t) voice].store (juce::jlimit (0, 127, note));
    if (noteMapIsCustom()) rebuildIfNeeded();
}

// ------------------------------------------------------------------------------------------------ sounds

void SenseiProcessor::publishKit()
{
    if (bank == nullptr) return;
    kit.publish (buildKit (*bank, snd.kit));
}

// style and TYPE parameters -> the sound selection, exactly what the prototype does on a style change (sounds re-roll in the same source) or a TYPE key
void SenseiProcessor::syncSounds()
{
    const int styleIdx = currentStyleIndex();
    if (styleIdx < 0) return;
    const int pt = (int) std::lround (apvts.getRawParameterValue ("type")->load()) - 1;   // -1 = ANY
    int want = -1;
    if (pt >= 0 && pt < 13) want = bank->typeIndex (kTypeNames[pt]);
    if (! soundInit)
    {
        snd = sensei::sound::State();
        snd.style = styleIdx;
        snd.type = want >= 0 && bank->offers (styleIdx, want) ? want : -1;
        bank->opGenerate (snd, (uint32_t) std::lround (apvts.getRawParameterValue ("seed")->load()));
        soundInit = true;
        publishKit();
        return;
    }
    bool changed = false;
    if (styleIdx != snd.style) { bank->opSetStyle (snd, styleIdx); changed = true; }
    if (want != snd.type && bank->offers (snd.style, want)) { bank->opSetType (snd, want); changed = true; }
    if (changed) publishKit();
}

SenseiProcessor::SoundInfo SenseiProcessor::soundInfo() const
{
    SoundInfo i;
    std::lock_guard<std::mutex> l (mx);
    if (bank == nullptr || ! soundInit) return i;
    i.ready = true; i.src = snd.src; i.srcName = bank->label (snd.src); i.srcLock = snd.srcLock; i.type = snd.type; i.kit = snd.kit; i.borrowed = snd.borrowed;
    i.any = snd.anyV; i.rowLock = snd.sLock; i.sseed = snd.sseed;
    for (int v = 0; v < sensei::kNumVoices; ++v)
        if (snd.kit[(size_t) v] >= 0)
        {
            const auto& s = bank->sounds()[(size_t) snd.kit[(size_t) v]];
            i.file[(size_t) v] = s.file; i.name[(size_t) v] = s.name; i.pack[(size_t) v] = s.pack;
        }
    return i;
}

std::string SenseiProcessor::soundStateText() const
{
    std::lock_guard<std::mutex> l (mx);
    if (bank == nullptr || ! soundInit) return {};
    auto ids = [] (const std::vector<int>& v, char sep) { std::string o; for (size_t k = 0; k < v.size(); ++k) { if (k) o += sep; o += std::to_string (v[k]); } return v.empty() ? std::string ("-") : o; };
    std::string kitS, hist, any, bor, locks;
    for (int v = 0; v < sensei::kNumVoices; ++v)
    {
        if (v) { kitS += ','; hist += ','; }
        kitS += snd.kit[(size_t) v] < 0 ? std::string ("-") : std::to_string (snd.kit[(size_t) v]);
        hist += ids (snd.hist[(size_t) v], '|');
        if (snd.anyV[(size_t) v]) any += (any.empty() ? "" : ",") + std::string (sensei::sound::kVoiceNames[v]);
        if (snd.borrowed[(size_t) v]) bor += (bor.empty() ? "" : ",") + std::string (sensei::sound::kVoiceNames[v]);
    }
    for (int r = 0; r < sensei::sound::kRows; ++r) locks += snd.sLock[(size_t) r] ? '1' : '0';
    std::string type = snd.type < 0 ? "ANY" : bank->typeNames()[(size_t) snd.type];
    for (auto& c : type) if (c == ' ') c = '~';
    return "st src=" + std::to_string (snd.src) + " srchist=" + ids (snd.srcHist, ',') + " lock=" + (snd.srcLock ? "1" : "0") + " type=" + type + " style=" + bank->styles()[(size_t) snd.style].key
         + " sseed=" + std::to_string (snd.sseed) + " kit=" + kitS + " hist=" + hist + " any=" + (any.empty() ? "-" : any) + " borrowed=" + (bor.empty() ? "-" : bor) + " locks=" + locks;
}

int SenseiProcessor::rowVoice (int row) const
{
    const auto& vs = sensei::sound::rowVoices (row);
    if (vs.size() < 2) return vs[0];
    if (selOverride[(size_t) row] >= 0 && selOverride[(size_t) row] < (int) vs.size()) return vs[(size_t) selOverride[(size_t) row]];
    int cnt[sensei::kNumVoices] = {};
    if (auto* c = getCompiled()) for (const auto& e : c->pattern.events) ++cnt[e.voice];
    int best = vs[0];
    for (int v : vs) if (cnt[v] > cnt[best]) best = v;
    return best;
}

void SenseiProcessor::soundsSeeded (uint32_t seed)
{
    if (bank == nullptr) return;
    historyTouch();
    { std::lock_guard<std::mutex> l (mx); syncSounds(); bank->opSounds (snd, seed); publishKit(); }
    historyPush();
}
void SenseiProcessor::soundsNow()
{
    juce::Random rnd;
    soundsSeeded ((uint32_t) rnd.nextInt() ^ (uint32_t) juce::Time::getHighResolutionTicks());
}
void SenseiProcessor::pickSourceSeeded (int srcIndex, uint32_t seed)
{
    if (bank == nullptr) return;
    { std::lock_guard<std::mutex> l (mx); syncSounds(); bank->opPickSource (snd, srcIndex, seed); publishKit(); }
}
void SenseiProcessor::pickSource (int srcIndex)
{
    juce::Random rnd;
    pickSourceSeeded (srcIndex, (uint32_t) rnd.nextInt() ^ (uint32_t) juce::Time::getHighResolutionTicks());
}
void SenseiProcessor::setSourceLock (bool on)
{
    std::lock_guard<std::mutex> l (mx);
    if (soundInit) snd.srcLock = on;
}
void SenseiProcessor::setSoundLock (int row, bool on)
{
    std::lock_guard<std::mutex> l (mx);
    if (soundInit && row >= 0 && row < sensei::sound::kRows) snd.sLock[(size_t) row] = on;
}
void SenseiProcessor::stepSound (int voice, int dir)
{
    if (bank == nullptr || voice < 0 || voice >= sensei::kNumVoices) return;
    std::lock_guard<std::mutex> l (mx);
    if (soundInit && bank->stepSound (snd, voice, dir)) publishKit();
}
void SenseiProcessor::testResetSounds()
{
    if (bank == nullptr) return;
    std::lock_guard<std::mutex> l (mx);
    snd = sensei::sound::State();
    snd.style = currentStyleIndex();
    soundInit = true;
    publishKit();
}
void SenseiProcessor::testSetType (int bankType)
{
    if (bank == nullptr) return;
    std::lock_guard<std::mutex> l (mx);
    bank->opSetType (snd, bankType);
    publishKit();
}
void SenseiProcessor::setParam (const char* id, double real)
{
    auto* p = apvts.getParameter (id);
    p->beginChangeGesture();
    p->setValueNotifyingHost (p->convertTo0to1 ((float) real));
    p->endChangeGesture();
}

sensei_plugin::DnaInfo SenseiProcessor::dnaInfo() const
{
    if (auto* c = bus.get()) return c->dna;
    const auto d = currentDna();
    DnaInfo i; i.swing = d.swing; i.tempoMin = d.tempoMin; i.tempoMax = d.tempoMax; i.tempoDef = d.tempoDef;
    return i;
}

sensei::Dna SenseiProcessor::currentDna() const
{
    return dnaFor ((int) std::lround (apvts.getRawParameterValue ("genre")->load()), (double) apvts.getRawParameterValue ("style")->load());
}

// GENERATE and PATTERN roll a tempo inside the style's range from the seed, unless the BPM lock is on or a host sets the tempo (JS patternCore)
void SenseiProcessor::rollBpm (uint32_t seed)
{
    if (hostMode() || bpmLocked()) return;
    const auto d = currentDna();
    const int tb = bpmRoll (d.tempoMin, d.tempoMax, d.tempoDef, seed);
    if (tb >= 0) setParam ("bpm", (double) tb);
}

// AUTO: GENERATE and PATTERN also move the knobs to fresh values near the style's own (JS autoSet: +-20 % on density, complexity, fill, energy; +-4 % swing)
void SenseiProcessor::autoKnobs()
{
    juce::Random rnd;
    auto around = [&] (double centre, double spread) { return centre + (rnd.nextDouble() * 2.0 - 1.0) * spread; };
    auto pct = [] (double v) { return juce::jlimit (0.0, 100.0, std::floor (v + 0.5)) / 100.0; };
    setParam ("density", pct (around (50, 20)));
    setParam ("complexity", pct (around (50, 20)));
    setParam ("fill", pct (around (50, 20)));
    setParam ("energy", pct (around (75, 20)));
    const auto info = dnaInfo();
    const double d = juce::jlimit (50.0, 75.0, std::floor (info.swing + 0.5));
    setParam ("swing", swingPctToEngine (juce::jlimit (50.0, 75.0, std::floor (around (d, 4) + 0.5)), info.swing));
}

void SenseiProcessor::patternSeeded (int seed)
{
    historyTouch();
    { std::lock_guard<std::mutex> l (mx); chain.clear(); }
    seed = juce::jlimit (1, 999999, seed);
    setParam ("seed", seed);
    rollBpm ((uint32_t) seed);
    rebuildIfNeeded();
    rollKind.store (1); rollCount.fetch_add (1);
    historyPush();
}

void SenseiProcessor::patternNew()
{
    juce::Random rnd;
    if (autoOn()) autoKnobs();
    patternSeeded (1 + rnd.nextInt (999999));
}

void SenseiProcessor::generateSeeded (int seed)
{
    historyTouch();
    { std::lock_guard<std::mutex> l (mx); chain.clear(); }
    setParam ("seed", juce::jlimit (1, 999999, seed));
    rollBpm ((uint32_t) juce::jlimit (1, 999999, seed));
    if (bank != nullptr)
    {
        std::lock_guard<std::mutex> l (mx);
        syncSounds();
        bank->opGenerate (snd, (uint32_t) juce::jlimit (1, 999999, seed));
        publishKit();
    }
    rebuildIfNeeded();
    rollKind.store (1); rollCount.fetch_add (1);
    historyPush();
}

void SenseiProcessor::generateNew()
{
    juce::Random rnd;
    if (autoOn()) autoKnobs();
    generateSeeded (1 + rnd.nextInt (999999));
}

void SenseiProcessor::mutateNow()
{
    historyTouch();
    {
        std::lock_guard<std::mutex> l (mx);
        adoptLocked();
        const Recipe r = readRecipe();
        if (chain.empty()) chainBase = r.live; else chain.back().k = r.live;
        Recipe::Step s;
        uint32_t z = r.seed * 2654435761u + (uint32_t) (chain.size() + 1) * 40503u;
        z ^= z >> 15; z *= 2246822519u; z ^= z >> 13;
        s.seed = 1 + z % 999999u;
        s.amount = apvts.getRawParameterValue ("mutate")->load();
        chain.push_back (s);
        if (chain.size() > 200) { chain.erase (chain.begin()); }   // oldest step merges into the base (approximate, rare)
    }
    rebuildIfNeeded();
    rollKind.store (2); rollCount.fetch_add (1);
    historyPush();
}

// ------------------------------------------------------------------------------------------------ the panel's keys

int SenseiProcessor::rowSel (int row) const
{
    const int v = rowVoice (row);
    const auto& vs = sensei::sound::rowVoices (row);
    for (size_t k = 0; k < vs.size(); ++k) if (vs[k] == v) return (int) k;
    return 0;
}

void SenseiProcessor::cycleRowSel (int row)
{
    std::lock_guard<std::mutex> l (mx);
    const auto& vs = sensei::sound::rowVoices (row);
    if (vs.size() > 1) selOverride[(size_t) row] = (rowSel (row) + 1) % (int) vs.size();
}

static std::string packTitleOf (const std::string& p)
{
    std::string o = p.rfind ("ru8:", 0) == 0 ? "RU-8 " + p.substr (4) : p;
    for (auto& c : o) c = (char) std::toupper ((unsigned char) c);
    return o;
}

SenseiProcessor::SoundLabel SenseiProcessor::soundLabel (int row) const
{
    static const char* const rowNames[sensei::sound::kRows] = { "KICK", "SNARE", "CLAP", "HAT CLOSED", "HAT OPEN", "PERC", "TOM", "CYMBAL" };
    SoundLabel L;
    std::lock_guard<std::mutex> l (mx);
    if (bank == nullptr || ! soundInit) { L.text = "-"; L.help = std::string (rowNames[row]) + " - no sound bank"; return L; }
    const int v = rowVoice (row);
    const int id = snd.kit[(size_t) v];
    if (id < 0) { L.text = "-"; L.help = std::string (rowNames[row]) + " - this source has no sound for this voice"; return L; }
    const auto& x = bank->sounds()[(size_t) id];
    const auto& K = bank->sources()[(size_t) snd.src];
    const auto& pool = K.pools[(size_t) v];
    const auto it = std::find (pool.begin(), pool.end(), id);
    const bool inSrc = it != pool.end(), all = K.kind == sensei::sound::Kind::All;
    L.borrowed = ! inSrc && ! all;
    L.any = snd.type >= 0 && snd.anyV[(size_t) v];
    std::string nm = x.name;
    bool noName = (! K.kitId.empty() && x.name == K.kitId) || (! K.kitName.empty() && x.name == K.kitName);
    if (x.pack.rfind ("ru8:", 0) == 0)   // RU-8 names are the kit's name plus two letters: the file's own word is the name ("Tick", "MetalDrum"); "Kick", "Snare2" ... are no name
    {
        std::string w = x.file.substr (x.file.find_last_of ('/') + 1);
        if (w.size() > 4 && w.compare (w.size() - 4, 4, ".wav") == 0) w.resize (w.size() - 4);
        size_t d = 0; while (d < w.size() && std::isdigit ((unsigned char) w[d])) ++d;
        if (d > 0 && d < w.size() && w[d] == '_') w = w.substr (d + 1);
        std::string lw = w; for (auto& c : lw) c = (char) std::tolower ((unsigned char) c);
        size_t e = lw.size(); while (e > 0 && std::isdigit ((unsigned char) lw[e - 1])) --e;
        static const char* const generic[] = { "kick", "snare", "clap", "rim", "closedhat", "openhat", "ride", "crash", "shaker", "hightom", "lowtom", "midtom", "hat" };
        bool isGeneric = false; for (auto* g : generic) if (lw.substr (0, e) == g) isGeneric = true;
        if (isGeneric) noName = true;
        else
        {
            std::string o;
            for (size_t k = 0; k < w.size(); ++k)
            {
                if (k > 0 && std::islower ((unsigned char) w[k - 1]) && std::isupper ((unsigned char) w[k])) o += ' ';
                o += (char) std::toupper ((unsigned char) w[k]);
            }
            nm = o;
        }
    }
    if (noName)
    {
        std::vector<int> grp;
        if (L.borrowed || all)
        {
            const std::string key = x.pack + "|" + std::to_string (x.voice);
            auto f = variants.find (key);
            if (f == variants.end())
            {
                std::vector<int> g;
                for (size_t i = 0; i < bank->sounds().size(); ++i) if (bank->sounds()[i].pack == x.pack && bank->sounds()[i].voice == x.voice) g.push_back ((int) i);
                f = variants.emplace (key, std::move (g)).first;
            }
            grp = f->second;
        }
        else grp = pool;
        const auto gi = std::find (grp.begin(), grp.end(), id);
        const int k = gi == grp.end() ? 0 : (int) (gi - grp.begin());
        nm = grp.size() > 1 ? std::to_string (k + 1) + " / " + std::to_string (grp.size()) : "";
    }
    L.text = (L.any ? "any:" : "") + nm;
    if (L.borrowed || all) L.from = "from " + packTitleOf (x.pack);
    const auto& vs = sensei::sound::rowVoices (row);
    std::string vn = sensei::sound::kVoiceNames[v]; for (auto& c : vn) if (c == '_') c = ' ';
    L.help = std::string (rowNames[row]) + (vs.size() > 1 ? " (" + vn + ")" : "") + " sound: " + x.base + " from " + packTitleOf (x.pack)
           + (L.borrowed ? " (borrowed: " + K.name + " has no " + vn + ")" : "") + (L.any ? " (no " + bank->typeNames()[(size_t) snd.type] + " sound for this voice in the pool: any sound)" : "")
           + (it != pool.end() ? " - " + std::to_string (it - pool.begin() + 1) + " of " + std::to_string (pool.size()) : "")
           + ". Click: next sound, shift-click: previous";
    return L;
}

std::string SenseiProcessor::kitNameText() const
{
    std::lock_guard<std::mutex> l (mx);
    if (bank == nullptr || ! soundInit) return {};
    const auto& K = bank->sources()[(size_t) snd.src];
    return K.kitName.empty() ? K.name : K.kitName;
}

bool SenseiProcessor::rowLocked (int row) const { std::lock_guard<std::mutex> l (mx); return (lockMask >> row) & 1u; }

void SenseiProcessor::setRowLock (int row, bool on)
{
    std::lock_guard<std::mutex> l (mx);
    if (row < 0 || row >= sensei::sound::kRows) return;
    adoptLocked();
    if (on)
    {
        if (auto* c = bus.get()) held = std::make_shared<const sensei::Pattern> (c->pattern);
        lockMask |= 1u << row;
    }
    else
    {
        lockMask &= ~(1u << row);
        if (lockMask == 0) held.reset();
    }
}

void SenseiProcessor::setMute (int row, bool on) { const unsigned b = 1u << row; if (on) muteMask.fetch_or (b); else muteMask.fetch_and (~b); }
void SenseiProcessor::setSolo (int row, bool on) { const unsigned b = 1u << row; if (on) soloMask.fetch_or (b); else soloMask.fetch_and (~b); }
void SenseiProcessor::soloOnly (int row) { soloMask.store (1u << row); }
bool SenseiProcessor::audibleRow (int row) const
{
    const unsigned so = soloMask.load();
    return ! ((muteMask.load() >> row) & 1u) && (so == 0 || ((so >> row) & 1u));
}

void SenseiProcessor::audition (int voice, int velocity)
{
    const unsigned w = audW.load();
    auto& a = audQ[w % audQ.size()];
    a.vel.store (juce::jlimit (1, 127, velocity));
    a.voice.store (voice);
    audW.store (w + 1);
}

// lamp editing (D28, JS editHit): click = add / remove a hit, drag = velocity, shift-click = ghost. The row's pattern lock goes on; the edit lives in `held`
bool SenseiProcessor::editHit (int row, int idx, Edit op, int vel)
{
    int auditionVoice = -1, auditionVel = 0;
    {
        std::lock_guard<std::mutex> l (mx);
        adoptLocked();
        auto* c = bus.get();
        if (c == nullptr || row < 0 || row >= sensei::sound::kRows) return false;
        sensei::Pattern pat = c->pattern;
        const int sp = pat.stepsPerBar;
        if (idx < 0 || idx >= pat.bars * sp) return false;
        const double st = (double) pat.barTicks / (double) sp;
        const int bar = idx / sp, step = idx % sp;
        auto here = [&] (const sensei::Event& e) { return rowOfVoice[(size_t) e.voice] == row && e.bar * sp + e.step == idx; };
        const bool has = std::any_of (pat.events.begin(), pat.events.end(), here);
        auto sortEv = [&] { std::stable_sort (pat.events.begin(), pat.events.end(), [] (const sensei::Event& a, const sensei::Event& b) { return a.tick < b.tick; }); };
        if (op == Edit::Velocity)
        {
            if (! has) return false;
            for (auto& e : pat.events) if (here (e)) e.velocity = vel;
        }
        else if (op == Edit::Remove)
        {
            if (! has) return false;
            pat.events.erase (std::remove_if (pat.events.begin(), pat.events.end(), here), pat.events.end());
        }
        else
        {
            if (op == Edit::Ghost && has)
            {
                const bool ghost = std::any_of (pat.events.begin(), pat.events.end(), [&] (const sensei::Event& e) { return here (e) && e.kind == 'g'; });
                for (auto& e : pat.events) if (here (e)) { e.kind = ghost ? 'n' : 'g'; e.velocity = ghost ? 90 : 38; }
            }
            else
            {
                if (has) return false;
                const int v = sensei::sound::rowVoices (row)[(size_t) rowSel (row)];
                std::vector<int> durs;
                for (const auto& e : pat.events) if (e.voice == v) durs.push_back (e.durationTicks);
                std::sort (durs.begin(), durs.end());
                const int dur = durs.empty() ? std::max (1, (int) std::floor (st / 2 + 0.5)) : durs[durs.size() >> 1];
                const int tick = (int) std::floor ((double) bar * pat.barTicks + step * st + 0.5);
                const bool ghost = op == Edit::Ghost;
                sensei::Event e;
                e.voice = v; e.bar = bar; e.step = step; e.tick = tick;
                e.velocity = ghost ? 38 : (vel > 0 ? vel : 100);
                e.durationTicks = std::min (dur, std::max (1, (bar + 1) * pat.barTicks - tick));
                e.kind = ghost ? 'g' : 'n';
                pat.events.push_back (e);
                auditionVoice = v; auditionVel = e.velocity;
            }
        }
        sortEv();
        lockMask |= 1u << row;
        held = std::make_shared<const sensei::Pattern> (pat);
        bus.publish (compile (pat, currentNoteMap(), c->label, c->dna));
        selOverride.fill (-1);
    }
    if (auditionVoice >= 0) audition (auditionVoice, auditionVel);
    return true;
}

int SenseiProcessor::genreIndex() const { return juce::jlimit (0, sensei::genreCount() - 1, (int) std::lround (apvts.getRawParameterValue ("genre")->load())); }
double SenseiProcessor::stylePos() const
{
    const int n = sensei::genreStyleCount (genreIndex());
    return juce::jlimit (0.0, 1.0, (double) apvts.getRawParameterValue ("style")->load()) * (double) (n - 1);
}

void SenseiProcessor::commitStyle (int genre, double pos)
{
    genre = juce::jlimit (0, sensei::genreCount() - 1, genre);
    const int n = sensei::genreStyleCount (genre);
    pos = juce::jlimit (0.0, (double) (n - 1), pos);
    historyTouch();
    holdRebuild (true);
    if (genre != genreIndex()) setParam ("genre", genre);
    const double p01 = n > 1 ? pos / (double) (n - 1) : 0.0;
    setParam ("style", p01);
    if (! hostMode() && ! bpmLocked()) setParam ("bpm", std::floor (dnaFor (genre, p01).tempoDef + 0.5));
    setParam ("swing", 0.5);   // the style's own swing
    holdRebuild (false);
    rebuildIfNeeded();
    rollKind.store (1); rollCount.fetch_add (1);
    historyPush();
}

int SenseiProcessor::bpmShown() const
{
    return hostMode() ? (int) std::lround (hostBpmSeen.load()) : (int) std::lround (apvts.getRawParameterValue ("bpm")->load());
}
void SenseiProcessor::setBpmByHand (int bpm)
{
    if (hostMode()) return;
    setParam ("bpmlock", 1.0);
    setParam ("bpm", juce::jlimit (40, 220, bpm));
}
void SenseiProcessor::setBpmLock (bool on) { if (! hostMode()) setParam ("bpmlock", on ? 1.0 : 0.0); }
void SenseiProcessor::resetBpm()
{
    if (hostMode()) return;
    setParam ("bpmlock", 0.0);
    setParam ("bpm", std::floor (dnaInfo().tempoDef + 0.5));
}
uint32_t SenseiProcessor::shownSeed() const
{
    std::lock_guard<std::mutex> l (mx);
    return chain.empty() ? (uint32_t) std::lround (apvts.getRawParameterValue ("seed")->load()) : chain.back().seed;
}

// ------------------------------------------------------------------------------------------------ state

namespace
{
juce::String knobsToString (const Knobs& k)
{
    return juce::String (k.density, 6) + "," + juce::String (k.complexity, 6) + "," + juce::String (k.swing, 6) + "," + juce::String (k.humanize, 6) + ","
         + juce::String (k.fill, 6) + "," + juce::String (k.energy, 6);
}
Knobs knobsFromString (const juce::String& s)
{
    juce::StringArray t = juce::StringArray::fromTokens (s, ",", "");
    Knobs k;
    if (t.size() == 6) k = { t[0].getDoubleValue(), t[1].getDoubleValue(), t[2].getDoubleValue(), t[3].getDoubleValue(), t[4].getDoubleValue(), t[5].getDoubleValue() };
    return k;
}
juce::String chainToString (const std::vector<Recipe::Step>& chain)
{
    juce::String c;
    for (auto& s : chain)
        c << (int) s.seed << ":" << juce::String (s.amount, 6) << ":" << knobsToString (s.k) << ":" << juce::String::charToString ((juce::juce_wchar) s.kind) << ":" << s.bar << ":" << (int) s.lockMask << ";";
    return c;
}
std::vector<Recipe::Step> chainFromString (const juce::String& str)
{
    std::vector<Recipe::Step> out;
    for (auto& e : juce::StringArray::fromTokens (str, ";", ""))
    {
        auto f = juce::StringArray::fromTokens (e, ":", "");
        if (f.size() != 3 && f.size() != 6) continue;
        Recipe::Step s;
        s.seed = (uint32_t) f[0].getIntValue(); s.amount = f[1].getDoubleValue(); s.k = knobsFromString (f[2]);
        if (f.size() == 6) { s.kind = f[3] == "e" ? 'e' : 'm'; s.bar = f[4].getIntValue(); s.lockMask = (unsigned) f[5].getIntValue() & 0xffu; }
        out.push_back (s);
    }
    return out;
}
void writeHeld (juce::XmlElement& x, const std::shared_ptr<const sensei::Pattern>& held, unsigned lockMask, const std::array<int, sensei::kNumVoices>& rowOfVoice)
{
    x.setAttribute ("plock", (int) lockMask);
    if (held != nullptr && lockMask != 0)
    {
        x.setAttribute ("heldgrid", juce::String (held->bars) + "," + juce::String (held->stepsPerBar) + "," + juce::String (held->barTicks));
        juce::String ev;
        for (const auto& e : held->events)
            if (((lockMask >> rowOfVoice[(size_t) e.voice]) & 1u))
                ev << e.voice << ":" << e.bar << ":" << e.step << ":" << e.tick << ":" << e.velocity << ":" << e.durationTicks << ":" << juce::String::charToString ((juce::juce_wchar) e.kind) << ";";
        x.setAttribute ("heldev", ev);
    }
}
std::shared_ptr<const sensei::Pattern> readHeld (const juce::XmlElement& x, unsigned& lockMask)
{
    lockMask = (unsigned) x.getIntAttribute ("plock") & 0xffu;
    if (lockMask == 0) return nullptr;
    const auto grid = juce::StringArray::fromTokens (x.getStringAttribute ("heldgrid"), ",", "");
    if (grid.size() != 3) { lockMask = 0; return nullptr; }
    auto hp = std::make_shared<sensei::Pattern>();
    hp->bars = grid[0].getIntValue(); hp->stepsPerBar = grid[1].getIntValue(); hp->barTicks = grid[2].getIntValue();
    for (auto& e : juce::StringArray::fromTokens (x.getStringAttribute ("heldev"), ";", ""))
    {
        const auto f = juce::StringArray::fromTokens (e, ":", "");
        if (f.size() != 7) continue;
        sensei::Event ev;
        ev.voice = f[0].getIntValue(); ev.bar = f[1].getIntValue(); ev.step = f[2].getIntValue(); ev.tick = f[3].getIntValue();
        ev.velocity = f[4].getIntValue(); ev.durationTicks = f[5].getIntValue(); ev.kind = (char) f[6][0];
        if (ev.voice >= 0 && ev.voice < sensei::kNumVoices) hp->events.push_back (ev);
    }
    return hp;
}
}

void SenseiProcessor::writeSnd (const sensei::sound::State& st, juce::XmlElement& xml) const
{
    auto file = [this] (int id) { return id < 0 ? juce::String ("-") : juce::String (bank->sounds()[(size_t) id].file); };
    juce::String kitS, histS, srcHist, rows, bor;
    for (int v = 0; v < sensei::kNumVoices; ++v)
    {
        if (v) { kitS << ","; histS << ","; }
        kitS << file (st.kit[(size_t) v]);
        if (st.hist[(size_t) v].empty()) histS << "-";
        for (size_t k = 0; k < st.hist[(size_t) v].size(); ++k) histS << (k ? "|" : "") << file (st.hist[(size_t) v][k]);
        bor << (st.borrowed[(size_t) v] ? "1" : "0");
    }
    for (size_t k = 0; k < st.srcHist.size(); ++k) srcHist << (k ? "," : "") << juce::String (bank->sources()[(size_t) st.srcHist[k]].id);
    for (int r = 0; r < sensei::sound::kRows; ++r) rows << (st.sLock[(size_t) r] ? "1" : "0");
    xml.setAttribute ("snd", 1);
    xml.setAttribute ("sndsrc", juce::String (bank->sources()[(size_t) st.src].id));
    xml.setAttribute ("sndlock", st.srcLock ? 1 : 0);
    xml.setAttribute ("sndseed", juce::String ((juce::int64) st.sseed));
    xml.setAttribute ("sndkit", kitS);
    xml.setAttribute ("sndhist", histS);
    xml.setAttribute ("sndsrchist", srcHist);
    xml.setAttribute ("sndrows", rows);
    xml.setAttribute ("sndborrowed", bor);
}

// the saved selection comes back exactly: the same kit files, locks, source and pick history; style / TYPE are given
bool SenseiProcessor::readSnd (const juce::XmlElement& xml, int styleIdx, int typeParam, sensei::sound::State& st) const
{
    if (bank == nullptr || xml.getIntAttribute ("snd") != 1) return false;
    bool ok = true;
    st = sensei::sound::State();
    st.style = styleIdx;
    const int pt = typeParam - 1;
    st.type = pt >= 0 && pt < 13 ? bank->typeIndex (kTypeNames[pt]) : -1;
    if (st.style < 0 || (st.type >= 0 && ! bank->offers (st.style, st.type))) st.type = -1;
    st.src = bank->sourceIndex (xml.getStringAttribute ("sndsrc").toStdString());
    ok = ok && st.src >= 0;
    st.srcLock = xml.getIntAttribute ("sndlock") != 0;
    st.sseed = (uint32_t) xml.getStringAttribute ("sndseed").getLargeIntValue();
    st.srcHist.clear();
    for (auto& t : juce::StringArray::fromTokens (xml.getStringAttribute ("sndsrchist"), ",", ""))
    {
        const int i = bank->sourceIndex (t.toStdString());
        if (i >= 0) st.srcHist.push_back (i);
    }
    if (st.srcHist.empty()) st.srcHist.push_back (0);
    const auto kits = juce::StringArray::fromTokens (xml.getStringAttribute ("sndkit"), ",", "");
    const auto hists = juce::StringArray::fromTokens (xml.getStringAttribute ("sndhist"), ",", "");
    const auto bor = xml.getStringAttribute ("sndborrowed"), rows = xml.getStringAttribute ("sndrows");
    ok = ok && kits.size() == sensei::kNumVoices && hists.size() == sensei::kNumVoices;
    for (int v = 0; ok && v < sensei::kNumVoices; ++v)
    {
        if (kits[v] != "-") { st.kit[(size_t) v] = bank->soundIndexByFile (kits[v].toStdString()); ok = ok && st.kit[(size_t) v] >= 0; }
        if (hists[v] != "-")
            for (auto& f : juce::StringArray::fromTokens (hists[v], "|", ""))
            {
                const int id = bank->soundIndexByFile (f.toStdString());
                if (id >= 0) st.hist[(size_t) v].push_back (id);
            }
        st.borrowed[(size_t) v] = bor.length() > v && bor[v] == '1';
    }
    for (int r = 0; r < sensei::sound::kRows; ++r) st.sLock[(size_t) r] = rows.length() > r && rows[r] == '1';
    if (ok) bank->resetFall (st);
    return ok;
}

void SenseiProcessor::getStateInformation (juce::MemoryBlock& dest)
{
    std::lock_guard<std::mutex> l (mx);
    auto st = apvts.copyState();
    if (auto xml = st.createXml())
    {
        while (auto* old = xml->getChildByName ("HIST")) xml->removeChildElement (old, true);
        if (bank != nullptr && soundInit) writeSnd (snd, *xml);
        xml->setAttribute ("engine", sensei::kEngineVersion);
        xml->setAttribute ("mute", (int) muteMask.load());
        xml->setAttribute ("solo", (int) soloMask.load());
        writeHeld (*xml, held, lockMask, rowOfVoice);
        xml->setAttribute ("chain", chainToString (chain));
        xml->setAttribute ("base", knobsToString (chainBase));
        {
            juce::String cm;
            for (int v = 0; v < sensei::kNumVoices; ++v) cm << (v ? "," : "") << customNoteA[(size_t) v].load();
            xml->setAttribute ("custom", cm);
        }
        // HISTORY: the last 32 rolls (the entry on show is brought up to date first)
        if (! hist.empty())
        {
            auto* hx = xml->createNewChildElement ("HIST");
            hx->setAttribute ("i", histI);
            for (size_t k = 0; k < hist.size(); ++k)
            {
                const auto e = (int) k == histI ? snapshotNow() : hist[k];
                auto* ex = hx->createNewChildElement ("E");
                for (int q = 0; q < kHistParams; ++q) ex->setAttribute (juce::String ("p") + juce::String (q), (double) e.pv[(size_t) q]);
                ex->setAttribute ("chain", chainToString (e.chain));
                ex->setAttribute ("base", knobsToString (e.base));
                writeHeld (*ex, e.held, e.lockMask, rowOfVoice);
                if (bank != nullptr && e.hasSnd) writeSnd (e.snd, *ex);
            }
        }
        copyXmlToBinary (*xml, dest);
    }
}

void SenseiProcessor::setStateInformation (const void* data, int size)
{
    auto xml = getXmlFromBinary (data, size);
    if (xml == nullptr || ! xml->hasTagName (apvts.state.getType())) return;
    bool haveHist = false;
    {
        std::lock_guard<std::mutex> l (mx);
        chainBase = knobsFromString (xml->getStringAttribute ("base"));
        chain = chainFromString (xml->getStringAttribute ("chain"));
        apvts.replaceState (juce::ValueTree::fromXml (*xml));
        { auto h = apvts.state.getChildWithName ("HIST"); if (h.isValid()) apvts.state.removeChild (h, nullptr); }
        muteMask.store ((unsigned) xml->getIntAttribute ("mute"));
        soloMask.store ((unsigned) xml->getIntAttribute ("solo"));
        held = readHeld (*xml, lockMask);
        {
            const auto cm = juce::StringArray::fromTokens (xml->getStringAttribute ("custom"), ",", "");
            const auto gm = sensei::noteMap (sensei::NOTEMAP_GM);
            for (int v = 0; v < sensei::kNumVoices; ++v)
                customNoteA[(size_t) v].store (cm.size() == sensei::kNumVoices ? juce::jlimit (0, 127, cm[v].getIntValue()) : gm.note[(size_t) v]);
        }
        selOverride.fill (-1);
        forceRebuild = true;
        lastStruct.clear();
        soundInit = false;
        if (bank != nullptr && xml->getIntAttribute ("snd") == 1)
        {
            sensei::sound::State st;
            if (readSnd (*xml, currentStyleIndex(), (int) std::lround (apvts.getRawParameterValue ("type")->load()), st))
            {
                snd = st;
                soundInit = true;
                publishKit();
            }
        }
        hist.clear(); histI = -1;
        if (auto* hx = xml->getChildByName ("HIST"))
        {
            for (auto* ex : hx->getChildIterator())
            {
                HistEntry e;
                for (int q = 0; q < kHistParams; ++q) e.pv[(size_t) q] = (float) ex->getDoubleAttribute (juce::String ("p") + juce::String (q));
                e.chain = chainFromString (ex->getStringAttribute ("chain"));
                e.base = knobsFromString (ex->getStringAttribute ("base"));
                e.held = readHeld (*ex, e.lockMask);
                if (bank != nullptr && ex->getIntAttribute ("snd") == 1)
                    e.hasSnd = readSnd (*ex, styleIndexFor ((int) std::lround (e.pv[0]), (double) e.pv[1]), (int) std::lround (e.pv[2]), e.snd);
                hist.push_back (e);
            }
            haveHist = ! hist.empty();
            histI = haveHist ? juce::jlimit (0, (int) hist.size() - 1, hx->getIntAttribute ("i", (int) hist.size() - 1)) : -1;
        }
    }
    rebuildIfNeeded();
    if (! haveHist) historyPush();
}

juce::AudioProcessorEditor* SenseiProcessor::createEditor() { return new SenseiEditor (*this); }

// ------------------------------------------------------------------------------------------------ audio

void SenseiProcessor::flushActive (juce::MidiBuffer& out, int offset)
{
    // the note-on / note-off bookkeeping is by MIDI note; every note still down gets its note-off
    for (int n = 0; n < 128; ++n)
        while (active[(size_t) n] > 0)
        {
            out.addEvent (juce::MidiMessage::noteOff (kMidiChannel, n), offset);
            --active[(size_t) n];
        }
}

void SenseiProcessor::trigger (int voice, int vel, int offset)
{
    if (numTrigs < kMaxTrig) trigs[(size_t) numTrigs++] = { offset, voice, vel };
}

void SenseiProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;
    const int n = buffer.getNumSamples();
    numTrigs = 0;
    scratch.clear();

    // transport: the host's, or the standalone's own
    bool playing = false, haveHost = false;
    double ppq = 0, bpm = 120.0;
    if (wrapperType != wrapperType_Standalone)
        if (auto* ph = getPlayHead())
            if (auto pos = ph->getPosition())
            {
                haveHost = true;
                bpm = pos->getBpm().orFallback (120.0);
                playing = pos->getIsPlaying() && pos->getPpqPosition().hasValue();
                ppq = pos->getPpqPosition().orFallback (0.0);
            }
    if (! haveHost)
    {
        bpm = (double) apvts.getRawParameterValue ("bpm")->load();
        playing = internalPlaying.load();
        if (playing && ! wasInternalPlaying) internalPpq = 0;
        wasInternalPlaying = playing;
        ppq = internalPpq;
    }
    hostBpmSeen.store (haveHost ? bpm : 0.0);
    const unsigned muteNow = muteMask.load(), soloNow = soloMask.load();
    auto audible = [&] (int voice) { const int r = rowOfVoice[(size_t) voice]; return ! ((muteNow >> r) & 1u) && (soloNow == 0 || ((soloNow >> r) & 1u)); };
    if (! (bpm > 0)) bpm = 120.0;
    const double spq = sr * 60.0 / bpm;   // samples per quarter note

    // incoming MIDI plays the sounds too (on the notes of the current map)
    const auto map = currentNoteMap();
    for (const auto m : midi)
    {
        const auto msg = m.getMessage();
        if (msg.isNoteOn())
            for (int v = 0; v < sensei::kNumVoices; ++v)
                if (map.note[(size_t) v] == msg.getNoteNumber()) { trigger (v, msg.getVelocity(), m.samplePosition); break; }
    }
#if ! JucePlugin_IsMidiEffect
    midi.clear();   // an instrument consumes its input; the MIDI effect passes it through
#endif

    // the pattern: the bus's, or the EVOLVE candidate this thread swapped in at a bar line (the message thread adopts it a moment later)
    {
        const Compiled* g = bus.get();
        if (g != lastBusPtr) { audioC = g; lastBusPtr = g; }
    }
    const Compiled* c = audioC;
    const bool evoOn = evolveParam->load() > 0.5f;
    const bool started = playing && ! wasPlaying;
    if (started || (evoOn && ! evoWasOn)) { evoCount = 0; evoCountA.store (0); }
    evoWasOn = evoOn;

    // bar lines (EVOLVE counts them: every 4th one swaps in the prepared pattern, sample-accurate)
    int swapOff = -1;
    if (playing && c != nullptr && c->pattern.barTicks > 0)
    {
        const double barQ = (double) c->pattern.barTicks / (double) sensei::kPPQ;
        if (started) lastBarIdx = (long) std::floor (ppq / barQ + 1e-9);
        const double kbar = std::ceil (ppq / barQ - 1e-9);
        const int off = eventSample (kbar * barQ - ppq, spq);
        if (off >= 0 && off < n)
        {
            const long bi = (long) kbar;
            if (wasPlaying && bi == lastBarIdx + 1)
            {
                ++evoCount; evoCountA.store (evoCount);
                if (evoOn && evoCount % 4 == 0) swapOff = off;
            }
            lastBarIdx = bi;
        }
    }

    auto scheduleRange = [&] (const Compiled* cc, int s0, int s1)
    {
        const double L = cc->loopQuarters;
        const double ppq0 = ppq + (double) s0 / spq;
        const long kLast = (long) std::floor ((ppq + (double) s1 / spq) / L);
        for (long k = (long) std::floor (ppq0 / L) - 1; k <= kLast; ++k)
        {
            const double base = (double) k * L, lo = ppq0 - base - 1.0 / spq - 1e-9;
            auto it = std::lower_bound (cc->evs.begin(), cc->evs.end(), lo, [] (const Ev& e, double v) { return e.pos < v; });
            for (; it != cc->evs.end(); ++it)
            {
                const int off = eventSample (base + it->pos - ppq, spq);
                if (off >= s1) break;
                if (off < s0) continue;
                if (it->on)
                {
                    if (! audible (it->voice)) continue;   // muted (or not soloed): neither sound nor MIDI
                    scratch.addEvent (juce::MidiMessage::noteOn (kMidiChannel, it->note, (juce::uint8) it->vel), off);
                    ++active[(size_t) it->note];
                    trigger (it->voice, it->vel, off);
                }
                else if (active[(size_t) it->note] > 0)
                {
                    scratch.addEvent (juce::MidiMessage::noteOff (kMidiChannel, it->note), off);
                    --active[(size_t) it->note];
                }
            }
        }
    };

    if (playing && c != nullptr && c->loopQuarters > 0 && ! c->evs.empty())
    {
        if (wasPlaying && std::abs (ppq - expectedPpq) > 0.01) flushActive (scratch, 0);   // a jump of the host transport
        scheduleRange (c, 0, swapOff >= 0 ? swapOff : n);
        if (swapOff >= 0)
        {
            if (const Compiled* nx = bus.takeCandidate (c))
            {
                flushActive (scratch, swapOff);   // a note of the old pattern still down ends at the bar line
                audioC = nx; c = nx;
            }
            scheduleRange (c, swapOff, n);
        }
        expectedPpq = ppq + (double) n / spq;
        playQuarter.store (std::fmod (ppq, c->loopQuarters));
    }
    else if (wasPlaying)
    {
        flushActive (scratch, 0);
        playQuarter.store (-1.0);
    }
    else playQuarter.store (-1.0);
    wasPlaying = playing && c != nullptr;
    audioPlaying.store (wasPlaying);
    if (! haveHost && playing) internalPpq += (double) n / spq;

    for (const auto m : scratch) midi.addEvent (m.getMessage(), m.samplePosition);

    // one-shot auditions from the panel (a new hit on a lamp, a stepped sound)
    for (unsigned w = audW.load(); audR != w; ++audR)
    {
        auto& a = audQ[audR % audQ.size()];
        const int v = a.voice.load();
        if (v >= 0 && v < sensei::kNumVoices) trigger (v, a.vel.load(), 0);
    }

    // sound: 13 one-shot voices playing the kit the sound system chose (level table gain per sound, velocity curve of the prototype)
    if (getTotalNumOutputChannels() == 0) return;
    buffer.clear();
    const Kit* k = kit.get();
    if (k == nullptr) return;   // a swapped-out kit stays alive for 15 s (Handoff), so sounds still ringing finish

    std::stable_sort (trigs.begin(), trigs.begin() + numTrigs, [] (const Trig& a, const Trig& b) { return a.off < b.off; });
    const float level = juce::Decibels::decibelsToGain (apvts.getRawParameterValue ("level")->load());
    float* l = buffer.getWritePointer (0);
    float* r = buffer.getNumChannels() > 1 ? buffer.getWritePointer (1) : nullptr;
    int ti = 0, pos = 0, nact = 0;
    while (pos < n)
    {
        while (ti < numTrigs && trigs[(size_t) ti].off <= pos)
        {
            const auto& t = trigs[(size_t) ti++];
            const SoundData* ks = k->s[(size_t) t.voice].get();
            if (ks == nullptr || ks->data.empty()) continue;
            if (t.voice == sensei::HAT_CLOSED) vox[sensei::HAT_OPEN].on = false;   // choke
            auto& v = vox[(size_t) t.voice];
            v.s = ks; v.pos = 0; v.step = ks->sampleRate / sr;
            v.gain = velocityGain (t.vel) * k->gain[(size_t) t.voice] * (lvlParam[(size_t) rowOfVoice[(size_t) t.voice]]->load() / 80.0f); v.on = true;
        }
        const int end = ti < numTrigs ? juce::jmin (n, juce::jmax (pos + 1, trigs[(size_t) ti].off)) : n;
        for (auto& v : vox)
        {
            if (! v.on) continue;
            const auto& d = v.s->data;
            const double len = (double) d.size();
            for (int i = pos; i < end; ++i)
            {
                const long i0 = (long) v.pos;
                if (v.pos >= len - 1) { v.on = false; break; }
                const float fr = (float) (v.pos - (double) i0);
                const float s = (d[(size_t) i0] + (d[(size_t) i0 + 1] - d[(size_t) i0]) * fr) * v.gain * level;
                l[i] += s;
                if (r != nullptr) r[i] += s;
                v.pos += v.step;
            }
        }
        pos = end;
    }
    for (auto& v : vox) nact += v.on ? 1 : 0;
    activeVoices.store (nact);
    for (int i = 0; i < n; ++i) l[i] = softCeiling (l[i]);
    if (r != nullptr) for (int i = 0; i < n; ++i) r[i] = softCeiling (r[i]);
}

// ------------------------------------------------------------------------------------------------ export (D27 / D38)

namespace
{
const char* const kRowTitle[sensei::sound::kRows] = { "KICK", "SNARE", "CLAP", "HAT CLOSED", "HAT OPEN", "PERC", "TOM", "CYMBAL" };
struct Fnv
{
    uint64_t h = 1469598103934665603ull;
    void add (uint64_t v) { for (int i = 0; i < 8; ++i) { h ^= (v >> (8 * i)) & 255u; h *= 1099511628211ull; } }
};
}

juce::String SenseiProcessor::exportBaseName() const
{
    const auto label = sensei_panel::posLabel (genreIndex(), stylePos());
    return "SENSEI_" + sensei_export::safeTag (label) + "_" + juce::String (bpmShown()) + "bpm_" + sensei_export::safeTag (juce::String::fromUTF8 (kitNameText().c_str()));
}

std::vector<sensei_export::RowDef> SenseiProcessor::audibleRowDefs() const
{
    std::vector<sensei_export::RowDef> v;
    const auto* c = bus.get();
    if (c == nullptr) return v;
    for (int r = 0; r < sensei::sound::kRows; ++r)
    {
        if (! audibleRow (r)) continue;
        unsigned mask = 0;
        for (int vo : sensei::sound::rowVoices (r)) mask |= 1u << vo;
        if (std::any_of (c->pattern.events.begin(), c->pattern.events.end(), [&] (const sensei::Event& e) { return ((mask >> e.voice) & 1u) != 0; }))
            v.push_back ({ r, kRowTitle[r], mask });
    }
    return v;
}

std::vector<uint8_t> SenseiProcessor::midiBytes() const
{
    const auto* c = bus.get();
    if (c == nullptr) return {};
    sensei::Pattern p = c->pattern;
    p.events.erase (std::remove_if (p.events.begin(), p.events.end(), [this] (const sensei::Event& e) { return ! audibleRow (rowOfVoice[(size_t) e.voice]); }), p.events.end());
    sensei::MidiOptions o;
    o.map = currentNoteMap();
    o.bpm = hostMode() ? hostBpmSeen.load() : (double) apvts.getRawParameterValue ("bpm")->load();
    o.name = "SENSEI " + c->label;
    return sensei::patternToMidi (p, o);
}

juce::String SenseiProcessor::midiFileName() const
{
    const auto label = sensei_panel::posLabel (genreIndex(), stylePos());
    return "SENSEI-" + sensei_export::safeTag (label) + "-" + juce::String (1 << (int) std::lround (apvts.getRawParameterValue ("bars")->load())) + "bar-"
         + juce::String::toHexString ((int) shownSeed()).toUpperCase().paddedLeft ('0', 6) + ".mid";
}

juce::File SenseiProcessor::writeMidiTempFile()
{
    const auto bytes = midiBytes();
    if (bytes.empty()) return {};
    exDir.createDirectory();
    auto f = exDir.getChildFile ("clip").getChildFile (midiFileName());
    f.getParentDirectory().createDirectory();
    f.deleteFile();
    return f.replaceWithData (bytes.data(), bytes.size()) ? f : juce::File();
}

juce::String SenseiProcessor::exportKey() const
{
    const auto rows = audibleRowDefs();
    if (rows.empty()) return {};
    Fnv f;
    const auto* c = bus.get();
    unsigned mask = 0;
    for (auto& r : rows) { mask |= r.voiceMask; f.add ((uint64_t) r.row + 1u); f.add ((uint64_t) std::llround (lvlParam[(size_t) r.row]->load() * 10.0f)); }
    f.add ((uint64_t) c->pattern.bars); f.add ((uint64_t) c->pattern.barTicks);
    for (const auto& e : c->pattern.events)
        if ((mask >> e.voice) & 1u) { f.add ((uint64_t) e.voice); f.add ((uint64_t) e.tick); f.add ((uint64_t) e.velocity); f.add ((uint64_t) e.durationTicks); }
    if (auto* k = kit.get()) for (int v = 0; v < sensei::kNumVoices; ++v) f.add ((uint64_t) (k->id[(size_t) v] + 2));
    f.add ((uint64_t) std::llround ((hostMode() ? hostBpmSeen.load() : (double) apvts.getRawParameterValue ("bpm")->load()) * 100.0));
    for (auto ch : exportBaseName()) f.add ((uint64_t) ch);
    return juce::String::toHexString ((juce::int64) f.h);
}

sensei_export::Job SenseiProcessor::makeJob() const
{
    sensei_export::Job j;
    const auto* c = bus.get();
    if (c == nullptr) return j;
    j.pattern = c->pattern;
    j.bpm = hostMode() ? hostBpmSeen.load() : (double) apvts.getRawParameterValue ("bpm")->load();
    if (auto* k = kit.get()) { j.sound = k->s; j.gain = k->gain; }
    for (int r = 0; r < sensei::sound::kRows; ++r) j.rowLevel[(size_t) r] = lvlParam[(size_t) r]->load() / 80.0f;
    j.rows = audibleRowDefs();
    j.base = exportBaseName().toStdString();
    j.key = exportKey();
    return j;
}

SenseiProcessor::ExportStatus SenseiProcessor::exportStatus() const
{
    ExportStatus s;
    const auto key = exportKey();
    if (key.isEmpty()) { s.state = ExportStatus::State::NoRow; return s; }
    s.base = exportBaseName();
    {
        std::lock_guard<std::mutex> l (exMx);
        if (exReady.key == key)
        {
            s.state = ExportStatus::State::Ready; s.wav = exReady.wav; s.zip = exReady.zip; s.gainDb = exReady.gainDb; s.peakDb = exReady.peakDb; s.rows = exReady.rows; s.samples = exReady.samples;
            return s;
        }
    }
    s.rows = (int) audibleRowDefs().size();
    if (exBusy.load()) { s.state = ExportStatus::State::Rendering; s.progress = exProgress.load(); }
    else s.state = ExportStatus::State::Idle;
    return s;
}

namespace
{
struct ExportThread : public juce::Thread
{
    ExportThread (std::function<void()> f) : juce::Thread ("SENSEI export"), fn (std::move (f)) {}
    void run() override { fn(); }
    std::function<void()> fn;
};
}

void SenseiProcessor::startExport()
{
    if (exBusy.load()) return;
    if (exThread != nullptr) { exThread->stopThread (2000); exThread.reset(); }
    auto job = std::make_shared<sensei_export::Job> (makeJob());
    if (job->rows.empty() || job->key.isEmpty()) return;
    {
        std::lock_guard<std::mutex> l (exMx);
        if (exReady.key == job->key) return;
    }
    exCancel.store (false); exProgress.store (0.0f); exBusy.store (true);
    const int dirNo = ++exCounter;
    exThread = std::make_unique<ExportThread> ([this, job, dirNo] { runExport (*job, dirNo); });
    exThread->startThread();
}

void SenseiProcessor::requestExport()
{
    exWant.store (true);
    startExport();
}

void SenseiProcessor::runExport (const sensei_export::Job& job, int dirNo)
{
    auto fin = [this] { exBusy.store (false); };
    auto r = sensei_export::render (job, &exProgress, &exCancel);
    if (exCancel.load() || r.full.empty()) { fin(); return; }
    const auto dir = exDir.getChildFile (juce::String (dirNo));
    dir.createDirectory();
    const juce::String base (job.base);
    const auto wavFile = dir.getChildFile (base + ".wav"), zipFile = dir.getChildFile (base + "_stems.zip");
    wavFile.replaceWithData (sensei_export::wav24 (r.full, sensei_export::kSampleRate).getData(), 44 + r.full.size() * 3);
    exProgress.store (0.95f);
    std::vector<std::pair<juce::String, juce::MemoryBlock>> files;
    for (size_t i = 0; i < r.stems.size(); ++i)
        files.push_back ({ base + "_" + sensei_export::safeTag (juce::String (job.rows[i].name)) + ".wav", sensei_export::wav24 (r.stems[i], sensei_export::kSampleRate) });
    const auto zip = sensei_export::zipOf (files);
    zipFile.replaceWithData (zip.getData(), zip.getSize());
    {
        std::lock_guard<std::mutex> l (exMx);
        const auto old = exReady.wav.getParentDirectory();
        exReady = { job.key, wavFile, zipFile, r.gainDb, r.peakDb, (int) job.rows.size(), r.samples, base };
        for (const auto& d : exDir.findChildFiles (juce::File::findDirectories, false))   // keep this render and the one before (a drag may still be reading it)
            if (d != dir && d != old && d.getFileName() != "clip") d.deleteRecursively();
    }
    exProgress.store (1.0f);
    fin();
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new SenseiProcessor(); }

svl::connect::Product svl::connect::product() { return { "sensei", "SENSEI", JucePlugin_VersionString, JucePlugin_Name }; }
