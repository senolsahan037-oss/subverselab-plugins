#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "SvlParamText.h"

svl::connect::Product svl::connect::product() { return { "temas", "TEMAS", JucePlugin_VersionString, "TEMAS" }; }

const juce::StringArray TemasProcessor::pitchNames { "KEY", "50", "60" };
const juce::StringArray TemasProcessor::shapeNames { "SINE", "TRI", "RAND" };
const juce::StringArray TemasProcessor::systemNames { "GUITAR", "PHONES", "PA", "HI-FI" };
const juce::StringArray TemasProcessor::slotNames { "A", "B", "C", "D" };

const std::vector<TemasProcessor::Control>& TemasProcessor::controls()
{
    // The order is the host's: new ones go to the end. Defaults are the prototype's S; HAVOC stands at 0 there, as in it.
    static const std::vector<Control> c {
        { "depth", "DEPTH", "0", "100", "how deep the plug sits: dark to bright", 50 },
        { "angle", "ANGLE", "0", "100", "the plug's angle: mains buzz to full buzz", 50 },
        { "pressure", "PRESSURE", "0", "100", "how hard it is pressed: chatter to steady", 50 },
        { "hum", "HUM", "40", "80", "pitch of the hum, 40 to 80 Hz", 50 },
        { "cutoff", "CUTOFF", "40", "18K", "filter of the locked sound", 70 },
        { "reso", "RESO", "0", "100", "resonance of the filter", 25 },
        { "env", "ENV", "0", "100", "how far each note opens the filter", 40 },
        { "decay", "DECAY", "20MS", "3S", "how fast the filter closes again", 35 },
        { "contact", "CONTACT", "OUT", "IN", "how far a key pushes the plug in", 95 },
        { "attack", "ATTACK", "FAST", "SLOW", "how fast the plug goes in", 6 },
        { "release", "RELEASE", "FAST", "SLOW", "how fast the plug comes out", 20 },
        { "oxide", "OXIDE", "0", "100", "dirty contacts: more crackle and dropouts", 20 },
        { "body", "BODY", "0", "100", "how loud the touch buzz is", 60 },
        { "ground", "GROUND", "CLEAN", "LOOP", "hum leaking in through the ground", 5 },
        { "spread", "SPREAD", "SAME", "WIDE", "how differently the speakers lose contact", 50 },
        { "tail", "TAIL", "SHORT", "LONG", "how long a speaker buzzes after the plug is out", 40 },
        { "razor", "RAZOR", "SOFT", "SHARP", "how sharp that buzz is", 60 },
        { "vary", "VARY", "0", "100", "difference from note to note", 40 },
        { "stretch", "STRETCH", "OFF", "MAX", "stretches the sound into grains", 0 },
        { "grain", "GRAIN", "TIGHT", "WIDE", "length of the grains", 45 },
        { "dirt", "DIRT", "0", "100", "folds and crushes the sound", 10 },
        { "orbit", "ORBIT", "0", "100", "moves the sound around the stereo field", 20 },
        { "rate", "RATE", ".05", "12", "speed of STRETCH, DIRT and ORBIT movement", 25 },
        { "drive", "DRIVE", "0", "10", "how hard the amp is driven; HI-FI stays clean up to 7", 35 },
        { "spring", "SPRING", "DRY", "WET", "spring reverb; with HI-FI the room it stands in", 20 },
        { "level", "LEVEL", "0", "10", "output level", 70 },
        { "havoc", "HAVOC", "TAME", "SAVAGE", "how far everything goes wrong at once; the mod wheel does it too", 0 },
        { "slam", "SLAM", "0", "100", "the plug is rammed in: a thump and a crack on every key", 60 },
        { "growl", "GROWL", "0", "100", "a throat an octave below the key shakes the sound", 50 },
        { "swarm", "SWARM", "0", "100", "out-of-tune copies, different ones in every speaker", 45 },
        { "howl", "HOWL", "0", "100", "hold a key and the amp begins to scream", 30 },
        { "starve", "STARVE", "0", "100", "the amp runs out of power: it sags, tears, then chokes", 25 },
    };
    return c;
}

