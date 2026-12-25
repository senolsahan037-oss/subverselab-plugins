#pragma once

#include <JuceHeader.h>
#include "SvlUndo.h"
#include "SvlConnect.h"
#include "TemasEngine.h"

/*  TEMAS: a synthesizer made of jack contact sounds. Turn the SEARCH knobs to find a sweet spot; near it the crackle thins
    and the sound clears; on the spot it locks with a click and the locked sound is taken into a slot, to be played from the
    keys. The sound engine is the web prototype's (TemasEngine.h) plus HAVOC (TemasHavoc.h); this class adds what the browser's
    audio graph did: a 28 Hz high pass, the spring (a generated impulse response), the lock sound, the master level and the
    compressor. A preset is the whole instrument: the knobs, the four sounds, and the spots they came from. */
class TemasProcessor : public juce::AudioProcessor, private juce::Timer
{
public:
    TemasProcessor();
    ~TemasProcessor() override;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout&) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 35.0; }   // the longest preset tail measured: 32 s (render --selftest)

    int getNumPrograms() override;
    int getCurrentProgram() override { return juce::jmax (0, currentPreset.load()); }
    void setCurrentProgram (int) override;
    const juce::String getProgramName (int) override;
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();

    // Controls ------------------------------------------------------------------------------------------------------------
    struct Control { const char* id; const char* name; const char* lo; const char* hi; const char* what; float def; };
    static const std::vector<Control>& controls();   // every knob; the panel lays them out itself
    static const juce::StringArray pitchNames, shapeNames, systemNames, slotNames;

    // Sounds and presets --------------------------------------------------------------------------------------------------
    /** A sound in a slot, as the message thread keeps it. Never changed once made: slots, presets and undo steps share it. */
    struct Sound { juce::String name; int key = -1; double f0 = 50.0, sr = 48000.0; std::vector<float> pcm; };
    using SoundPtr = std::shared_ptr<const Sound>;
    using Values = std::vector<std::pair<juce::String, float>>;   // parameter ID, plain value

    /** A preset that comes with the plug-in. sounds: (seed, spot), at most four, the first one is selected. v: 0..100, switches
        0..2; a control it does not name stands at its default, LEVEL stays where it is. */
    struct Preset { const char* name; std::vector<std::pair<int, int>> sounds; std::vector<std::pair<const char*, float>> v; };
    static const std::vector<Preset>& presets();
    static constexpr int cleanOnes = 8;          // the first ones: through HI-FI, nothing bent
    static int presetIndex (const juce::String& name);   // -1 when there is none
    void loadPreset (int index);                         // one undo step: knobs, sounds, spots; the knobs glide

    enum class Saved { done, nameTaken, noName, failed };
    Saved savePreset (const juce::String& name, bool overwrite);
    juce::Array<juce::File> userPresets() const;         // the user's own, by name (the name is the file's name)
    bool loadUserPreset (const juce::File&);
    bool deletePreset (const juce::File&);               // to the Trash
    void stepPreset (int by);                            // the arrows: the factory's, then the user's, round and round
    static juce::File userPresetFolder();
    static juce::File& folderOverrideForTests();
    static juce::String cleanName (const juce::String& typed);   // what a file can be called

    juce::String presetName() const;                     // the preset the sound started from
    bool presetIsUser() const;
    bool edited() const;                                 // a knob or a sound is no longer the preset's
    /** What a double-click returns a control to: the loaded preset's value, else the factory default (plain units). */
    float defaultFor (const juce::String& id) const;

    // Search --------------------------------------------------------------------------------------------------------------
    void shuffle();                              // five new sweet spots
    int seed() const;
    int foundMask() const;
    const temas::Targets& spots() const { return spotsNow; }   // message thread copy of the engine's targets
    static juce::String spotName (int nameIndex) { return juce::String::fromUTF8 (temas::kNames[juce::jlimit (0, 13, nameIndex)]); }

    // Slots ---------------------------------------------------------------------------------------------------------------
    juce::String slotName (int i) const;
    bool slotFull (int i) const { return slots[(size_t) i].len.load() > 2; }
    int selectedSlot() const { return (int) apvts.getRawParameterValue ("slot")->load(); }
    void selectSlot (int i);
    void clearSlot (int i);                      // one undo step

    juce::AudioProcessorValueTreeState apvts;
    svl::ParamUndo undo { *this };   // Cmd+Z / Cmd+Shift+Z: editor edits only, never host automation (SvlUndo.h)
    juce::SharedResourcePointer<svl::connect::Connect> connect;   // crash reports and the update notice (SvlConnect.h)
    bool undoKey (const juce::KeyPress&);        // the editor's keys come here: an undo is not a hand on the SEARCH knobs

    temas::Engine engine;
    juce::MidiKeyboardState keyboardState;   // the panel's keys

    // Read by the panel.
    static constexpr int scopeSize = 4096;
    std::array<float, scopeSize> scope {};
    std::atomic<int> scopeWrite { 0 };

    /** Tests: run what the processor's timer does (take a finished capture, apply a lock). */
    void pumpForTest() { timerCallback(); }

