#pragma once
#include <utility>
#include <vector>

/*  The factory presets. Plain values in the parameters' own units. Preset 0 is the plug-in as it
    opens (the parameter defaults). In the others everything not listed is at rest (kRest), so a preset says only what it does.
    OUT is measured, not guessed: each preset is as loud as its dry input on its own material (tools/preset_levels.py).
    IN is never part of a preset. */
namespace svl::jogger
{
using Values = std::vector<std::pair<const char*, float>>;
struct Preset { const char* name; const char* group; const char* note; Values values; };

inline const Values& presetRest()
{
    static const Values v { { "drive", 0 }, { "bias", 0 }, { "trace", 0 }, { "tone", 2500 }, { "pinch", 0 }, { "crackle", 0 }, { "grit", 0 }, { "freq", 3000 }, { "mode", 0 },
                            { "crush", 0 }, { "down", 11025 }, { "bits", 10 }, { "jitter", 0 }, { "jog", 0 }, { "rate", 2 }, { "shape", 30 }, { "swing", 0 }, { "mix", 100 }, { "out", 0 } };
    return v;
}

/** mode: 0 NOISE 1 WIDE 2 SINE; rate: 0 1/2, 1 1/4, 2 1/8, 3 1/16, 4 1/32, 5 1/8T, 6 1/16T */
inline const std::vector<Preset>& presets()
{
    static const std::vector<Preset> p {
        { "Default",       "",      "every engine a little, the beat moves it", {} },
        { "Knuckle",       "DRUMS", "round saturation, the hits stay in front", { { "drive", 55 }, { "bias", 30 }, { "trace", 25 }, { "tone", 1800 }, { "out", -2.3f } } },
        { "Concrete",      "DRUMS", "hard and dry, the room comes up", { { "drive", 80 }, { "grit", 40 }, { "freq", 2200 }, { "out", -4.0f } } },
        { "Early Digital", "DRUMS", "few bits, a bright hard edge", { { "drive", 35 }, { "crush", 100 }, { "down", 13000 }, { "bits", 4 }, { "out", -1.3f } } },
        { "Hat Sand",      "DRUMS", "fine wide fizz on the top", { { "drive", 15 }, { "grit", 65 }, { "freq", 9000 }, { "mode", 1 }, { "mix", 75 }, { "out", 0.5f } } },
        { "Step Breaker",  "DRUMS", "crushed sixteenths with a swing", { { "drive", 75 }, { "crush", 100 }, { "down", 4500 }, { "bits", 4 }, { "jog", 100 }, { "rate", 3 }, { "shape", 20 }, { "swing", 40 }, { "out", -0.6f } } },
        { "Blown Cone",    "DRUMS", "a speaker at its end", { { "drive", 95 }, { "bias", 60 }, { "trace", 75 }, { "tone", 500 }, { "out", -4.8f } } },
        { "Warm Coil",     "BASS",  "a round, leaning saturation", { { "drive", 35 }, { "bias", 75 }, { "out", -0.6f } } },
        { "Growl Box",     "BASS",  "the mids of the bass start to speak", { { "drive", 65 }, { "bias", 35 }, { "trace", 80 }, { "tone", 700 }, { "out", -2.6f } } },
        { "Low Gravel",    "BASS",  "slow rough shake under a firm low end", { { "drive", 55 }, { "bias", 40 }, { "grit", 55 }, { "freq", 700 }, { "mix", 80 }, { "out", -1.6f } } },
        { "Square Floor",  "BASS",  "flat steps, video game weight", { { "drive", 70 }, { "crush", 80 }, { "down", 6000 }, { "bits", 4 }, { "out", -3.4f } } },
        { "Pulse Runner",  "BASS",  "the dirt runs in eighths", { { "drive", 60 }, { "trace", 55 }, { "tone", 900 }, { "jog", 85 }, { "rate", 2 }, { "shape", 45 }, { "out", -1.4f } } },
        { "Wide Rust",     "BASS",  "harmonics spread left and right", { { "drive", 40 }, { "pinch", 70 }, { "tone", 1500 }, { "grit", 20 }, { "mode", 1 }, { "out", -0.8f } } },
        { "Close Talk",    "VOICE", "a little body and edge, nothing more", { { "drive", 25 }, { "bias", 55 }, { "trace", 20 }, { "tone", 3000 }, { "out", -0.6f } } },
        { "Loudhailer",    "VOICE", "shouted through a horn", { { "drive", 80 }, { "trace", 40 }, { "tone", 1800 }, { "crush", 45 }, { "down", 8000 }, { "bits", 7 }, { "out", -3.8f } } },
        { "Old Record",    "VOICE", "groove, ticks and a wide rim", { { "drive", 20 }, { "bias", 30 }, { "trace", 40 }, { "tone", 3200 }, { "pinch", 40 }, { "crackle", 65 }, { "out", -0.3f } } },
        { "Torn Edge",     "VOICE", "hard and spread, for doubles and shouts", { { "drive", 70 }, { "grit", 40 }, { "freq", 4000 }, { "mode", 1 }, { "out", -3.4f } } },
        { "Pay Phone",     "VOICE", "a bad line", { { "drive", 30 }, { "crush", 100 }, { "down", 4000 }, { "bits", 4 }, { "jitter", 25 }, { "out", -0.5f } } },
        { "Breath Sand",   "VOICE", "the air of the voice turns to grain", { { "drive", 10 }, { "grit", 50 }, { "freq", 7000 }, { "mode", 1 }, { "mix", 65 }, { "out", 0.8f } } },
        { "Worn Groove",   "SYNTH", "a chord off an old pressing", { { "drive", 25 }, { "trace", 60 }, { "tone", 2200 }, { "pinch", 50 }, { "crackle", 40 }, { "out", -0.9f } } },
        { "Ring Metal",    "SYNTH", "a steady shake, bell-like side tones", { { "drive", 30 }, { "grit", 80 }, { "freq", 640 }, { "mode", 2 }, { "out", -0.7f } } },
        { "Night Bus",     "SYNTH", "wide grain swelling in triplets", { { "drive", 40 }, { "grit", 60 }, { "freq", 2500 }, { "mode", 1 }, { "jog", 85 }, { "rate", 5 }, { "shape", 70 }, { "out", -1.0f } } },
        { "Bit Rain",      "SYNTH", "a loose clock dripping in sixteenths", { { "drive", 20 }, { "crush", 100 }, { "down", 2200 }, { "bits", 5 }, { "jitter", 70 }, { "jog", 85 }, { "rate", 3 }, { "out", 0.1f } } },
        { "Dead Channel",  "SYNTH", "everything up, hardly a station left", { { "drive", 85 }, { "grit", 95 }, { "freq", 5000 }, { "mode", 1 }, { "crush", 50 }, { "down", 6000 }, { "bits", 5 }, { "jitter", 40 }, { "out", -4.1f } } },
        { "Slow Tide",     "SYNTH", "dirt that rises over half a bar and falls", { { "drive", 35 }, { "trace", 60 }, { "tone", 1200 }, { "grit", 50 }, { "freq", 1500 }, { "jog", 100 }, { "rate", 0 }, { "shape", 90 }, { "out", -0.9f } } },
    };
    return p;
}
} // namespace svl::jogger