const std::vector<TemasProcessor::Preset>& TemasProcessor::presets()
{
    static const std::vector<Preset> p {
        // From sad to monster (24 Dec 2026): what moves slowly and dies away comes first, what tears and growls last.
        // A new instance opens with the first one.
        // Clean, through the small music set: sad to cheerful.
        // Their sounds are smooth ones of ten thousand deals: no grit, no gate, next to no razor, and an overtone that fits a chord.
        { "Night hum", { { 9521, 0 }, { 5539, 1 } }, { { "system", 3 }, { "contact", 95 }, { "attack", 42 }, { "release", 50 }, { "oxide", 0 }, { "body", 25 }, { "ground", 8 }, { "pitch", 0 }, { "cutoff", 38 }, { "reso", 12 }, { "env", 15 }, { "decay", 85 }, { "spread", 70 }, { "tail", 82 }, { "razor", 0 }, { "vary", 40 }, { "stretch", 50 }, { "grain", 80 }, { "dirt", 0 }, { "orbit", 45 }, { "rate", 12 }, { "shape", 0 }, { "drive", 51 }, { "spring", 40 } } },
        { "Cassette choir", { { 6677, 0 }, { 6090, 2 } }, { { "system", 3 }, { "contact", 95 }, { "attack", 32 }, { "release", 40 }, { "oxide", 0 }, { "body", 20 }, { "ground", 0 }, { "pitch", 0 }, { "cutoff", 48 }, { "reso", 22 }, { "env", 12 }, { "decay", 80 }, { "spread", 85 }, { "tail", 72 }, { "razor", 0 }, { "vary", 45 }, { "stretch", 38 }, { "grain", 65 }, { "dirt", 0 }, { "orbit", 60 }, { "rate", 32 }, { "shape", 0 }, { "drive", 45 }, { "spring", 32 } } },
        { "Old lullaby", { { 2382, 1 }, { 8408, 0 } }, { { "system", 3 }, { "contact", 95 }, { "attack", 2 }, { "release", 20 }, { "oxide", 0 }, { "body", 15 }, { "ground", 0 }, { "pitch", 0 }, { "cutoff", 18 }, { "reso", 8 }, { "env", 60 }, { "decay", 64 }, { "spread", 45 }, { "tail", 62 }, { "razor", 0 }, { "vary", 35 }, { "stretch", 0 }, { "grain", 45 }, { "dirt", 0 }, { "orbit", 40 }, { "rate", 36 }, { "shape", 0 }, { "drive", 53 }, { "spring", 26 } } },
        { "Fingertip", { { 5539, 1 }, { 9521, 0 } }, { { "system", 3 }, { "contact", 30 }, { "attack", 16 }, { "release", 25 }, { "oxide", 0 }, { "body", 90 }, { "ground", 0 }, { "pitch", 0 }, { "cutoff", 60 }, { "reso", 10 }, { "env", 0 }, { "decay", 35 }, { "spread", 45 }, { "tail", 52 }, { "razor", 10 }, { "vary", 40 }, { "stretch", 0 }, { "grain", 45 }, { "dirt", 0 }, { "orbit", 30 }, { "rate", 78 }, { "shape", 0 }, { "drive", 33 }, { "spring", 24 } } },
        { "Kitchen radio", { { 3205, 4 }, { 8500, 4 } }, { { "system", 3 }, { "contact", 95 }, { "attack", 4 }, { "release", 14 }, { "oxide", 0 }, { "body", 30 }, { "ground", 24 }, { "pitch", 1 }, { "cutoff", 50 }, { "reso", 30 }, { "env", 20 }, { "decay", 45 }, { "spread", 35 }, { "tail", 40 }, { "razor", 8 }, { "vary", 35 }, { "stretch", 0 }, { "grain", 45 }, { "dirt", 0 }, { "orbit", 18 }, { "rate", 35 }, { "shape", 0 }, { "drive", 40 }, { "spring", 16 } } },
        { "Pocket bass", { { 6578, 4 }, { 3162, 4 } }, { { "system", 3 }, { "contact", 95 }, { "attack", 0 }, { "release", 8 }, { "oxide", 0 }, { "body", 20 }, { "ground", 0 }, { "pitch", 0 }, { "cutoff", 26 }, { "reso", 22 }, { "env", 46 }, { "decay", 30 }, { "spread", 20 }, { "tail", 26 }, { "razor", 5 }, { "vary", 20 }, { "stretch", 0 }, { "grain", 45 }, { "dirt", 0 }, { "orbit", 0 }, { "rate", 25 }, { "shape", 0 }, { "drive", 56 }, { "spring", 6 } } },
        { "Toy organ", { { 8131, 1 }, { 6949, 1 } }, { { "system", 3 }, { "contact", 95 }, { "attack", 4 }, { "release", 8 }, { "oxide", 0 }, { "body", 30 }, { "ground", 0 }, { "pitch", 0 }, { "cutoff", 52 }, { "reso", 5 }, { "env", 8 }, { "decay", 30 }, { "spread", 45 }, { "tail", 32 }, { "razor", 8 }, { "vary", 30 }, { "stretch", 0 }, { "grain", 45 }, { "dirt", 0 }, { "orbit", 32 }, { "rate", 86 }, { "shape", 0 }, { "drive", 42 }, { "spring", 18 } } },
        { "Music box", { { 4039, 0 }, { 9822, 3 } }, { { "system", 3 }, { "contact", 95 }, { "attack", 0 }, { "release", 10 }, { "oxide", 0 }, { "body", 20 }, { "ground", 0 }, { "pitch", 0 }, { "cutoff", 4 }, { "reso", 15 }, { "env", 96 }, { "decay", 50 }, { "spread", 40 }, { "tail", 62 }, { "razor", 15 }, { "vary", 40 }, { "stretch", 0 }, { "grain", 45 }, { "dirt", 0 }, { "orbit", 22 }, { "rate", 40 }, { "shape", 0 }, { "drive", 62 }, { "spring", 24 } } },
        // The prototype's PR (panel.js), value for value, HAVOC at 0. FX0 = stretch 0, grain 45, dirt 10, orbit 20, rate 25, shape SINE.
        { "Stretched lock", { { 47, 3 }, { 80, 1 } }, { { "system", 1 }, { "contact", 95 }, { "attack", 10 }, { "release", 30 }, { "oxide", 30 }, { "body", 60 }, { "ground", 10 }, { "pitch", 0 }, { "cutoff", 80 }, { "reso", 15 }, { "env", 20 }, { "decay", 50 }, { "spread", 60 }, { "tail", 55 }, { "razor", 70 }, { "vary", 50 }, { "stretch", 80 }, { "grain", 60 }, { "dirt", 20 }, { "orbit", 60 }, { "rate", 20 }, { "shape", 1 }, { "drive", 40 }, { "spring", 40 } } },
        { "Orbit drone", { { 43, 4 }, { 11, 0 } }, { { "system", 2 }, { "contact", 95 }, { "attack", 60 }, { "release", 70 }, { "oxide", 20 }, { "body", 90 }, { "ground", 40 }, { "pitch", 1 }, { "cutoff", 55 }, { "reso", 45 }, { "env", 10 }, { "decay", 80 }, { "spread", 70 }, { "tail", 80 }, { "razor", 60 }, { "vary", 40 }, { "stretch", 70 }, { "grain", 80 }, { "dirt", 50 }, { "orbit", 90 }, { "rate", 15 }, { "shape", 2 }, { "drive", 55 }, { "spring", 60 } } },
        { "Phones yank", { { 19, 1 }, { 72, 4 } }, { { "system", 1 }, { "contact", 95 }, { "attack", 8 }, { "release", 35 }, { "oxide", 35 }, { "body", 80 }, { "ground", 10 }, { "pitch", 0 }, { "cutoff", 75 }, { "reso", 20 }, { "env", 30 }, { "decay", 30 }, { "spread", 60 }, { "tail", 50 }, { "razor", 75 }, { "vary", 50 }, { "stretch", 25 }, { "grain", 45 }, { "dirt", 25 }, { "orbit", 0 }, { "rate", 30 }, { "shape", 0 }, { "drive", 55 }, { "spring", 15 } } },
        { "Locked keys", { { 1, 0 }, { 1, 2 } }, { { "system", 0 }, { "contact", 95 }, { "attack", 6 }, { "release", 20 }, { "oxide", 20 }, { "body", 60 }, { "ground", 5 }, { "pitch", 0 }, { "cutoff", 70 }, { "reso", 25 }, { "env", 40 }, { "decay", 35 }, { "spread", 50 }, { "tail", 40 }, { "razor", 60 }, { "vary", 40 }, { "stretch", 0 }, { "grain", 45 }, { "dirt", 10 }, { "orbit", 20 }, { "rate", 25 }, { "shape", 0 }, { "drive", 35 }, { "spring", 20 } } },
        { "PA unplug", { { 44, 1 }, { 65, 4 } }, { { "system", 2 }, { "contact", 95 }, { "attack", 6 }, { "release", 35 }, { "oxide", 40 }, { "body", 70 }, { "ground", 25 }, { "pitch", 1 }, { "cutoff", 85 }, { "reso", 10 }, { "env", 20 }, { "decay", 40 }, { "spread", 85 }, { "tail", 60 }, { "razor", 50 }, { "vary", 55 }, { "stretch", 15 }, { "grain", 40 }, { "dirt", 15 }, { "orbit", 10 }, { "rate", 20 }, { "shape", 0 }, { "drive", 45 }, { "spring", 30 } } },
        { "Brutal buzz", { { 21, 0 }, { 39, 4 } }, { { "system", 0 }, { "contact", 30 }, { "attack", 10 }, { "release", 15 }, { "oxide", 35 }, { "body", 80 }, { "ground", 10 }, { "pitch", 0 }, { "cutoff", 70 }, { "reso", 25 }, { "env", 40 }, { "decay", 35 }, { "spread", 20 }, { "tail", 25 }, { "razor", 40 }, { "vary", 30 }, { "stretch", 40 }, { "grain", 45 }, { "dirt", 35 }, { "orbit", 45 }, { "rate", 30 }, { "shape", 0 }, { "drive", 60 }, { "spring", 25 } } },
        { "Edge chatter", { { 46, 2 }, { 34, 4 } }, { { "system", 1 }, { "contact", 12 }, { "attack", 5 }, { "release", 5 }, { "oxide", 60 }, { "body", 85 }, { "ground", 0 }, { "pitch", 0 }, { "cutoff", 70 }, { "reso", 25 }, { "env", 40 }, { "decay", 35 }, { "spread", 0 }, { "tail", 20 }, { "razor", 50 }, { "vary", 30 }, { "stretch", 30 }, { "grain", 30 }, { "dirt", 45 }, { "orbit", 50 }, { "rate", 55 }, { "shape", 2 }, { "drive", 70 }, { "spring", 20 } } },
        // Made for HAVOC.
        { "Wasp nest", { { 80, 1 }, { 61, 2 } }, { { "havoc", 55 }, { "slam", 25 }, { "growl", 15 }, { "swarm", 100 }, { "howl", 10 }, { "starve", 5 }, { "system", 1 }, { "attack", 14 }, { "cutoff", 90 }, { "reso", 15 }, { "env", 10 }, { "orbit", 45 }, { "rate", 55 }, { "drive", 40 }, { "spring", 25 } } },
        { "Night terror", { { 47, 3 }, { 39, 4 } }, { { "havoc", 70 }, { "slam", 30 }, { "growl", 45 }, { "swarm", 65 }, { "howl", 75 }, { "starve", 20 }, { "system", 2 }, { "attack", 45 }, { "release", 60 }, { "cutoff", 72 }, { "tail", 65 }, { "stretch", 55 }, { "grain", 70 }, { "orbit", 50 }, { "rate", 15 }, { "shape", 2 }, { "spring", 55 } } },
        { "Air raid", { { 16, 1 }, { 47, 3 } }, { { "havoc", 72 }, { "slam", 40 }, { "growl", 20 }, { "swarm", 40 }, { "howl", 100 }, { "starve", 10 }, { "system", 2 }, { "attack", 25 }, { "release", 45 }, { "cutoff", 75 }, { "reso", 35 }, { "tail", 45 }, { "spring", 45 } } },
        { "Bone saw", { { 31, 2 }, { 65, 4 } }, { { "havoc", 68 }, { "slam", 70 }, { "growl", 35 }, { "swarm", 75 }, { "howl", 15 }, { "starve", 10 }, { "system", 1 }, { "release", 10 }, { "cutoff", 85 }, { "reso", 20 }, { "env", 15 }, { "tail", 25 }, { "dirt", 30 }, { "orbit", 25 }, { "rate", 45 }, { "drive", 50 }, { "spring", 10 } } },
        { "Root canal", { { 7, 3 }, { 1, 2 } }, { { "havoc", 78 }, { "slam", 85 }, { "growl", 65 }, { "swarm", 55 }, { "howl", 35 }, { "starve", 15 }, { "system", 2 }, { "release", 12 }, { "oxide", 25 }, { "body", 70 }, { "cutoff", 78 }, { "reso", 30 }, { "env", 45 }, { "decay", 40 }, { "spread", 40 }, { "tail", 30 }, { "dirt", 15 }, { "orbit", 10 }, { "drive", 45 }, { "spring", 15 } } },
        { "Basement throat", { { 11, 0 }, { 25, 1 } }, { { "havoc", 72 }, { "slam", 75 }, { "growl", 100 }, { "swarm", 20 }, { "howl", 0 }, { "starve", 25 }, { "system", 0 }, { "cutoff", 52 }, { "reso", 40 }, { "env", 55 }, { "decay", 45 }, { "tail", 35 }, { "dirt", 8 }, { "orbit", 0 }, { "drive", 45 }, { "spring", 10 } } },
        { "Dying amp", { { 29, 0 }, { 1, 2 } }, { { "havoc", 90 }, { "slam", 50 }, { "growl", 30 }, { "swarm", 25 }, { "howl", 45 }, { "starve", 100 }, { "system", 0 }, { "oxide", 45 }, { "ground", 35 }, { "cutoff", 68 }, { "tail", 60 }, { "drive", 40 } } },
        { "Feeding time", { { 18, 3 }, { 34, 3 } }, { { "havoc", 100 }, { "slam", 100 }, { "growl", 85 }, { "swarm", 60 }, { "howl", 20 }, { "starve", 45 }, { "system", 2 }, { "attack", 2 }, { "release", 4 }, { "oxide", 30 }, { "cutoff", 45 }, { "reso", 45 }, { "env", 80 }, { "decay", 14 }, { "tail", 10 }, { "drive", 50 }, { "spring", 12 } } },
        // Nothing in the slots, every knob at its start: for whoever wants to search for all of it.
        { "Blank plug", {}, {} },
    };
    return p;
}

