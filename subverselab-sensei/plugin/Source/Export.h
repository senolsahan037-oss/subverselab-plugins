// SENSEI export (P1c-3, SPEC D27 / D38): the loop as a MIDI clip, as one WAV (AUDIO) and as one WAV per audible row in a ZIP (STEMS).
// The render is offline and runs on its own thread: the same sampler as playback (13 voices, the kit's level-table gain, velocity curve, row level, open hat
// choked by closed hat), linear interpolation, 48 kHz, 24 bit, mono. The master level and the soft ceiling of the live chain are not in the export (they would make
// stems and sum disagree); ONE static gain brings the full loop to -1.00 dBFS and is applied to every stem, so the stems add up to AUDIO.
#pragma once
#include <JuceHeader.h>
#include <array>
#include <functional>
#include <memory>
#include <string>
#include <vector>
#include "SenseiCore.h"

namespace sensei_export
{
constexpr int kSampleRate = 48000;
constexpr float kPeak = 0.8912509f;   // -1.00 dBFS

struct RowDef { int row = 0; std::string name; unsigned voiceMask = 0; };

/** Everything a render needs, copied on the message thread (the audio thread and the panel go on while it runs). */
struct Job
{
    sensei::Pattern pattern;
    double bpm = 120.0;
    std::array<std::shared_ptr<const sensei_plugin::SoundData>, sensei::kNumVoices> sound;
    std::array<float, sensei::kNumVoices> gain {};           // kit level table, linear
    std::array<float, sensei::sound::kRows> rowLevel {};      // the row's LEVEL knob / 80
    std::vector<RowDef> rows;                                 // audible rows that have a hit
    std::string base;                                         // "SENSEI_<STYLE>_<BPM>bpm_<KIT>"
    juce::String key;                                         // identity of everything above
};

struct Rendered
{
    std::vector<float> full;
    std::vector<std::vector<float>> stems;
    long samples = 0;
    double gainDb = 0, peakDb = -200;
};

/** The loop length in samples at 48 kHz: bars x beats x 60 / bpm x 48000, rounded (exact for 4/4 at whole tempos). */
long loopSamples (const sensei::Pattern&, double bpm);
/** Renders two passes of the loop and keeps the second (the ring-out of the last hits wraps into bar 1, as in looped playback). `progress` gets 0..1 and may be null. */
Rendered render (const Job&, std::atomic<float>* progress = nullptr, const std::atomic<bool>* cancel = nullptr);
/** 24-bit PCM mono WAV, little endian. */
juce::MemoryBlock wav24 (const std::vector<float>&, int sampleRate);
/** A ZIP of the stems, stored (no compression), names as given. */
juce::MemoryBlock zipOf (const std::vector<std::pair<juce::String, juce::MemoryBlock>>&);
/** "BOOM-BAP 80 LO-FI 20" -> "BOOM-BAP-80-LO-FI-20" (proto2 safeTag). */
juce::String safeTag (const juce::String&);
}
