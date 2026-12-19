// SENSEI drum-pattern generator: C++17 port of engine/*.js (P1a). Plain C++, no JUCE, no third-party code, no file system.
// Every function is bit-identical to the JS engine for the same inputs (see README.md for the pitfalls that were matched).
#pragma once
#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace sensei {

constexpr int kPPQ = 960;
constexpr int kNumVoices = 13;
constexpr int kNumFillTypes = 23;
constexpr const char* kEngineVersion = "p0.2";
constexpr double kUnset = __builtin_nan("");  // JS undefined for a numeric option

// Voice order = JS VOICES order (it is the sort key of the engine).
enum Voice {
  KICK = 0, SNARE, CLAP, RIM, HAT_CLOSED, HAT_OPEN, RIDE, CRASH, TOM_LOW, TOM_MID, TOM_HIGH, PERC, SHAKER
};
extern const char* const kVoiceNames[kNumVoices];
int voiceIndex(const std::string& name);  // -1 when unknown
inline bool isHand(int v) { return v != KICK; }
inline bool isFillOnly(int v) { return v == CRASH || v == TOM_LOW || v == TOM_MID || v == TOM_HIGH; }

// ---------------------------------------------------------------------------------------------
// Groove DNA (internal shape, engine/dna.js)
// ---------------------------------------------------------------------------------------------
struct Cycle {
  bool intervals = false;  // type === 'intervals'; otherwise euclid
  bool hasList = false;
  std::vector<int> list;
  int k = 0, n = 0, rot = 0;  // 0 = absent (JS: cyc.k || 3 ...)
};

struct VoiceDna {
  bool present = false;
  std::vector<double> probs, velMed, velSpread;
  std::vector<int> anchors;
  double energyMin = 0;
  double timMed = 0, timP10 = 0, timP90 = 0;
  double swingScale = 1, ghostShare = 0, flamRate = 0, rollRate = 0;
  double rollR32 = 1, rollR24 = 0, rollR48 = 0, rollR64 = 0;
  int rollRamp = 0;  // 0 flat, 1 up, 2 down, 3 mixed
  std::vector<Cycle> cycles;
  double cycleProb = 0.92;
  bool hasHold = false;
  double holdScale = 1;  // blend only
};

struct Meter {
  int num = 4, den = 4;
  std::vector<int> groups;  // pulse groups in steps
  bool odd = false;
};

struct Dna {
  bool valid = true;
  std::string style = "unnamed";
  Meter meter;
  std::vector<char> strong;
  std::vector<double> pulse;
  std::vector<char> offbeat8;
  double beatSteps = 4, beatTicks = 960;
  bool fixture = false, live = false;
  int stepsPerBar = 16, barTicks = 3840, cellBars = 2;
  double tempoMin = 80, tempoMax = 140, tempoDef = 100;
  double swing = 50, swing8 = 50;
  double kickMaxOffbeats = 3;
  bool kickAvoidSnare = true;
  double pickupRate = 0.2;
  std::string variation = "measured";
  std::string feelSource = "as given";
  bool hasFillWeights = false;
  std::array<double, kNumFillTypes> fillWeights{};
  bool hasFillStyle = false;
  std::string fillStyle;
  std::array<VoiceDna, kNumVoices> voices;
  std::vector<int> backbeat;
};

// normalizeDna: validates, clamps and derives strong/pulse/backbeat (a Dna built by hand or by blendDna goes through it).
Dna normalizeDna(const Dna& raw);

// ---------------------------------------------------------------------------------------------
// Shipped styles (embedded data), slider order, genres
// ---------------------------------------------------------------------------------------------
struct StyleEntry { std::string style, genre, displayName; };
int styleCount();                                  // 66
const StyleEntry& styleEntry(int sliderIndex);     // STYLE_SLIDER
int styleIndex(const std::string& name);           // -1 when unknown
const Dna& styleDna(int sliderIndex);              // JS fromGrooveFile result for that style
int genreCount();                                  // 16
std::string genreName(int g);
int genreFirstStyle(int g);                        // slider index of the first style of the genre
int genreStyleCount(int g);

Dna blendDna(const Dna& a, const Dna& b, double t);
Dna sliderToDna(double position);                  // position 0..n-1 along STYLE_SLIDER
Dna genreSliderToDna(int genreIndex, double position);

// ---------------------------------------------------------------------------------------------
// Patterns
// ---------------------------------------------------------------------------------------------
struct Event {
  int voice = 0, bar = 0, step = 0, tick = 0, velocity = 0, durationTicks = 0;
  char kind = 'n';  // n normal, g ghost, r roll hit, f fill/crash
  bool locked = false;  // engine internal; false on every returned event
};