int TemasProcessor::presetIndex (const juce::String& name)
{
    for (int i = 0; i < (int) presets().size(); ++i) if (name == presets()[(size_t) i].name) return i;
    return -1;
}

juce::AudioProcessorValueTreeState::ParameterLayout TemasProcessor::createLayout()
{
    using namespace juce;
    AudioProcessorValueTreeState::ParameterLayout l;
    for (const auto& c : controls())
    {
        auto attr = AudioParameterFloatAttributes().withStringFromValueFunction ([] (float v, int) { return String (roundToInt (v)); });
        attr = attr.withValueFromStringFunction ([def = c.def] (const String& s)
        {
            double v; String rest;
            return svl::paramtext::readNumber (s, v, rest) ? jlimit (0.0f, 100.0f, (float) v) : def;
        });
        l.add (std::make_unique<AudioParameterFloat> (ParameterID { c.id, 1 }, String (c.name).toLowerCase().replaceSection (0, 1, String (c.name).substring (0, 1)),
                                                      NormalisableRange<float> (0.0f, 100.0f), c.def, attr));
    }
    l.add (std::make_unique<AudioParameterChoice> (ParameterID { "pitch", 1 }, "Pitch", pitchNames, 0));
    l.add (std::make_unique<AudioParameterChoice> (ParameterID { "system", 1 }, "System", systemNames, 1));
    l.add (std::make_unique<AudioParameterChoice> (ParameterID { "shape", 1 }, "Shape", shapeNames, 0));
    l.add (std::make_unique<AudioParameterChoice> (ParameterID { "slot", 1 }, "Slot", slotNames, 0));
    l.add (std::make_unique<AudioParameterBool> (ParameterID { "listen", 1 }, "Listen", false));
    return l;
}

TemasProcessor::TemasProcessor()
    : AudioProcessor (BusesProperties().withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "Temas", createLayout())
{
    engine.setSlots (slots.data());
    spotsNow.make (1);
    loadPreset (0);   // two sounds in the slots: the first key already plays
    undo.clear();
    startTimerHz (30);
}

TemasProcessor::~TemasProcessor() { stopTimer(); }

bool TemasProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto out = layouts.getMainOutputChannelSet();
    return out == juce::AudioChannelSet::stereo() || out == juce::AudioChannelSet::mono();
}

int TemasProcessor::getNumPrograms() { return (int) presets().size(); }
const juce::String TemasProcessor::getProgramName (int i) { return juce::isPositiveAndBelow (i, (int) presets().size()) ? presets()[(size_t) i].name : ""; }
void TemasProcessor::setCurrentProgram (int i) { if (juce::isPositiveAndBelow (i, (int) presets().size())) loadPreset (i); }

//==============================================================================
// The kit: the four sounds, the spots, and the preset it started from.
struct TemasProcessor::KitStep : juce::UndoableAction
{
    KitStep (TemasProcessor& o, Kit b, Kit a) : p (o), before (std::move (b)), after (std::move (a)) {}
    bool perform() override { if (done) p.setKit (after); done = true; return true; }   // the first time it has already happened
    bool undo() override { p.setKit (before); return true; }
    int getSizeInUnits() override { return 8; }
    TemasProcessor& p;
    Kit before, after;
    bool done = false;
};

TemasProcessor::Kit TemasProcessor::kitNow() const { const juce::ScopedLock sl (kitLock); return kit; }
int TemasProcessor::seed() const { const juce::ScopedLock sl (kitLock); return kit.seed; }
int TemasProcessor::foundMask() const { const juce::ScopedLock sl (kitLock); return kit.found; }
juce::String TemasProcessor::slotName (int i) const { const juce::ScopedLock sl (kitLock); const auto& s = kit.sound[(size_t) i]; return s ? s->name : juce::String(); }
juce::String TemasProcessor::presetName() const { const juce::ScopedLock sl (kitLock); return kit.from ? kit.from->name : juce::String(); }
bool TemasProcessor::presetIsUser() const { const juce::ScopedLock sl (kitLock); return kit.from && kit.from->user; }