private:
    /** Where the instrument started from: a double-click goes back here, and the panel knows what was changed since. */
    struct Loaded
    {
        juce::String name; bool user = false; Values values; std::array<int, 4> keys { -1, -1, -1, -1 };
        bool operator== (const Loaded& o) const { return name == o.name && user == o.user && values == o.values && keys == o.keys; }
    };
    /** Everything a preset holds beside the knobs. */
    struct Kit
    {
        std::array<SoundPtr, 4> sound;
        int seed = 1, found = 0;
        std::shared_ptr<const Loaded> from;
        bool operator== (const Kit& o) const { return sound == o.sound && seed == o.seed && found == o.found && (from == o.from || (from && o.from && *from == *o.from)); }
    };
    struct KitStep;
    /** While one of these lives, SEARCH knobs that move are moved by the product, not by a hand. */
    struct Hold
    {
        explicit Hold (TemasProcessor& o) : p (o) { ++p.engine.holdMoves; }
        ~Hold() { p.engine.resyncPv = true; --p.engine.holdMoves; p.settle(); }
        TemasProcessor& p;
        JUCE_DECLARE_NON_COPYABLE (Hold)
    };

    void timerCallback() override;
    Kit kitNow() const;
    void setKit (const Kit&);                                    // no undo step
    void changeKit (const juce::String& step, const Kit& next);  // one undo step, or a part of the one that is open
    void recall (const Values&, Kit next);
    void settle();
    Values valuesNow() const;
    static std::array<int, 4> keysOf (const Kit&);
    static SoundPtr factorySound (int seed, int spot);
    static SoundPtr shared (Sound&&);
    static juce::ValueTree soundsToTree (const Kit&);
    static void soundsFromTree (const juce::ValueTree&, Kit&);
    static juce::ValueTree valuesToTree (const Values&);
    Values valuesFromTree (const juce::ValueTree&) const;
    temas::Params readParams() const;
    void buildSpring (double sr);
    void buildRoom (double sr);
    void buildLockSound (double sr);

    std::array<temas::SlotData, 4> slots;        // what the voices read
    juce::CriticalSection kitLock;               // hosts may ask for the state from another thread
    Kit kit;
    temas::Targets spotsNow;
    std::atomic<int> currentPreset { -1 };       // the factory preset the host sees, -1 = one of the user's
    int seenLocks = 0;
    int lastPitch = -1;

    double sampleRate = 44100.0;
    juce::AudioBuffer<float> work, springIn, roomIn, lowPart;
    juce::dsp::Convolution spring { juce::dsp::Convolution::NonUniform { 1024 } };     // in one size it takes 65 % of a core with buffers of 32 samples; so, 1 %
    static constexpr double springSeconds = 2.4;
    juce::dsp::Convolution room { juce::dsp::Convolution::NonUniform { 1024 } };       // what HI-FI has in its place
    int roomDry = 0;
    int springDry = 0;                           // samples since the last sound went into it
    juce::dsp::IIR::Filter<float> hp[2];
    juce::AudioBuffer<float> lockSound;
    int lockPos = -1;
    float wheel = 0.0f;                          // the mod wheel opens HAVOC the rest of the way
    juce::SmoothedValue<float> sendGain, masterGain;
    // Compressor after the master, as the browser's (threshold -8 dB, knee 6, ratio 14, attack 2 ms, release 150 ms, its makeup gain).
    float compEnvDb = 0.0f, compAtt = 0.0f, compRel = 0.0f;
    // HI-FI has a hand on the volume there instead; tidy: 1 = all of it, 0 = the compressor.
    temas::Hand hand;
    juce::SmoothedValue<float> tidy;
    struct Due { int at; float power; };
    std::array<Due, 64> due {};                 // notes of this block the hand is told of

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (TemasProcessor)
};
