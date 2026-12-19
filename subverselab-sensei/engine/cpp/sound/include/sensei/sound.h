// SENSEI sound system, C++17 port (P1c-1) of proto2/sounds/judge.js, sourcefit.js and the roll logic of proto2/app.js (now proto2/sounds/session.js).
// Plain C++, no JUCE, no file system: the bank (sensei_bank.txt, written from the real prototype data by tools/write_bank.mjs) is handed in as a string.
// Same style, TYPE, source, seed, locks and pick history give the same kit and the same files as the JS (golden tests, see cli/sound_golden_main.cpp).
// Build flags as the engine: -ffp-contract=off, no fast-math.
#pragma once
#include <array>
#include <cstdint>
#include <map>
#include <mutex>
#include <string>
#include <vector>

namespace sensei { namespace sound {

constexpr int kVoices = 13;      // judge VOICES order = sensei::Voice order: kick snare clap rim hat_closed hat_open ride crash tom_low tom_mid tom_high perc shaker
constexpr int kRows = 8;         // panel rows (sound locks are per row)
extern const char* const kVoiceNames[kVoices];
const std::vector<int>& rowVoices(int row);   // KICK, SNARE, CLAP, HAT CLOSED, HAT OPEN, PERC (rim perc shaker), TOM (low mid high), CYMBAL (ride crash)
constexpr int kCandidates = 16, kHistory = 3, kSrcHistMax = 6;

struct Features {
  double duration_s = 0, peak_dbfs = 0, rms_dbfs = 0, decay_ms = 0, centroid_hz = 0, low_ratio = 0, pitch_hz = 0, start_offset_ms = 0;
  bool hasPitch = false, is808 = false;
  std::array<double, 64> fp{};
};
struct Sound { std::string file, name, base, pack; int voice = 0; uint32_t tags = 0; Features f; };
enum class Kind { All, Pack, Ru8, Kit };
struct Gate { int kind = 0; std::vector<std::string> items; };   // 0 none, 1 genre names, 2 type names
struct Desc { double lc = 0, ld = 0, cov = 0, bright = 0, tight = 0; bool hand = false; };
struct Shares { double ind = 0, hand = 0, bit = 0; };
struct Source {
  std::string id, name, kitName, kitId, group, packTitle;
  Kind kind = Kind::Pack;
  int pack = -1;                 // parent pack of a kit, -1 otherwise
  bool hidden = false;           // packs are hidden parents; MIX and the kits are shown
  Gate gate;
  std::array<std::vector<int>, kVoices> pools;   // sound ids per voice
  Desc desc; Shares shares;
};
struct StyleInfo {
  std::string key, genre, display;
  int kickChar = 0;              // 0 mid (default), 1 long, 2 short
  double kickHz[2] = {40, 100}, e808Hz[2] = {30, 70};
  double grit = 0.15;
  double bright = 0.5, tight = 0.5, world = 0;
  std::vector<std::string> offered;
  std::map<std::string, double> affinity;        // source id -> bonus
};

/** The state the interface keeps for sounds (JS: the fields of S that session.js reads and writes). Voices hold sound ids, -1 = none. */
struct State {
  int style = 0;                 // style index in the bank (the nearest detent)
  int type = -1;                 // -1 = ANY, else index into Bank::typeNames()
  bool srcLock = false;
  std::vector<int> srcHist{0};   // last picked sources (<= 6), starts with MIX
  int src = 0;                   // source index: 0 = MIX, else a kit
  uint32_t sseed = 1;
  std::array<int, kVoices> kit;  // rolled sound per voice
  std::array<std::vector<int>, kVoices> hist;   // last 3 picks per voice
  std::array<bool, kRows> sLock{};
  std::array<bool, kVoices> anyV{};
  std::array<std::vector<int>, kVoices> fall;   // sounds a voice the source lacks is borrowed from
  std::array<bool, kVoices> borrowed{};         // rolled sound of this voice came from `fall`
  State() { kit.fill(-1); anyV.fill(false); borrowed.fill(false); }
};

struct RollResult { std::array<int, kVoices> kit; std::array<bool, kVoices> borrowed{}; double score = 0; std::vector<double> scores; };

class Bank {
 public:
  bool load(const std::string& text, std::string* error);   // parses and computes the style fit tables (the JS buildBank / fitTable)
  bool loaded() const { return !sounds_.empty(); }
  const std::vector<Sound>& sounds() const { return sounds_; }
  const std::vector<Source>& sources() const { return sources_; }
  const std::vector<int>& visible() const { return vis_; }          // MIX (0), then every kit, in list order
  const std::vector<StyleInfo>& styles() const { return styles_; }
  const std::vector<std::string>& typeNames() const { return types_; }
  int styleIndex(const std::string& key) const;                      // -1 unknown
  int typeIndex(const std::string& name) const;                      // -1 for "ANY" or unknown
  int sourceIndex(const std::string& id) const;                      // -1 unknown
  int soundIndexByFile(const std::string& file) const;               // -1 unknown
  const std::vector<double>& fitRow(int style) const { return fit_[(size_t) style]; }   // per source, after the character cut
  std::vector<double> fitsNow(int style, int type) const;            // -1 = not allowed
  bool offers(int style, int type) const;                            // style offers this TYPE (ANY always)
  double gainDb(int voice, int soundId) const;                       // level table: dB to add to the sound
  std::array<std::vector<int>, kVoices> borrowFall(int srcIdx, int style) const;
  /** judge.js rollKit. pools / fallback per voice, locks -1 = none. */
  RollResult rollKit(int style, const std::array<std::vector<int>, kVoices>& pools, const std::array<std::vector<int>, kVoices>& fallback, uint32_t seed,
                     const std::string& salt, const std::array<int, kVoices>& locks, const std::array<std::vector<int>, kVoices>& hist, int candidates = kCandidates) const;
  int rollKitSource(const std::vector<double>& fits, const std::vector<int>& ids, const std::vector<int>& history, uint32_t seed, int style) const;
  double soundFit(int voice, const Features& f, int style) const;
  std::string label(int srcIdx) const;                               // "PACK > KIT" style name for lists