void TemasProcessor::setKit (const Kit& k)
{
    const juce::ScopedLock sl (kitLock);
    for (size_t i = 0; i < 4; ++i)
    {
        if (kit.sound[i] == k.sound[i]) continue;
        auto& s = slots[i];
        s.len.store (0, std::memory_order_release);   // the voices fall back to the plain tone while the data changes
        s.key = -1;
        if (const auto& n = k.sound[i])
        {
            const int len = juce::jmin ((int) n->pcm.size(), temas::SlotData::capacity - 2);
            std::copy (n->pcm.begin(), n->pcm.begin() + len, s.data.begin());
            s.data[(size_t) len] = s.data[0];
            s.makeLayers (len);
            s.f0 = n->f0;
            s.sr = n->sr;
            s.key = n->key;
            s.len.store (len, std::memory_order_release);
        }
    }
    if (k.seed != kit.seed) { spotsNow.make (k.seed); engine.setSeed (k.seed); }
    kit = k;
    engine.slotsChanged = true;
    currentPreset = k.from && ! k.from->user ? presetIndex (k.from->name) : -1;
}

void TemasProcessor::changeKit (const juce::String& step, const Kit& next)
{
    const Kit before = kitNow();
    if (before == next) return;
    setKit (next);
    if (! juce::MessageManager::existsAndIsCurrentThread()) return;
    const svl::ParamUndo::Group group (undo, step);
    undo.getManager().perform (new KitStep (*this, before, next));
}

/** A preset takes over: its knobs, its sounds, its spots, in one undo step. */
void TemasProcessor::recall (const Values& values, Kit next)
{
    const Hold hold (*this);
    const svl::ParamUndo::Group group (undo, next.from->name);
    for (auto& [id, v] : values) svl::setParamAsGesture (apvts.getParameter (id), v);
    engine.dropCapture = true;
    engine.captureReady = false;
    seenLocks = engine.lockCount.load();
    changeKit (next.from->name, next);
}

/** The product put the SEARCH knobs somewhere. On a spot, the plug is in: locked, without the sound of it. */
void TemasProcessor::settle()
{
    static const char* ids[] { "depth", "angle", "pressure", "hum" };
    double pv[4];
    for (int d = 0; d < 4; ++d) pv[d] = apvts.getRawParameterValue (ids[d])->load() / 100.0;
    const juce::ScopedLock sl (kitLock);
    for (int j = 0; j < spotsNow.count; ++j)
        if (temas::dist (pv, spotsNow.t[(size_t) j].p) < 0.004) engine.placeRequest = kit.seed * 8 + j;
}

bool TemasProcessor::undoKey (const juce::KeyPress& k)
{
    if (! k.getModifiers().isCommandDown()) return false;
    const Hold hold (*this);
    return svl::handleUndoKey (undo, k);
}

//==============================================================================
// Sounds
TemasProcessor::SoundPtr TemasProcessor::shared (Sound&& s)
{
    // The same sound again (a preset opened twice, a second instance) takes no new memory.
    static juce::CriticalSection lock;
    static std::vector<std::weak_ptr<const Sound>> known;
    const juce::ScopedLock sl (lock);
    known.erase (std::remove_if (known.begin(), known.end(), [] (auto& w) { return w.expired(); }), known.end());
    for (auto& w : known)
        if (auto p = w.lock())
            if (p->key == s.key && p->name == s.name && juce::exactlyEqual (p->f0, s.f0) && juce::exactlyEqual (p->sr, s.sr) && p->pcm == s.pcm) return p;
    auto p = std::make_shared<const Sound> (std::move (s));
    known.push_back (p);
    return p;
}

TemasProcessor::SoundPtr TemasProcessor::factorySound (int seed, int spot)
{
    static juce::CriticalSection lock;
    static std::map<int, SoundPtr> made;
    const juce::ScopedLock sl (lock);
    auto& p = made[seed * 8 + spot];
    if (p == nullptr)
    {
        Sound s;
        int len = 0;
        temas::Targets t;
        t.make (seed);
        if (! temas::Engine::renderLock (seed, spot, 48000.0, s.pcm, len, s.f0)) return {};
        s.name = spotName (t.t[(size_t) spot].name);
        s.key = seed * 8 + spot;
        p = std::make_shared<const Sound> (std::move (s));
    }
    return p;
}

std::array<int, 4> TemasProcessor::keysOf (const Kit& k)
{
    std::array<int, 4> a;
    for (size_t i = 0; i < 4; ++i) a[i] = k.sound[i] ? k.sound[i]->key : -1;
    return a;
}

juce::ValueTree TemasProcessor::soundsToTree (const Kit& k)
{
    juce::ValueTree list ("SLOTS");
    for (int i = 0; i < 4; ++i)
    {
        const auto& s = k.sound[(size_t) i];
        if (s == nullptr || s->pcm.size() <= 2) continue;
        const size_t len = s->pcm.size();
        juce::MemoryBlock pcm (len * 2);
        auto* q = static_cast<juce::int16*> (pcm.getData());
        for (size_t n = 0; n < len; ++n) q[n] = (juce::int16) juce::jlimit (-32767, 32767, juce::roundToInt (s->pcm[n] * 32767.0f));
        juce::ValueTree t ("SLOT");
        t.setProperty ("index", i, nullptr).setProperty ("name", s->name, nullptr).setProperty ("key", s->key, nullptr)
         .setProperty ("f0", s->f0, nullptr).setProperty ("sr", s->sr, nullptr).setProperty ("len", (int) len, nullptr)
         .setProperty ("pcm", pcm.toBase64Encoding(), nullptr);
        list.appendChild (t, nullptr);
    }
    return list;
}

void TemasProcessor::soundsFromTree (const juce::ValueTree& list, Kit& k)
{
    k.sound = {};
    auto number = [] (const juce::ValueTree& t, const char* id, double def, double lo, double hi) { const double v = t.getProperty (id, def); return std::isfinite (v) && v >= lo && v <= hi ? v : def; };
    for (const auto& t : list)
    {
        const int i = (int) t.getProperty ("index", -1);
        juce::MemoryBlock pcm;
        if (! juce::isPositiveAndBelow (i, 4) || ! pcm.fromBase64Encoding (t.getProperty ("pcm").toString())) continue;
        const int len = juce::jmin ((int) t.getProperty ("len", 0), (int) (pcm.getSize() / 2), temas::SlotData::capacity - 2);
        if (len <= 2) continue;
        Sound s;
        s.pcm.resize ((size_t) len);
        const auto* q = static_cast<const juce::int16*> (pcm.getData());
        for (int n = 0; n < len; ++n) s.pcm[(size_t) n] = (float) q[n] / 32767.0f;
        s.name = t.getProperty ("name").toString().substring (0, 12);
        s.key = (int) t.getProperty ("key", -1);
        s.f0 = number (t, "f0", 50.0, 10.0, 1000.0);
        s.sr = number (t, "sr", 44100.0, 8000.0, 768000.0);
        k.sound[(size_t) i] = shared (std::move (s));
    }
}

//==============================================================================
// Presets
namespace
{
bool isSearch (const juce::String& id) { return id == "depth" || id == "angle" || id == "pressure" || id == "hum"; }
const juce::Identifier fileTag { "TEMASPRESET" }, valuesTag { "VALUES" }, loadedTag { "LOADED" };
const char* const fileEnding = ".temas";
}

TemasProcessor::Values TemasProcessor::valuesNow() const
{
    Values v;
    for (auto* p : getParameters())
        if (auto* q = dynamic_cast<juce::RangedAudioParameter*> (p); q != nullptr && q->paramID != "listen")
            v.push_back ({ q->paramID, apvts.getRawParameterValue (q->paramID)->load() });
    return v;
}

juce::ValueTree TemasProcessor::valuesToTree (const Values& values)
{
    juce::ValueTree t (valuesTag);
    for (auto& [id, v] : values) t.setProperty (id, v, nullptr);
    return t;
}

