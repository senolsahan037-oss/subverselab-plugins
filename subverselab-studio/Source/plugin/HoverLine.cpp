#include "HoverLine.h"
#include "Analog.h"
#include <map>

namespace jfui
{
namespace
{
/** every parameter that has a control: its name on the line (# = the number in its id) and what it does. The id is written without
    its numbers: one row serves the three oscillators, the sixteen steps, the eight drum tracks */
struct Row { const char* id; const char* name; const char* text; };
const Row kRows[] = {
    { "osc.type", "OSC #", "the wave: the arrows step, a click on the name lists them all" },
    { "osc.level", "OSC # LEVEL", "how loud this oscillator is" },
    { "osc.octave", "OSC # OCT", "moves this oscillator by octaves" },
    { "osc.semi", "OSC # SEMI", "moves this oscillator by semitones" },
    { "osc.fine", "OSC # FINE", "fine tuning; 100 ct is one semitone" },
    { "osc.pan", "OSC # PAN", "its place between left and right" },
    { "osc.pw", "OSC # PW", "the square wave's width: the further from 50 %, the thinner" },
    { "osc.decay", "OSC # DECAY", "fades it out after the note starts; 0 = no fade" },
    { "osc.string_decay", "OSC # RING", "how long the string rings (wave STRING)" },
    { "osc.string_tone", "OSC # BRIGHT", "how brightly the string is plucked (wave STRING)" },
    { "osc.unison", "OSC # UNISON", "how many copies of the wave play together" },
    { "osc.unison_detune", "OSC # DETUNE", "how far the copies are tuned apart" },
    { "osc.unison_spread", "OSC # SPREAD", "how far the copies stand apart, left to right" },

    { "filter.mode", "FILTER", "LP keeps the lows, BP the middle, HP the highs; NOTCH cuts a gap" },
    { "filter.cutoff", "CUTOFF", "the filter's corner: turn it down for a darker sound" },
    { "filter.reso", "RESO", "lifts the sound at the cutoff, up to a whistle" },
    { "filter.drive", "FILTER DRIVE", "pushes the sound into the filter: thicker, then rough" },
    { "filter.keytrack", "FILTER KEY", "the cutoff follows the key: high notes stay bright" },
    { "filter.env_amount", "FILTER ENV", "how far the filter envelope moves the cutoff" },
    { "filter.vel_amount", "FILTER VEL", "how far a harder key opens the filter" },

    { "amp_env.attack", "AMP ATTACK", "how long the sound takes to rise" },
    { "amp_env.decay", "AMP DECAY", "how long it falls to the SUSTAIN level" },
    { "amp_env.sustain", "AMP SUSTAIN", "how loud it stays while the key is down" },
    { "amp_env.release", "AMP RELEASE", "how long it fades after the key is let go" },
    { "amp_env.attack_curve", "ATTACK CURVE", "bends the rise; 0 = a straight line" },
    { "amp_env.decay_curve", "DECAY CURVE", "bends the fall to SUSTAIN; 0 = a straight line" },
    { "amp_env.release_curve", "RELEASE CURVE", "bends the fade; 0 = a straight line" },
    { "filter_env.attack", "FILTER ATTACK", "how long the filter's envelope takes to rise" },
    { "filter_env.decay", "FILTER DECAY", "how long it falls to its SUSTAIN level" },
    { "filter_env.sustain", "FILTER SUSTAIN", "where it stays while the key is down" },
    { "filter_env.release", "FILTER RELEASE", "how long it falls after the key is let go" },
    { "filter_env.attack_curve", "ATTACK CURVE", "bends the filter envelope's rise; 0 = a straight line" },
    { "filter_env.decay_curve", "DECAY CURVE", "bends its fall to SUSTAIN; 0 = a straight line" },
    { "filter_env.release_curve", "RELEASE CURVE", "bends its last fall; 0 = a straight line" },

    { "pitch_env.amount", "PITCH", "each note starts this far off its pitch and falls onto it" },
    { "pitch_env.decay", "PITCH DECAY", "how long that fall takes" },
    { "pitch_env.velocity", "PITCH VEL", "a softer key makes the fall smaller" },
    { "click.level", "CLICK", "a short burst of noise at the start of each note" },
    { "click.decay", "CLICK DECAY", "how long the click lasts" },
    { "click.tone", "CLICK TONE", "the higher, the thinner and sharper the click" },
    { "click.velocity", "CLICK VEL", "a softer key makes the click quieter" },
    { "drum.mode", "DRUM", "DRUM: every key plays the one pitch set by the DRUM knob" },
    { "drum.pitch", "DRUM PITCH", "the pitch every key plays while DRUM is on" },
    { "drum.keytrack", "DRUM KEY", "how much the key still moves that pitch" },
    { "drum.one_shot", "NOTE LENGTH", "GATE: as long as the key is down; 1SHOT: always to the end" },
    { "voice.choke", "CHOKE", "above 0, a new note cuts every note still sounding; 0 = off" },

    { "drift.pitch", "DRIFT PITCH", "a slow random wander of the pitch, each voice on its own" },
    { "drift.level", "DRIFT LEVEL", "a slow random wander of the level, each voice on its own" },
    { "drift.rate", "DRIFT RATE", "how fast that wander moves" },
    { "noise.floor", "FLOOR", "quiet noise under every note" },
    { "voice.mode", "VOICE", "POLY plays chords, MONO one note; LEGATO does not start the note anew" },
    { "voice.polyphony", "VOICES", "how many notes can sound at once" },
    { "voice.glide", "GLIDE", "how long a note takes to slide to the next one; MONO, LEGATO and slide steps" },
    { "voice.vel_to_amp", "VEL", "how much louder a harder key plays" },
    { "voice.bend_range", "BEND", "how far the bender bends, in semitones, while it is on SEMI" },
    { "master.level", "OUTPUT LEVEL", "how loud the synth is, before the effects" },
    { "fm.amount", "OSC 2 FM", "oscillator 2 bends the wave of the others: a bell, a growl" },
    { "fm.target", "FM TO", "which oscillator it bends: 1, 3 or both" },

    { "tuning.edo", "GRID", "splits the octave into equal steps for the rows; 53 = commas" },
    { "tuning.reference", "A4", "the pitch of the A above middle C; every note moves with it" },
    { "tuning.row_up", "HIGH ROW", "how many grid steps the high row plays above the key" },
    { "tuning.row_down", "LOW ROW", "how many grid steps the low row plays below the key" },
    { "tuning.keyswitch", "KEYSWITCH", "in MICRO, 24 silent keys move a note to its low or high row as you play" },
    { "tuning.keyswitch_low", "KEYSWITCH FROM", "the first of the 24 keys that move the rows" },

    { "fx.drive.amount", "DRIVE", "warms the sound, then pushes it hard" },
    { "fx.drive.tone", "DRIVE TONE", "left is darker, right is brighter" },
    { "fx.drive.mix", "DRIVE MIX", "how much of the driven sound you hear" },
    { "fx.echo.type", "ECHO", "left and right in turn, stereo, mono, or a tape that wavers" },
    { "fx.echo.time", "ECHO TIME", "the time between two repeats, as a note length" },
    { "fx.echo.feedback", "ECHO FEEDBACK", "how many repeats follow" },
    { "fx.echo.damp", "ECHO DAMP", "makes each repeat darker than the last" },
    { "fx.echo.mix", "ECHO MIX", "how much of the echo you hear" },
    { "fx.reverb.size", "REVERB SIZE", "how wide the room is and how long its lows ring" },
    { "fx.reverb.decay", "REVERB DECAY", "how long the room rings" },
    { "fx.reverb.predelay", "REVERB PRE", "the gap before the room answers" },
    { "fx.reverb.damp", "REVERB DAMP", "takes the highs out of the room" },
    { "fx.reverb.mix", "REVERB MIX", "how much of the room you hear" },
    { "fx.eq.low", "EQ LOW", "turns the lows up or down, below 120 Hz" },
    { "fx.eq.mid", "EQ MID", "turns the middle up or down, around FREQ" },
    { "fx.eq.mid_freq", "EQ FREQ", "where MID works" },
    { "fx.eq.high", "EQ HIGH", "turns the highs up or down, above 6 kHz" },
    { "fx.comp.threshold", "COMP THRESHOLD", "louder than this, the sound is turned down" },
    { "fx.comp.ratio", "COMP RATIO", "how strongly it is turned down; 1:1 = off" },
    { "fx.comp.attack", "COMP ATTACK", "how fast the compressor reacts" },
    { "fx.comp.release", "COMP RELEASE", "how fast it lets go again" },
    { "fx.comp.makeup", "COMP MAKEUP", "brings the level back up afterwards" },
    { "fx.mod.type", "MOD", "off, chorus, flanger or phaser" },
    { "fx.mod.rate", "MOD RATE", "how fast it sweeps" },
    { "fx.mod.depth", "MOD DEPTH", "how wide it sweeps" },
    { "fx.mod.feedback", "MOD FEEDBACK", "makes the sweep sharper; flanger and phaser" },
    { "fx.mod.mix", "MOD MIX", "how much of the effect you hear" },

    { "lfo.shape", "LFO # SHAPE", "the curve it moves along" },
    { "lfo.sync", "LFO # SYNC", "one round as a note length; FREE: RATE sets it" },
    { "lfo.rate", "LFO # RATE", "how fast it moves while SYNC is FREE" },
    { "lfo.fade", "LFO # FADE", "it comes in over this time after the note starts" },
    { "lfo.retrigger", "LFO # RETRIG", "ON: it starts again with every note; OFF: it runs on" },
    { "mod.amount", "CABLE #", "no cable yet: drag from a source to a destination" },

    { "arp.on", "ARP", "plays the held keys one after another" },
    { "arp.latch", "ARP LATCH", "it keeps playing after the keys are let go" },
    { "arp.mode", "ARP ORDER", "the order the held keys are played in" },
    { "arp.chord", "ARP CHORD", "one key held plays this shape" },
    { "arp.rate", "ARP RATE", "how long one step is" },
    { "arp.octaves", "ARP OCT", "how many octaves it climbs" },
    { "arp.gate", "ARP GATE", "how much of its step each note holds" },
    { "arp.swing", "ARP SWING", "delays every second step" },
    { "seq.on", "SEQ", "the step sequencer plays its pattern" },
    { "seq.mode", "SEQ RUNS", "HOLD: while a key is held, moved by it; FREE: on its own" },
    { "seq.direction", "SEQ ORDER", "the order the steps play in" },
    { "seq.rate", "SEQ RATE", "how long one step is" },
    { "seq.length", "SEQ LENGTH", "how many steps the pattern has" },
    { "seq.swing", "SEQ SWING", "delays every second step" },
    { "seq.s.on", "STEP #", "this step plays or rests" },
    { "seq.s.note", "STEP # NOTE", "how far from the held key this step plays" },
    { "seq.s.vel", "STEP # VEL", "how hard this step plays" },
    { "seq.s.gate", "STEP # GATE", "how long it holds, in steps; from 1 on it joins the next" },
    { "seq.s.prob", "STEP # PROB", "how often this step plays" },
    { "seq.s.ratchet", "STEP # RATCH", "how many times it plays within its length" },
    { "seq.s.row", "STEP # ROW", "low, mid or high: the row its note plays on" },
    { "seq.s.slide", "STEP # SLIDE", "glides into the next note" },
    { "seq.s.accent", "STEP # ACC", "plays this step harder" },
    { "gen.density", "DENSITY", "how many steps play; also thins or fills the last roll" },
    { "gen.complexity", "COMPLEX", "more off-beats, leaps, repeats and slides" },
    { "gen.mutate", "MUTATE", "how much of the pattern the next roll changes" },
    { "gen.range", "RANGE", "how many keys the line may span" },
    { "gen.micro", "MICRO", "how often raised and lowered notes come" },
    { "gen.scale", "SCALE", "AUTO: each roll picks one; with the Lab on, the Lab's own" },

    { "drums.on", "DRUM", "the drum machine plays its beat" },
    { "drums.mode", "DRUM RUNS", "HOLD: while a key is held; FREE: on its own" },
    { "drums.keys", "DRUM KEYS", "the keys C2 to G2 play the eight tracks by hand" },
    { "drums.rate", "DRUM RATE", "how long one step is" },
    { "drums.length", "DRUM LENGTH", "how many steps the beat has" },
    { "drums.swing", "DRUM SWING", "delays every second step" },
    { "drums.level", "DRUM LEVEL", "how loud the whole kit is" },
    { "drums.octave", "DRUM OCTAVE", "moves the whole kit by octaves" },
    { "drums.t.level", "TRACK # LEVEL", "how loud this drum is" },
    { "drums.t.tune", "TRACK # TUNE", "moves this drum by semitones" },
    { "drums.t.decay", "TRACK # DECAY", "makes this drum shorter or longer" },
    { "drums.t.pan", "TRACK # PAN", "its place between left and right" },
    { "drums.t.mute", "TRACK # MUTE", "silences this drum" },
    { "drums.t.s", "TRACK # STEP #", "a click: on, accent, off; a drag paints across the steps" },
    { "gen.drum_density", "DENSITY", "how many hits; also thins or fills the last roll" },
    { "gen.drum_complexity", "COMPLEX", "adds and drops hits around the plain beat; high up, a snare or tom fill at the end" },
    { "gen.drum_mutate", "MUTATE", "how much of the beat the next roll changes" },
};

juce::RangedAudioParameter* parameterOf (juce::Component& c)
{
    if (auto* k = dynamic_cast<Knob*> (&c)) return k->parameter();
    if (auto* s = dynamic_cast<Segments*> (&c)) return s->parameter();
    if (auto* t = dynamic_cast<TypeStepper*> (&c)) return t->parameter();
    if (auto* b = dynamic_cast<BatSwitch*> (&c)) return b->parameter();
    if (auto* h = dynamic_cast<ChickenSelector*> (&c)) return h->parameter();
    if (auto* s = dynamic_cast<StepKey*> (&c)) return s->parameter();
    return nullptr;
}

juce::Font headFont() { return heros (11.0f, true); }
juce::Font textFont() { return heros (11.0f); }
constexpr float kHeadTrack = 0.04f, kPad = 10.0f, kGapX = 12.0f;
} // namespace

HoverText hoverOf (const juce::String& id)
{
    static const auto table = [] { std::map<juce::String, const Row*> m; for (auto& r : kRows) m[r.id] = &r; return m; }();
    const auto it = table.find (id.removeCharacters ("0123456789"));
    if (it == table.end()) return {};
    juce::String name (it->second->name);
    auto digits = juce::StringArray::fromTokens (id.retainCharacters ("0123456789."), ".", "");   // the numbers in their order
    digits.removeEmptyStrings();
    for (auto& d : digits) name = name.replaceFirstOccurrenceOf ("#", d);
    return { name, it->second->text };
}

HoverText HoverLine::split (const juce::String& line, const juce::String& name)
{
    const int colon = line.indexOf (": ");
    juce::String head = name, text = line;
    // a name is written in capitals; a colon further on belongs to the sentence
    if (colon > 0 && colon <= 72 && line.substring (0, juce::jmin (3, colon)) == line.substring (0, juce::jmin (3, colon)).toUpperCase()) { head = line.substring (0, colon); text = line.substring (colon + 2); }
    if (text.length() > 1 && juce::CharacterFunctions::isUpperCase (text[0]) && ! juce::CharacterFunctions::isUpperCase (text[1]) && ! juce::CharacterFunctions::isDigit (text[1]))
        text = text.substring (0, 1).toLowerCase() + text.substring (1);   // it goes on after the name
    return { head, text };
}

HoverText HoverLine::of (juce::Component& c, juce::Point<int> at)
{
    if (auto* z = dynamic_cast<HoverZones*> (&c))
        if (const auto t = z->hoverText (at); t.isNotEmpty()) return split (t);
    auto* tip = dynamic_cast<juce::TooltipClient*> (&c);
    const auto own = tip != nullptr ? tip->getTooltip() : juce::String();
    if (auto* p = parameterOf (c))
    {
        auto h = hoverOf (p->getParameterID());
        if (h.empty()) h.head = p->getName (64).toUpperCase();
        if (own.isNotEmpty()) h.text = split (own).text;       // a control that knows more than its row (the cables, MICRO)
        auto* choice = dynamic_cast<juce::AudioParameterChoice*> (p);
        auto* words = dynamic_cast<Segments*> (&c);
        const auto value = words != nullptr ? words->current() : choice != nullptr ? choice->getCurrentChoiceName().replaceCharacter ('_', ' ').toUpperCase() : p->getCurrentValueAsText();
        if (h.head != value) h.head << "  " << value;
        return h;
    }
    if (own.isNotEmpty())
    {
        auto* key = dynamic_cast<PanelKey*> (&c);
        auto h = split (own, key != nullptr ? key->text : juce::String());
        if (auto* k = dynamic_cast<ValueKnob*> (&c)) h.head << "  " << (k->format ? k->format (k->value) : juce::String (juce::roundToInt (k->value)));
        if (auto* b = dynamic_cast<BatSwitch*> (&c)) h.head << (b->position() == 2 ? "  ON" : "  OFF");
        return h;
    }
    if (auto* parent = c.getParentComponent()) return of (*parent, at + c.getPosition());
    return {};
}

float HoverLine::widthOf (const HoverText& t)
{
    const float h = t.head.isEmpty() ? 0.0f : trackedWidth (t.head, headFont(), kHeadTrack);
    return h + (h > 0 && t.text.isNotEmpty() ? kGapX : 0.0f) + trackedWidth (t.text, textFont(), 0.0f) + 2.0f * kPad;
}

void HoverLine::set (HoverText t)
{
    if (t == now) return;
    now = std::move (t);
    setVisible (! now.empty());
    repaint();
}

void HoverLine::paint (juce::Graphics& g)
{
    if (now.empty()) return;
    const auto place = getLocalBounds().toFloat().reduced ((float) kShadow);
    const auto r = place.withWidth (juce::jmin (place.getWidth(), std::ceil (widthOf (now))));
    frontPlate (g, r, 5.0f);
    float x = r.getX() + kPad;
    if (now.head.isNotEmpty())
    {
        const float w = trackedWidth (now.head, headFont(), kHeadTrack);
        g.setColour (kLed);
        drawTracked (g, now.head, { x, r.getY(), w + 2.0f, r.getHeight() }, headFont(), kHeadTrack, juce::Justification::centredLeft);
        x += w + kGapX;
    }
    g.setColour (Modern::label);
    g.setFont (textFont());
    g.drawText (now.text, juce::Rectangle<float> (x, r.getY(), r.getRight() - kPad * 0.5f - x, r.getHeight()), juce::Justification::centredLeft, true);
}
} // namespace jfui