struct FillInfo {
  int bar = 0;
  std::string type;
  int zoneStep = 0, len = 0;
  std::vector<int> cuts;  // voice indices
  bool crash = false;
  bool hasTemplate = false;
  std::string templateId;
  double level = 0;
  bool fitted = false;  // styleBar / styleZoneStep exist (tempo fit)
  int styleBar = 0, styleZoneStep = 0;
};

struct Scores { double total = 0, density = 0, syncopation = 0, backbeat = 0, repetition = 0; };

struct Meta {
  std::string engine = kEngineVersion;
  uint32_t seed = 0;
  std::string style;
  double bpm = 0;
  Scores scores;
  int candidates = 0, chosen = 0;
  std::vector<FillInfo> fills;
  std::vector<std::string> fillTypes;
  std::vector<int> fillBars, crashBars;
  double controls[6] = {0, 0, 0, 0, 0, 0};  // density, complexity, swing, humanize, fill, energy
  bool mutated = false;
  std::string feel, variation;
  bool hasTempoFit = false;
  double tempoFactor = 1;
  std::string tempoLabel;
  bool hasEvolve = false;
  int evolveStep = 0;
  double evolveBaseCount = 0;
  uint32_t evolveSeed = 0;
  double evolveAmount = 0;
  int evolveBar = 0;
};

struct Pattern {
  bool valid = true;
  int bars = 0, stepsPerBar = 16, barTicks = 3840, ppq = kPPQ;
  Meter meter;
  std::vector<Event> events;
  Meta meta;
};

struct GenerateOptions {
  int bars = 4;  // 1, 2, 4 or 8 (invalid -> Pattern.valid == false); ignored when mutateFrom is set
  uint32_t seed = 1;
  // controls 0..1; NaN (kUnset) = "not given" (JS undefined -> default 0.5, energy 0.75). Values outside 0..1 are clamped.
  double density = kUnset, complexity = kUnset, swing = kUnset, humanize = kUnset, fill = kUnset, energy = kUnset;
  double bpm = 0;      // 0 = not given (the DNA's tempo)
  double hostBpm = 0;  // > 0: tempo fit (HALF/DOUBLE)
  bool hasCandidates = false;
  int candidates = 24;
  std::vector<std::string> avoidFills;
  std::array<const Pattern*, kNumVoices> locks{};  // voice -> pattern to copy that voice from (nullptr = free)
  const Pattern* mutateFrom = nullptr;
  double mutateAmount = kUnset;  // unset = 0.2
};

Pattern generate(const Dna& dna, const GenerateOptions& opts);

struct EvolveOptions {
  uint32_t seed = 1;
  double amount = kUnset;  // unset = 0.3
  int bar = 0;
  std::array<bool, kNumVoices> locks{};
  const Dna* dna = nullptr;  // optional: keep the style's anchors too
};
Pattern evolve(const Pattern& prev, const EvolveOptions& opts);

struct TempoFit { double factor = 1; const char* label = ""; };
TempoFit tempoFit(double bpm, double tempoMin, double tempoMax);  // tempoMin/Max <= 0 behave like a missing range

// metrics used by the selftest
double weakness(int s, int S, const std::vector<double>* pulse);
int countRollRuns(const Pattern& p);
double syncopationIndex(const std::vector<Event>& events, int S, const std::vector<double>* pulse);

// ---------------------------------------------------------------------------------------------
// MIDI export (engine/midi.js): type 0, 960 PPQ, channel 10
// ---------------------------------------------------------------------------------------------
enum NoteMapId { NOTEMAP_GM = 0, NOTEMAP_ABLETON = 1, NOTEMAP_FPC = 2 };
struct NoteMap { std::array<int, kNumVoices> note; };  // -1 = voice not mapped (falls back to GM)
NoteMap noteMap(NoteMapId id);
struct MidiOptions {
  NoteMap map = noteMap(NOTEMAP_GM);
  double bpm = 0;       // 0 = pattern.meta.bpm, then 120
  std::string name;     // empty = pattern.meta.style, then "SENSEI"
};
std::vector<uint8_t> patternToMidi(const Pattern& p, const MidiOptions& opts);

// ---------------------------------------------------------------------------------------------
// Canonical text (golden fixtures, diffs). Doubles are printed as their 16 hex IEEE digits (-0 = +0).
// ---------------------------------------------------------------------------------------------
std::string canonPattern(const Pattern& p);
std::string canonDna(const Dna& d);
std::string hexBits(double x);

}  // namespace sensei