/** Every control but LISTEN; one the tree does not know (a file from an older version) stands at its default. */
TemasProcessor::Values TemasProcessor::valuesFromTree (const juce::ValueTree& t) const
{
    Values v;
    for (auto* p : getParameters())
        if (auto* q = dynamic_cast<juce::RangedAudioParameter*> (p); q != nullptr && q->paramID != "listen")
        {
            const float def = q->convertFrom0to1 (q->getDefaultValue()), x = (float) t.getProperty (q->paramID, def);
            v.push_back ({ q->paramID, std::isfinite (x) ? q->convertFrom0to1 (q->convertTo0to1 (x)) : def });
        }
    return v;
}

void TemasProcessor::loadPreset (int index)
{
    if (! juce::isPositiveAndBelow (index, (int) presets().size())) return;
    const auto& f = presets()[(size_t) index];
    Kit k;
    for (size_t i = 0; i < juce::jmin ((size_t) 4, f.sounds.size()); ++i)
    {
        k.sound[i] = factorySound (f.sounds[i].first, f.sounds[i].second);
        if (f.sounds[i].first == f.sounds[0].first) k.found |= 1 << f.sounds[i].second;
    }
    Values v = valuesFromTree (juce::ValueTree (valuesTag));   // every control at its default
    auto put = [&v] (const juce::String& id, float x) { for (auto& e : v) if (e.first == id) e.second = x; };
    for (auto& [id, x] : f.v) put (id, x);
    if (! f.sounds.empty())   // the plug is in the first sound's spot
    {
        k.seed = f.sounds[0].first;
        temas::Targets t;
        t.make (k.seed);
        const auto& at = t.t[(size_t) f.sounds[0].second].p;
        put ("depth", (float) (at[0] * 100)); put ("angle", (float) (at[1] * 100)); put ("pressure", (float) (at[2] * 100)); put ("hum", (float) (at[3] * 100));
    }
    v.erase (std::remove_if (v.begin(), v.end(), [] (auto& e) { return e.first == "level"; }), v.end());
    k.from = std::make_shared<const Loaded> (Loaded { f.name, false, v, keysOf (k) });
    recall (v, k);
}

juce::File& TemasProcessor::folderOverrideForTests() { static juce::File f; return f; }

juce::File TemasProcessor::userPresetFolder()
{
    if (folderOverrideForTests() != juce::File()) return folderOverrideForTests();
   #if JUCE_MAC
    const auto base = juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("Application Support");   // JUCE's own is ~/Library
   #elif JUCE_WINDOWS
    const auto base = juce::File::getSpecialLocation (juce::File::windowsLocalAppData);
   #else
    const auto base = juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory);
   #endif
    return base.getChildFile ("SubverseLab").getChildFile ("TEMAS").getChildFile ("Presets");
}

juce::String TemasProcessor::cleanName (const juce::String& typed)
{
    auto s = juce::File::createLegalFileName (typed.removeCharacters ("\t\r\n")).trim().trimCharactersAtStart (".").trim();
    return s.substring (0, 32).trim();
}

juce::Array<juce::File> TemasProcessor::userPresets() const
{
    auto a = userPresetFolder().findChildFiles (juce::File::findFiles, false, juce::String ("*") + fileEnding);
    // JUCE puts letters outside ASCII before A: here they stand beside the letter they come from
    auto key = [] (const juce::File& f) { return f.getFileNameWithoutExtension().replaceCharacters (juce::String::fromUTF8 ("\xc3\x87\xc3\xa7\xc4\x9e\xc4\x9f\xc4\xb0\xc4\xb1\xc3\x96\xc3\xb6\xc5\x9e\xc5\x9f\xc3\x9c\xc3\xbc"), "CcGgIiOoSsUu"); };
    std::sort (a.begin(), a.end(), [&] (const juce::File& x, const juce::File& y) { const int c = key (x).compareNatural (key (y)); return c != 0 ? c < 0 : x.getFileName() < y.getFileName(); });
    return a;
}

TemasProcessor::Saved TemasProcessor::savePreset (const juce::String& typed, bool overwrite)
{
    auto name = cleanName (typed);
    if (name.isEmpty()) return Saved::noName;
    auto file = userPresetFolder().getChildFile (name + fileEnding);
    for (const auto& f : userPresets())   // BONE SAW and Bone saw are one file on a Mac and on Windows
        if (f.getFileNameWithoutExtension().equalsIgnoreCase (name))
        {
            if (! overwrite) return Saved::nameTaken;
            file = f;
            name = f.getFileNameWithoutExtension();
        }
    Kit k = kitNow();
    const auto values = valuesNow();
    juce::ValueTree t (fileTag);
    t.setProperty ("version", 1, nullptr).setProperty ("seed", k.seed, nullptr).setProperty ("found", k.found, nullptr);
    t.appendChild (valuesToTree (values), nullptr);
    t.appendChild (soundsToTree (k), nullptr);
    const auto xml = t.createXml();
    if (xml == nullptr || ! userPresetFolder().createDirectory() || ! file.replaceWithText (xml->toString())) return Saved::failed;
    k.from = std::make_shared<const Loaded> (Loaded { name, true, values, keysOf (k) });
    setKit (k);   // the sound is this preset now; nothing changed that could be undone
    return Saved::done;
}

bool TemasProcessor::loadUserPreset (const juce::File& file)
{
    const auto xml = juce::parseXML (file);
    if (xml == nullptr || ! xml->hasTagName (fileTag.toString())) return false;
    const auto t = juce::ValueTree::fromXml (*xml);
    Kit k;
    soundsFromTree (t.getChildWithName ("SLOTS"), k);
    k.seed = juce::jlimit (1, 9999, (int) t.getProperty ("seed", 1));
    k.found = (int) t.getProperty ("found", 0) & 31;
    const auto v = valuesFromTree (t.getChildWithName (valuesTag));
    k.from = std::make_shared<const Loaded> (Loaded { file.getFileNameWithoutExtension(), true, v, keysOf (k) });
    recall (v, k);
    return true;
}

bool TemasProcessor::deletePreset (const juce::File& file)
{
    return file.hasFileExtension (fileEnding) && file.isAChildOf (userPresetFolder())
        && (folderOverrideForTests() != juce::File() ? file.deleteFile() : file.moveToTrash());
}

void TemasProcessor::stepPreset (int by)
{
    const auto own = userPresets();
    const int factory = (int) presets().size(), all = factory + own.size();
    int at = by > 0 ? -1 : all;
    if (! presetIsUser()) { if (const int i = presetIndex (presetName()); i >= 0) at = i; }
    else for (int i = 0; i < own.size(); ++i) if (own[i].getFileNameWithoutExtension() == presetName()) at = factory + i;
    for (int tries = 0; tries < all; ++tries)   // a file that cannot be read is stepped over
    {
        at = (at + by + all) % all;
        if (at < factory) { loadPreset (at); return; }
        if (loadUserPreset (own[at - factory])) return;
    }
}

bool TemasProcessor::edited() const
{
    const Kit k = kitNow();
    if (k.from == nullptr || keysOf (k) != k.from->keys) return true;
    for (auto& [id, v] : k.from->values)
        if (! isSearch (id) && id != "slot")
            if (auto* p = apvts.getRawParameterValue (id); p != nullptr && std::abs (p->load() - v) > 0.01f) return true;
    return false;
}

float TemasProcessor::defaultFor (const juce::String& id) const
{
    if (const auto from = kitNow().from)
        for (auto& [pid, v] : from->values)
            if (id == pid) return v;
    if (auto* p = apvts.getParameter (id))
        return p->convertFrom0to1 (p->getDefaultValue());
    return 0.0f;
}

//==============================================================================
void TemasProcessor::shuffle()
{
    if (engine.uiCapturing.load()) return;   // the prototype: no SHUFFLE while a sound is being taken
    Kit k = kitNow();
    k.seed = k.seed % 9999 + 1;
    k.found = 0;
    changeKit ("SHUFFLE", k);
}