  // ---- session.js ----
  int rollSrc(State& s, uint32_t seed) const;     // JS rollSrc: a kit by style fit (never one of the last 3), pushes to srcHist, returns the index (does not set s.src)
  void rollSounds(State& s) const;                // JS rollSounds: rolls sounds of s.src with s.sseed, honours sound locks, updates hist / fall / anyV
  bool stepSound(State& s, int voice, int dir) const;
  // the composite operations the interface does (app.js glue; the golden writer runs the same sequences on the JS side)
  void opGenerate(State& s, uint32_t seed, bool keepSrc = false) const;   // sseed = seed; kit unless locked; sounds
  void opSounds(State& s, uint32_t seed) const;                           // new sound seed; kit unless locked; sounds
  void opSetType(State& s, int type) const;                               // type must be offered; kit unless locked; sounds
  void opSetStyle(State& s, int style) const;                             // type falls back to ANY when the new style does not offer it; sounds re-roll in the same source
  void opPickSource(State& s, int src, uint32_t seed) const;              // locks the source, rolls sounds with the new seed
  /** pools narrowed to sounds carrying the TYPE (a voice with none keeps its whole pool, anyV); ANY (-1) leaves them as they are */
  void typedPools(int type, const std::array<std::vector<int>, kVoices>& pools, const std::array<std::vector<int>, kVoices>& fall,
                  std::array<std::vector<int>, kVoices>& P, std::array<std::vector<int>, kVoices>& F, std::array<bool, kVoices>& anyV) const;
  void resetFall(State& s) const;                                         // recompute s.fall / s.anyV for the current style, type and source (after a state restore)

 private:
  struct Calc;
  std::vector<Sound> sounds_;
  std::vector<Source> sources_;
  std::vector<int> vis_;
  std::vector<StyleInfo> styles_;
  std::vector<std::string> types_, handGenres_, bitStyles_, regional_;
  std::vector<std::array<bool, kVoices>> typeDefines_;
  std::vector<std::vector<double>> fit_;      // [style][source]
  std::map<std::string, int> styleByKey_, sourceById_, soundByFile_;
  mutable std::map<long, std::pair<double, double>> typedMemo_;
  mutable std::mutex memoMx_;   // several plug-in instances share one bank
  double sourceFit(int style, const Source& src, const Desc& d, const std::vector<int>* kickOverride) const;
  std::pair<double, double> typedShare(int type, int si) const;
  bool kitAllowed(int si, int style) const;
  std::array<std::vector<int>, kVoices> effPools(int si) const;
  bool hasTag(int id, int type) const { return type >= 0 && ((sounds_[(size_t) id].tags >> type) & 1u); }
  std::vector<std::string> violations(const std::array<int, kVoices>& kit, int style, const std::array<std::vector<int>, kVoices>* hist) const;
  double scoreKit(const std::array<int, kVoices>& kit, int style, const std::array<std::vector<int>, kVoices>& hist) const;
};

uint32_t hash32(const std::string& s);
class Rng { public: explicit Rng(uint32_t seed) : a_(seed) {} double next(); private: uint32_t a_; };

}}  // namespace sensei::sound