void TemasProcessor::selectSlot (int i)
{
    svl::setParamAsGesture (apvts.getParameter ("slot"), (float) juce::jlimit (0, 3, i));
}

void TemasProcessor::clearSlot (int i)
{
    Kit k = kitNow();
    k.sound[(size_t) i] = nullptr;
    changeKit ("Empty slot " + slotNames[i], k);
}

void TemasProcessor::timerCallback()
{
    // A lock: the spot counts as found and the SEARCH knobs settle on it (the knobs glide there, the product set them).
    if (const int c = engine.lockCount.load(); c != seenLocks)
    {
        seenLocks = c;
        const int j = engine.lockSpot.load();
        if (juce::isPositiveAndBelow (j, spotsNow.count))
        {
            { const juce::ScopedLock sl (kitLock); kit.found |= 1 << j; }
            static const char* ids[] { "depth", "angle", "pressure", "hum" };
            for (int d = 0; d < 4; ++d)
                if (auto* p = apvts.getParameter (ids[d]))
                    p->setValueNotifyingHost (p->convertTo0to1 ((float) (spotsNow.t[(size_t) j].p[d] * 100.0)));
        }
    }
    if (const int i = engine.selectRequest.exchange (-1); i >= 0)
        apvts.getParameter ("slot")->setValueNotifyingHost (apvts.getParameter ("slot")->convertTo0to1 ((float) i));
    if (engine.captureReady.load (std::memory_order_acquire))
    {
        Kit k = kitNow();
        int i = 0;
        while (i < 4 && k.sound[(size_t) i] != nullptr) ++i;
        if (i == 4) i = selectedSlot();
        const int spot = engine.capturedSpot;
        Sound s;
        s.name = juce::isPositiveAndBelow (spot, spotsNow.count) && engine.capturedSeed == k.seed ? spotName (spotsNow.t[(size_t) spot].name) : juce::String ("SPOT");
        s.key = engine.capturedSeed * 8 + spot;
        s.f0 = engine.capturedF0;
        s.sr = engine.capturedSr;
        s.pcm.assign (engine.captured.begin(), engine.captured.begin() + juce::jlimit (0, temas::SlotData::capacity - 2, engine.capturedLen));
        engine.captureReady.store (false, std::memory_order_release);
        k.sound[(size_t) i] = std::make_shared<const Sound> (std::move (s));
        changeKit ("Lock", k);   // a full slot is taken over: Cmd+Z brings the old sound back
        apvts.getParameter ("slot")->setValueNotifyingHost (apvts.getParameter ("slot")->convertTo0to1 ((float) i));
    }
}

temas::Params TemasProcessor::readParams() const
{
    auto v = [this] (const char* id) { return (double) apvts.getRawParameterValue (id)->load(); };
    temas::Params p;
    p.depth = v ("depth"); p.angle = v ("angle"); p.pressure = v ("pressure"); p.hum = v ("hum");
    p.cutoff = v ("cutoff"); p.reso = v ("reso"); p.env = v ("env"); p.decay = v ("decay");
    p.system = (int) v ("system");
    p.contact = v ("contact"); p.attack = v ("attack"); p.release = v ("release"); p.oxide = v ("oxide"); p.body = v ("body"); p.ground = v ("ground");
    p.pitch = (int) v ("pitch");
    p.spread = v ("spread"); p.tail = v ("tail"); p.razor = v ("razor"); p.vary = v ("vary");
    p.stretch = v ("stretch"); p.grain = v ("grain"); p.dirt = v ("dirt"); p.orbit = v ("orbit"); p.rate = v ("rate");
    p.shape = (int) v ("shape");
    p.drive = v ("drive");
    p.havoc = v ("havoc"); p.slam = v ("slam"); p.growl = v ("growl"); p.swarm = v ("swarm"); p.howl = v ("howl"); p.starve = v ("starve");
    p.listen = v ("listen") > 0.5;
    return p;
}

//==============================================================================
// What the browser's audio graph did around the ScriptProcessor (prototype audio.js).
void TemasProcessor::buildSpring (double sr)
{
    juce::Random r (0x7e3a5);
    const int len = (int) std::lround (sr * springSeconds);
    juce::AudioBuffer<float> ir (2, len);
    ir.clear();
    for (int ch = 0; ch < 2; ++ch)
    {
        auto* o = ir.getWritePointer (ch);
        const double T = ch ? 0.0347 : 0.0293;
        double lp = 0;
        for (int i = 0; i < len; ++i) { lp += ((r.nextDouble() * 2 - 1) - lp) * 0.25; o[i] = (float) (lp * 0.18 * std::exp (-i / sr / 0.55)); }
        for (int k = 0; k * T < 2.2; ++k)
        {
            const double t0 = k * T * (1 + (r.nextDouble() - 0.5) * 0.04) + 0.006, A = std::exp (-k * T / 0.5) * ((k % 2) ? 0.7 : 1.0);
            const int n = (int) std::lround (0.022 * sr), s0 = (int) std::lround (t0 * sr);
            double ph = 0;
            for (int i = 0; i < n && s0 + i < len; ++i)
            {
                const double u = (double) i / n, f = 180 + 3200 * u * u;
                ph += temas::TAU * f / sr;
                o[s0 + i] += (float) (A * std::sin (ph) * std::sin (juce::MathConstants<double>::pi * u) * 0.5);
            }
        }
    }
    // The ConvolverNode's own normalisation (normalize = true): RMS power, -58 dB calibration, 44.1 kHz reference.
    double power = 0;
    for (int ch = 0; ch < 2; ++ch) { auto* o = ir.getReadPointer (ch); for (int i = 0; i < len; ++i) power += (double) o[i] * o[i]; }
    power = std::sqrt (power / (2.0 * len));
    if (! std::isfinite (power) || power < 0.000125) power = 0.000125;
    const double scale = 1.0 / power * std::pow (10.0, -58.0 / 20.0) * 44100.0 / sr;
    ir.applyGain ((float) scale);
    spring.loadImpulseResponse (std::move (ir), sr, juce::dsp::Convolution::Stereo::yes, juce::dsp::Convolution::Trim::no, juce::dsp::Convolution::Normalise::no);
}

/* HI-FI has no spring, a spring is a guitar amp's: there the SPRING knob opens the room the little set stands in. It only
   dies away, the treble first. */
void TemasProcessor::buildRoom (double sr)
{
    juce::Random r (0x5ca1e);
    const int len = (int) std::lround (sr * springSeconds);
    juce::AudioBuffer<float> ir (2, len);
    ir.clear();
    double power = 0;
    for (int ch = 0; ch < 2; ++ch)
    {
        auto* o = ir.getWritePointer (ch);
        std::vector<double> walls ((size_t) len, 0.0);      // the first few walls, then only a haze
        for (auto [ms, g] : { std::pair<double, double> { 9.1, 5.0 }, { 14.7, -4.2 }, { 21.9, 3.6 }, { 30.3, -3.0 }, { 38.9, 2.4 } }) walls[(size_t) std::lround ((ms + ch * 1.7) * 0.001 * sr)] = g;
        double a1 = 0, a2 = 0, under = 0;
        for (int i = 0; i < len; ++i)
        {
            const double t = i / sr, a = 1 - std::exp (-temas::TAU * (1100 + 7000 * std::exp (-t / 0.3)) / sr);
            a1 += ((r.nextDouble() * 2 - 1) * (1 - std::exp (-t / 0.014)) * std::exp (-t * 6.9 / 1.7) + walls[(size_t) i] - a1) * a;
            a2 += (a1 - a2) * a;
            under += (a2 - under) * (1 - std::exp (-temas::TAU * 160 / sr));
            o[i] = (float) (a2 - under);
            power += (double) o[i] * o[i];
        }
    }
    ir.applyGain ((float) (std::pow (10.0, -58.0 / 20.0) * 44100.0 / sr / std::sqrt (power / (2.0 * len))));       // as loud as the spring
    room.loadImpulseResponse (std::move (ir), sr, juce::dsp::Convolution::Stereo::yes, juce::dsp::Convolution::Trim::no, juce::dsp::Convolution::Normalise::no);
}

/* The lock: three ratchet ticks, then a metal click with a heavy thump */
void TemasProcessor::buildLockSound (double sr)
{
    juce::Random r (0x10c4);
    const int len = (int) std::lround (sr * 0.6);
    lockSound.setSize (2, len);
    lockSound.clear();
    const double TAU = temas::TAU;
    for (int ch = 0; ch < 2; ++ch)
    {
        auto* o = lockSound.getWritePointer (ch);
        auto tick = [&] (double t0, double a, double f)
        {
            const int s0 = (int) std::lround (t0 * sr), m = (int) std::lround (0.012 * sr);
            for (int i = 0; i < m && s0 + i < len; ++i)
            {
                const double t = i / sr;
                o[s0 + i] += (float) (a * (r.nextDouble() * 2 - 1) * std::exp (-t / 0.0015) + a * 0.6 * std::sin (TAU * f * t) * std::exp (-t / 0.004));
            }
        };
        tick (0, 0.25, 3100); tick (0.016, 0.3, 2800); tick (0.03, 0.35, 3300);
        const int s1 = (int) std::lround (0.048 * sr);
        for (int i = 0; s1 + i < len; ++i)
        {
            const double t = i / sr;
            const double ping = (std::sin (TAU * 2310 * t) + 0.7 * std::sin (TAU * 3470 * t + ch) + 0.5 * std::sin (TAU * 5120 * t)) * std::exp (-t / 0.03) * 0.25;
            const double thump = std::sin (TAU * (60 * t + 35 * 0.05 * (1 - std::exp (-t / 0.05)))) * std::exp (-t / 0.07) * 0.9;
            const double knock = (r.nextDouble() * 2 - 1) * std::exp (-t / 0.006) * 0.6;
            o[s1 + i] += (float) (ping + thump + knock);
        }
        float pk = 0;
        for (int i = 0; i < len; ++i) pk = std::max (pk, std::abs (o[i]));
        if (pk > 0) for (int i = 0; i < len; ++i) o[i] *= 0.9f / pk;
    }
}

void TemasProcessor::prepareToPlay (double sr, int block)
{
    sampleRate = sr;
    engine.prepare (sr);
    work.setSize (2, block, false, false, true);
    springIn.setSize (2, block, false, false, true);
    roomIn.setSize (2, block, false, false, true);
    lowPart.setSize (1, block, false, false, true);
    wheel = 0.0f;
    setLatencySamples (temas::Havoc::kDelay);
    const auto c = juce::dsp::IIR::Coefficients<float>::makeHighPass (sr, 28.0f, 0.7f);
    for (auto& f : hp) { f.coefficients = c; f.reset(); }
    buildSpring (sr);       // before prepare(), which then puts it in place itself; after it, a background thread would, some time into the sound
    buildRoom (sr);
    for (auto* echo : { &spring, &room }) { echo->prepare ({ sr, (juce::uint32) block, 2 }); echo->reset(); }
    springDry = roomDry = 0;
    buildLockSound (sr);
    lockPos = -1;
    seenLocks = engine.lockCount.load();
    sendGain.reset (sr, 0.08);
    masterGain.reset (sr, 0.08);
    sendGain.setCurrentAndTargetValue (apvts.getRawParameterValue ("spring")->load() / 100.0f * 0.9f);
    masterGain.setCurrentAndTargetValue (std::pow (apvts.getRawParameterValue ("level")->load() / 100.0f, 2.0f) * 1.6f);
    compEnvDb = 0.0f;
    compAtt = (float) std::exp (-1.0 / (0.002 * sr));
    compRel = (float) std::exp (-1.0 / (0.15 * sr));
    hand.prepare (sr);
    tidy.reset (sr, 0.03);
    tidy.setCurrentAndTargetValue ((int) apvts.getRawParameterValue ("system")->load() == temas::kHiFi ? 1.0f : 0.0f);
    lastPitch = -1;
    settle();
}

void TemasProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;
    const int n = buffer.getNumSamples();
    if (work.getNumSamples() < n) { work.setSize (2, n, false, false, true); springIn.setSize (2, n, false, false, true); roomIn.setSize (2, n, false, false, true); lowPart.setSize (1, n, false, false, true); }
    keyboardState.processNextMidiBuffer (midi, 0, n, true);

    auto p = readParams();
    const double havoc = p.havoc;
    p.havoc = havoc + (100 - havoc) * wheel;
    if (p.pitch != lastPitch) { engine.updatePitch (p.pitch); lastPitch = p.pitch; }
    const int slot = (int) apvts.getRawParameterValue ("slot")->load();

    float* L = work.getWritePointer (0);
    float* R = work.getWritePointer (1);
    float* low = lowPart.getWritePointer (0);   // HAVOC's bottom end: in the middle, and not in the spring
    int pos = 0, dueCount = 0;
    const int locksBefore = engine.lockCount.load();
    for (const auto meta : midi)
    {
        const int at = juce::jlimit (0, n, meta.samplePosition);
        if (at > pos) { engine.process (L + pos, R + pos, at - pos, p, low + pos); pos = at; }
        const auto m = meta.getMessage();
        if (m.isNoteOn())
        {
            engine.noteOn (m.getNoteNumber(), m.getFloatVelocity(), slot, p);
            if (const float power = (float) engine.takeComing(); power > 0.0f && dueCount < (int) due.size()) due[(size_t) dueCount++] = { at, power };
        }
        else if (m.isNoteOff()) engine.noteOff (m.getNoteNumber());
        else if (m.isAllNotesOff() || m.isAllSoundOff()) engine.allNotesOff();
        else if (m.isControllerOfType (1) || m.isResetAllControllers())
        {
            wheel = m.isControllerOfType (1) ? (float) m.getControllerValue() / 127.0f : 0.0f;
            p.havoc = havoc + (100 - havoc) * wheel;
        }
    }
    if (pos < n) engine.process (L + pos, R + pos, n - pos, p, low + pos);
    if (engine.lockCount.load() != locksBefore) lockPos = 0;   // the "klak"

    // high pass 28 Hz, the lock sound, the spring send
    sendGain.setTargetValue (apvts.getRawParameterValue ("spring")->load() / 100.0f * 0.9f);
    masterGain.setTargetValue (std::pow (apvts.getRawParameterValue ("level")->load() / 100.0f, 2.0f) * 1.6f);
    for (int ch = 0; ch < 2; ++ch)
    {
        auto* x = work.getWritePointer (ch);
        for (int i = 0; i < n; ++i) x[i] = hp[ch].processSample (x[i]);
    }
    if (lockPos >= 0)
    {
        const int m = juce::jmin (n, lockSound.getNumSamples() - lockPos);
        for (int ch = 0; ch < 2; ++ch) work.addFrom (ch, 0, lockSound, ch, lockPos, m, 0.9f);
        lockPos += m;
        if (lockPos >= lockSound.getNumSamples()) lockPos = -1;
    }
    tidy.setTargetValue (engine.tidy.load());        // HI-FI: the room in the spring's place, and a hand on the volume in the compressor's
    float* const send[2] { springIn.getWritePointer (0), springIn.getWritePointer (1) };
    float* const sendRoom[2] { roomIn.getWritePointer (0), roomIn.getWritePointer (1) };
    float sent = 0.0f, sentRoom = 0.0f;
    auto mix = tidy;
    for (int i = 0; i < n; ++i)
    {
        const float s = sendGain.getNextValue(), t = mix.getNextValue();
        for (int ch = 0; ch < 2; ++ch)
        {
            const float x = (ch == 0 ? L : R)[i] * s;
            send[ch][i] = t > 0.0f ? x * (1.0f - t) : x;
            sendRoom[ch][i] = x * t;
            sent = juce::jmax (sent, std::abs (send[ch][i])); sentRoom = juce::jmax (sentRoom, std::abs (sendRoom[ch][i]));
        }
    }
    auto ring = [this, n] (juce::dsp::Convolution& c, juce::AudioBuffer<float>& b, float* const* x, float heard, int& dry)
    {
        dry = heard > 1.0e-8f ? 0 : dry + n;
        if (dry <= (int) (sampleRate * springSeconds) + 2 * n)
        {
            juce::dsp::AudioBlock<float> blk (x, 2, (size_t) n);
            c.process (juce::dsp::ProcessContextReplacing<float> (blk));
        }
        else { b.clear(); dry -= n; }       // it has rung out: nothing to work out until a sound comes
    };
    ring (spring, springIn, send, sent, springDry);
    ring (room, roomIn, sendRoom, sentRoom, roomDry);

    // master, then the compressor (soft knee; the makeup is the browser's: 0.6 of the gain lost at full scale)
    constexpr float T = -8.0f, W = 6.0f, Rt = 14.0f;
    const float makeup = 0.6f * -(T + (0.0f - T) / Rt);
    const auto* sl = springIn.getReadPointer (0);
    const auto* sr2 = springIn.getReadPointer (1);
    int sw = scopeWrite.load(), dueNext = 0;
    const bool savage = engine.uiHavoc.load() > 0.0f;
    const auto* rl = roomIn.getReadPointer (0);
    const auto* rr = roomIn.getReadPointer (1);
    auto shut = [] (float v) { const float a = std::abs (v); return a <= 0.75f ? v : std::copysign (0.75f + 0.25f * std::tanh ((a - 0.75f) * 4.0f), v); };
    for (int i = 0; i < n; ++i)
    {
        const float g = masterGain.getNextValue();
        float yl = (L[i] + low[i] + sl[i] + rl[i]) * g, yr = (R[i] + low[i] + sr2[i] + rr[i]) * g;
        const float x = 20.0f * std::log10 (std::max (std::abs (yl), std::abs (yr)) + 1.0e-9f);
        float yc;
        if (2.0f * (x - T) < -W) yc = x;
        else if (2.0f * std::abs (x - T) <= W) yc = x + (1.0f / Rt - 1.0f) * (x - T + W / 2) * (x - T + W / 2) / (2.0f * W);
        else yc = T + (x - T) / Rt;
        const float gc = yc - x;
        compEnvDb = gc < compEnvDb ? compAtt * compEnvDb + (1.0f - compAtt) * gc : compRel * compEnvDb + (1.0f - compRel) * gc;
        float gain = juce::Decibels::decibelsToGain (compEnvDb + makeup);
        if (const float t = tidy.getNextValue(); t > 0.0f)
        {
            const float up = juce::Decibels::decibelsToGain (makeup);
            for (; dueNext < dueCount && due[(size_t) dueNext].at <= i; ++dueNext) hand.expect (due[(size_t) dueNext].power * g * g * up * up);
            const float held = up * hand.gain (std::max (std::abs (yl), std::abs (yr)) * up);
            gain += (held - gain) * t;
        }
        yl *= gain; yr *= gain;
        if (! std::isfinite (yl) || ! std::isfinite (yr)) { yl = yr = 0.0f; }
        if (savage) { yl = shut (yl); yr = shut (yr); }   // HAVOC leans on the ceiling, it does not hit it
        // The prototype was heard through the sound card, which cuts at full scale: so does the plug-in, never above 0 dBFS.
        yl = juce::jlimit (-1.0f, 1.0f, yl); yr = juce::jlimit (-1.0f, 1.0f, yr);
        L[i] = yl; R[i] = yr;
        scope[(size_t) (sw & (scopeSize - 1))] = yl;
        ++sw;
    }
    scopeWrite = sw;

    if (buffer.getNumChannels() >= 2)
    {
        buffer.copyFrom (0, 0, work, 0, 0, n);
        buffer.copyFrom (1, 0, work, 1, 0, n);
        for (int ch = 2; ch < buffer.getNumChannels(); ++ch) buffer.clear (ch, 0, n);
    }
    else if (buffer.getNumChannels() == 1)
    {
        buffer.copyFrom (0, 0, work.getReadPointer (0), n, 0.5f);
        buffer.addFrom (0, 0, work.getReadPointer (1), n, 0.5f);
    }
    midi.clear();
}

juce::AudioProcessorEditor* TemasProcessor::createEditor() { return new TemasEditor (*this); }

void TemasProcessor::getStateInformation (juce::MemoryBlock& data)
{
    const Kit k = kitNow();
    auto state = apvts.copyState();
    for (const auto* tag : { "SLOTS", "LOADED" }) state.removeChild (state.getChildWithName (tag), nullptr);
    state.setProperty ("seed", k.seed, nullptr);
    state.setProperty ("found", k.found, nullptr);
    if (k.from != nullptr)
    {
        juce::ValueTree from (loadedTag);
        juce::StringArray keys;
        for (const int key : k.from->keys) keys.add (juce::String (key));
        from.setProperty ("name", k.from->name, nullptr).setProperty ("user", k.from->user, nullptr).setProperty ("keys", keys.joinIntoString (" "), nullptr);
        from.appendChild (valuesToTree (k.from->values), nullptr);
        state.appendChild (from, nullptr);
    }
    state.appendChild (soundsToTree (k), nullptr);
    if (auto xml = state.createXml())
        copyXmlToBinary (*xml, data);
}

void TemasProcessor::setStateInformation (const void* data, int size)
{
    auto xml = getXmlFromBinary (data, size);
    if (xml == nullptr || ! xml->hasTagName (apvts.state.getType())) return;
    auto tree = juce::ValueTree::fromXml (*xml);
    const auto list = tree.getChildWithName ("SLOTS"), from = tree.getChildWithName (loadedTag);
    tree.removeChild (list, nullptr);
    tree.removeChild (from, nullptr);
    Kit k;
    soundsFromTree (list, k);
    k.seed = juce::jlimit (1, 9999, (int) tree.getProperty ("seed", 1));
    k.found = (int) tree.getProperty ("found", 0) & 31;
    if (from.isValid())
    {
        Loaded l { from.getProperty ("name").toString(), (bool) from.getProperty ("user", false), {}, {} };
        const auto keys = juce::StringArray::fromTokens (from.getProperty ("keys").toString(), " ", {});
        for (int i = 0; i < 4; ++i) l.keys[(size_t) i] = i < keys.size() ? keys[i].getIntValue() : -1;
        const auto values = from.getChildWithName (valuesTag);
        for (auto& e : valuesFromTree (values)) if (values.hasProperty (e.first)) l.values.push_back (e);
        k.from = std::make_shared<const Loaded> (std::move (l));
    }
    // A control the session does not know yet (HAVOC, in one from before it) stands at its default, not where the first preset put it.
    for (auto* p : getParameters())
        if (auto* q = dynamic_cast<juce::RangedAudioParameter*> (p); q != nullptr && ! tree.getChildWithProperty ("id", q->paramID).isValid())
            tree.appendChild (juce::ValueTree ("PARAM", { { "id", q->paramID }, { "value", q->convertFrom0to1 (q->getDefaultValue()) } }), nullptr);

    const Hold hold (*this);
    apvts.replaceState (tree);
    engine.dropCapture = true;
    engine.captureReady = false;
    seenLocks = engine.lockCount.load();
    setKit (k);
    undo.clear();   // the old steps describe a state that is gone
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new TemasProcessor(); }
