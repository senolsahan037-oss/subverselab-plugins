// SENSEI sound system (P1c-1): port of proto2/sounds/judge.js, sourcefit.js and session.js. Line for line where the float order matters.
#include "sensei/sound.h"
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>

namespace sensei { namespace sound {

const char* const kVoiceNames[kVoices] = { "kick", "snare", "clap", "rim", "hat_closed", "hat_open", "ride", "crash", "tom_low", "tom_mid", "tom_high", "perc", "shaker" };
enum { KICK = 0, SNARE, CLAP, RIM, HAT_CLOSED, HAT_OPEN, RIDE, CRASH, TOM_LOW, TOM_MID, TOM_HIGH, PERC, SHAKER };

const std::vector<int>& rowVoices(int row) {
  static const std::vector<int> rows[kRows] = { { KICK }, { SNARE }, { CLAP }, { HAT_CLOSED }, { HAT_OPEN }, { RIM, PERC, SHAKER }, { TOM_LOW, TOM_MID, TOM_HIGH }, { RIDE, CRASH } };
  return rows[row < 0 ? 0 : row >= kRows ? kRows - 1 : row];
}


// ---- V8's Math.exp and Math.log2 (fdlibm ports, v8/src/base/ieee754.cc): the JS golden values come from these, libm differs in the last bit ----
namespace v8fd {
inline uint32_t hi32(double x) { uint64_t u; std::memcpy(&u, &x, 8); return (uint32_t) (u >> 32); }
inline uint32_t lo32(double x) { uint64_t u; std::memcpy(&u, &x, 8); return (uint32_t) u; }
inline double fromWords(uint32_t hi, uint32_t lo) { uint64_t u = ((uint64_t) hi << 32) | lo; double x; std::memcpy(&x, &u, 8); return x; }
double exp(double x) {
  static const double one = 1.0, halF[2] = { 0.5, -0.5 }, o_threshold = 7.09782712893383973096e+02, u_threshold = -7.45133219101941108420e+02,
    ln2HI[2] = { 6.93147180369123816490e-01, -6.93147180369123816490e-01 }, ln2LO[2] = { 1.90821492927058770002e-10, -1.90821492927058770002e-10 },
    invln2 = 1.44269504088896338700e+00, P1 = 1.66666666666666019037e-01, P2 = -2.77777777770155933842e-03, P3 = 6.61375632143793436117e-05,
    P4 = -1.65339022054652515390e-06, P5 = 4.13813679705723846039e-08, E = 2.718281828459045;
  double y, hi = 0.0, lo = 0.0, c, t, twopk;
  int32_t k = 0, xsb; uint32_t hx = hi32(x);
  xsb = (int32_t) ((hx >> 31) & 1); hx &= 0x7fffffff;
  if (hx >= 0x40862E42) {
    if (hx >= 0x7ff00000) { if (((hx & 0xfffff) | lo32(x)) != 0) return x + x; return xsb == 0 ? x : 0.0; }
    if (x > o_threshold) return HUGE_VAL;
    if (x < u_threshold) return 0.0;
  }
  if (hx > 0x3fd62e42) {
    if (hx < 0x3FF0A2B2) {
      if (x == 1.0) return E;
      hi = x - ln2HI[xsb]; lo = ln2LO[xsb]; k = 1 - xsb - xsb;
    } else {
      k = (int) (invln2 * x + halF[xsb]); t = k; hi = x - t * ln2HI[0]; lo = t * ln2LO[0];
    }
    x = hi - lo;
  } else if (hx < 0x3e300000) {
    return one + x;
  } else {
    k = 0;
  }
  t = x * x;
  if (k >= -1021) twopk = fromWords((uint32_t) (0x3ff00000 + (k << 20)), 0);
  else twopk = fromWords((uint32_t) (0x3ff00000 + ((k + 1000) << 20)), 0);
  c = x - t * (P1 + t * (P2 + t * (P3 + t * (P4 + t * P5))));
  if (k == 0) return one - ((x * c) / (c - 2.0) - x);
  y = one - ((lo - (x * c) / (2.0 - c)) - hi);
  if (k >= -1021) {
    if (k == 1024) return y * 2.0 * 8.98846567431158e307;   // 0x1p1023
    return y * twopk;
  }
  return y * twopk * 9.33263618503218878990e-302;   // twom1000 = 2^-1000
}
inline double k_log1p(double f) {
  static const double Lg1 = 6.666666666666735130e-01, Lg2 = 3.999999999940941908e-01, Lg3 = 2.857142874366239149e-01, Lg4 = 2.222219843214978396e-01,
    Lg5 = 1.818357216161805012e-01, Lg6 = 1.531383769920937332e-01, Lg7 = 1.479819860511658591e-01;
  double hfsq, s, z, R, w, t1, t2;
  s = f / (2.0 + f); z = s * s; w = z * z;
  t1 = w * (Lg2 + w * (Lg4 + w * Lg6));
  t2 = z * (Lg1 + w * (Lg3 + w * (Lg5 + w * Lg7)));
  R = t2 + t1; hfsq = 0.5 * f * f;
  return s * (hfsq + R);
}
double log2(double x) {
  static const double two54 = 1.80143985094819840000e+16, ivln2hi = 1.44269504072144627571e+00, ivln2lo = 1.67517131648865118353e-10;
  double f, hfsq, hi, lo, r, val_hi, val_lo, w, y;
  int32_t i, k, hx; uint32_t lx;
  hx = (int32_t) hi32(x); lx = lo32(x);
  k = 0;
  if (hx < 0x00100000) {
    if (((hx & 0x7fffffff) | (int32_t) lx) == 0) return -HUGE_VAL;
    if (hx < 0) return std::nan("");
    k -= 54; x *= two54; hx = (int32_t) hi32(x);
  }
  if (hx >= 0x7ff00000) return x + x;
  if (hx == 0x3ff00000 && lx == 0) return 0.0;
  k += (hx >> 20) - 1023;
  hx &= 0x000fffff;
  i = (hx + 0x95f64) & 0x100000;
  x = fromWords((uint32_t) (hx | (i ^ 0x3ff00000)), lo32(x));
  k += (i >> 20);
  y = (double) k;
  f = x - 1.0; hfsq = 0.5 * f * f; r = k_log1p(f);
  hi = f - hfsq; hi = fromWords(hi32(hi), 0);
  lo = (f - hi) - hfsq + r;
  val_hi = hi * ivln2hi;
  val_lo = (lo + hi) * ivln2lo + lo * ivln2hi;
  w = y + val_hi; val_lo += (y - w) + val_hi; val_hi = w;
  return val_lo + val_hi;
}
}  // namespace v8fd

namespace {
// ---- judge.js constants ----
constexpr double START_MAX_MS = 10, FP_DUP_COS = 0.995, SHORT_DECAY_MS = 350, LONG_MIN_S = 0.45, LONG_LOW_RATIO = 0.6;
constexpr double KICK_RMS_DB = -14, PEAK_CEIL_DB = -3, GAIN_MIN_DB = -24, GAIN_MAX_DB = 24;
const double LEVEL_DB[kVoices] = { 0, -2, -4, -7, -10, -10, -11, -9, -3, -4, -5, -8, -12 };
// ---- sourcefit.js constants ----
constexpr double GRIT_K = 0.9, CHAR_K = 0.8, HAND_OFF = 0.12;
constexpr int KIT_TOP = 40, KIT_HISTORY = 3;
constexpr double KIT_GAP = 0.2, KIT_TEMP = 0.2;
const int CORE_V[5] = { KICK, SNARE, CLAP, HAT_CLOSED, HAT_OPEN };   // CORE = kick snare clap hat_closed hat_open

double clamp01(double x) { return x < 0 ? 0 : x > 1 ? 1 : x; }
double med(std::vector<double> a) {
  std::sort(a.begin(), a.end());
  const size_t m = a.size() >> 1;
  return a.size() % 2 ? a[m] : (a[m - 1] + a[m]) / 2;
}
std::vector<std::string> split(const std::string& s, char sep) {
  std::vector<std::string> out; std::string cur;
  for (char c : s) { if (c == sep) { out.push_back(cur); cur.clear(); } else cur += c; }
  out.push_back(cur); return out;
}
double toD(const std::string& s) { return std::strtod(s.c_str(), nullptr); }
std::vector<int> toIds(const std::string& s) {
  std::vector<int> v; if (s == "-") return v;
  size_t i = 0;
  while (i <= s.size()) { size_t j = s.find(',', i); if (j == std::string::npos) j = s.size(); v.push_back(std::atoi(s.substr(i, j - i).c_str())); i = j + 1; }
  return v;
}
bool contains(const std::vector<int>& v, int x) { return std::find(v.begin(), v.end(), x) != v.end(); }
using Pools = std::array<std::vector<int>, kVoices>;
}  // namespace

uint32_t hash32(const std::string& str) {
  uint32_t h = 2166136261u;
  for (unsigned char c : str) { h ^= c; h *= 16777619u; }
  return h;
}
double Rng::next() {
  a_ += 0x6D2B79F5u; uint32_t t = a_;
  t = (t ^ (t >> 15)) * (t | 1u);
  t ^= t + (t ^ (t >> 7)) * (t | 61u);
  return (double) (t ^ (t >> 14)) / 4294967296.0;
}

// ------------------------------------------------------------------------------------------------ load
int Bank::styleIndex(const std::string& k) const { auto it = styleByKey_.find(k); return it == styleByKey_.end() ? -1 : it->second; }
int Bank::typeIndex(const std::string& n) const { for (size_t i = 0; i < types_.size(); ++i) if (types_[i] == n) return (int) i; return -1; }
int Bank::sourceIndex(const std::string& id) const { auto it = sourceById_.find(id); return it == sourceById_.end() ? -1 : it->second; }
int Bank::soundIndexByFile(const std::string& f) const { auto it = soundByFile_.find(f); return it == soundByFile_.end() ? -1 : it->second; }
std::string Bank::label(int i) const { return sources_[(size_t) i].name; }

bool Bank::offers(int style, int type) const {
  if (type < 0) return true;
  const auto& o = styles_[(size_t) style].offered;
  return std::find(o.begin(), o.end(), types_[(size_t) type]) != o.end();
}

bool Bank::load(const std::string& text, std::string* error) {
  auto fail = [&](const std::string& m) { if (error) *error = m; return false; };
  sounds_.clear(); sources_.clear(); vis_.clear(); styles_.clear(); types_.clear(); typeDefines_.clear(); fit_.clear();
  styleByKey_.clear(); sourceById_.clear(); soundByFile_.clear(); { std::lock_guard<std::mutex> l(memoMx_); typedMemo_.clear(); } handGenres_.clear(); bitStyles_.clear(); regional_.clear();
  size_t pos = 0; bool sawEnd = false, head = false;
  while (pos < text.size()) {
    size_t e = text.find('\n', pos); if (e == std::string::npos) e = text.size();
    const std::string line = text.substr(pos, e - pos); pos = e + 1;
    if (line.empty()) continue;
    const auto f = split(line, '\t');
    const std::string& k = f[0];
    if (k.rfind("SENSEI-BANK", 0) == 0) { head = true; continue; }
    if (k == "END") { sawEnd = true; break; }
    if (k == "V") { if (f.size() < 2 || f[1] != "kick snare clap rim hat_closed hat_open ride crash tom_low tom_mid tom_high perc shaker") return fail("voice order"); }
    else if (k == "T") {
      if (f.size() < 3) return fail("T line");
      types_.push_back(f[1]);
      std::array<bool, kVoices> d{};
      if (f[2] != "-") for (const auto& vn : split(f[2], ',')) for (int v = 0; v < kVoices; ++v) if (vn == kVoiceNames[v]) d[(size_t) v] = true;
      typeDefines_.push_back(d);
    }
    else if (k == "P") {
      if (f.size() < 3) return fail("P line");
      auto& dst = f[1] == "hand_genres" ? handGenres_ : f[1] == "bit_styles" ? bitStyles_ : regional_;
      dst = split(f[2], '|');
    }
    else if (k == "Y") {
      if (f.size() < 10) return fail("Y line");
      StyleInfo s; s.key = f[1]; s.genre = f[2]; s.display = f[3];
      s.kickChar = f[4] == "long" ? 1 : f[4] == "short" ? 2 : 0;
      if (f[5] != "-") { auto p = split(f[5], ' '); s.kickHz[0] = toD(p[0]); s.kickHz[1] = toD(p[1]); }
      if (f[6] != "-") { auto p = split(f[6], ' '); s.e808Hz[0] = toD(p[0]); s.e808Hz[1] = toD(p[1]); }
      if (f[7] != "-") s.grit = toD(f[7]);
      if (f[8] != "-") { auto p = split(f[8], ' '); s.bright = toD(p[0]); s.tight = toD(p[1]); s.world = toD(p[2]); }
      if (f[9] != "-") s.offered = split(f[9], '|');
      styleByKey_[s.key] = (int) styles_.size(); styles_.push_back(s);
    }
    else if (k == "A") {
      if (f.size() < 3) return fail("A line");
      auto it = styleByKey_.find(f[1]); if (it == styleByKey_.end()) return fail("A style");
      for (const auto& kv : split(f[2], ';')) { const size_t q = kv.rfind('='); styles_[(size_t) it->second].affinity[kv.substr(0, q)] = toD(kv.substr(q + 1)); }
    }
    else if (k == "D") {
      if (f.size() < 18) return fail("D line");
      const size_t id = (size_t) std::atoi(f[1].c_str());
      if (id != sounds_.size()) return fail("sound ids out of order");
      Sound s; s.file = f[2]; s.name = f[3]; s.base = f[4]; s.pack = f[5]; s.voice = std::atoi(f[6].c_str()); s.tags = (uint32_t) std::strtoul(f[7].c_str(), nullptr, 10);
      Features& x = s.f;
      x.duration_s = toD(f[8]); x.peak_dbfs = toD(f[9]); x.rms_dbfs = toD(f[10]); x.decay_ms = toD(f[11]); x.centroid_hz = toD(f[12]); x.low_ratio = toD(f[13]);
      x.hasPitch = f[14] != "-"; x.pitch_hz = x.hasPitch ? toD(f[14]) : 0; x.is808 = f[15] == "1"; x.start_offset_ms = toD(f[16]);
      const auto fp = split(f[17], ' '); if (fp.size() != 64) return fail("fingerprint");
      for (int i = 0; i < 64; ++i) x.fp[(size_t) i] = toD(fp[(size_t) i]);
      soundByFile_[s.file] = (int) sounds_.size(); sounds_.push_back(std::move(s));
    }
    else if (k == "R") {
      if (f.size() < 12) return fail("R line");
      Source s; s.id = f[2]; s.name = f[3]; s.kitName = f[4] == "-" ? "" : f[4]; s.kitId = f[5] == "-" ? "" : f[5]; s.group = f[6] == "-" ? "" : f[6]; s.packTitle = f[7] == "-" ? "" : f[7];
      s.kind = f[8] == "all" ? Kind::All : f[8] == "pack" ? Kind::Pack : f[8] == "ru8" ? Kind::Ru8 : Kind::Kit;
      s.pack = std::atoi(f[9].c_str()); s.hidden = f[10] == "1";
      if (f[11] != "-") { s.gate.kind = f[11][0] == 'g' ? 1 : 2; s.gate.items = split(f[11].substr(2), '|'); }
      if ((size_t) std::atoi(f[1].c_str()) != sources_.size()) return fail("source ids out of order");
      sourceById_[s.id] = (int) sources_.size(); sources_.push_back(std::move(s));
    }
    else if (k == "Q") {
      if (f.size() < 2 + kVoices || sources_.empty()) return fail("Q line");
      for (int v = 0; v < kVoices; ++v) sources_.back().pools[(size_t) v] = toIds(f[(size_t) (2 + v)]);
    }
  }
  if (!head || !sawEnd) return fail("bank file incomplete");
  if (sounds_.empty() || sources_.empty() || styles_.empty() || types_.empty()) return fail("bank empty");
  for (size_t i = 0; i < sources_.size(); ++i) {
    if (!sources_[i].hidden) vis_.push_back((int) i);
    for (const auto& p : sources_[i].pools) for (int id : p) if (id < 0 || (size_t) id >= sounds_.size()) return fail("pool id out of range");
  }

  // ---- buildBank: describeSources, the style fit table, the character cut, the kit descriptors (session.js / sourcefit.js) ----
  size_t nPack = 0; while (nPack < sources_.size() && sources_[nPack].kind != Kind::Kit) ++nPack;
  auto isRegional = [&](const std::string& id) { return std::find(regional_.begin(), regional_.end(), id) != regional_.end(); };
  auto tagShare = [&](const Source& s, int type) {
    int n = 0, t = 0;
    for (const auto& p : s.pools) for (int id : p) { ++t; if (hasTag(id, type)) ++n; }
    return t ? (double) n / (double) t : 0.0;
  };
  const int tMetal = typeIndex("METALLIC"), tHand = typeIndex("HAND DRUM"), tBit = typeIndex("8-BIT");
  auto shares = [&](const Source& s, const std::string& idForRegional) {
    Shares sh; sh.ind = tagShare(s, tMetal); sh.hand = isRegional(idForRegional) ? 1.0 : tagShare(s, tHand); sh.bit = tagShare(s, tBit); return sh;
  };
  // describeSources (first nPack sources; the reference range excludes 'all')
  static const char* WORLD_IDS[3] = { "pack:aksak", "pack:malfuf", "pack:wahda" };
  std::vector<Desc> desc(nPack);
  for (size_t i = 0; i < nPack; ++i) {
    const Source& s = sources_[i];
    std::vector<int> ids, all;
    for (int v : { (int) HAT_CLOSED, (int) SNARE, (int) CLAP }) ids.insert(ids.end(), s.pools[(size_t) v].begin(), s.pools[(size_t) v].end());
    for (const auto& p : s.pools) all.insert(all.end(), p.begin(), p.end());
    const auto& use = ids.size() >= 3 ? ids : all;
    std::vector<double> cs, ds;
    for (int id : use) { cs.push_back(sounds_[(size_t) id].f.centroid_hz); ds.push_back(sounds_[(size_t) id].f.decay_ms); }
    const double c = med(cs), d = med(ds);
    int core = 0; for (int v : CORE_V) if (s.pools[(size_t) v].size() >= 3) ++core;
    Desc x; x.lc = v8fd::log2(c); x.ld = v8fd::log2(std::max(d, 5.0)); x.cov = (double) core / 5.0;
    x.hand = false; for (auto* w : WORLD_IDS) if (s.id == w) x.hand = true;
    desc[i] = x;
  }
  double c0 = 1e300, c1 = -1e300, d0 = 1e300, d1 = -1e300;
  for (size_t i = 0; i < nPack; ++i) if (sources_[i].id != "all") { c0 = std::min(c0, desc[i].lc); c1 = std::max(c1, desc[i].lc); d0 = std::min(d0, desc[i].ld); d1 = std::max(d1, desc[i].ld); }
  for (auto& x : desc) { x.bright = clamp01((x.lc - c0) / (c1 - c0)); x.tight = clamp01(1 - (x.ld - d0) / (d1 - d0)); }

  auto handOk = [&](const StyleInfo& st) { return std::find(handGenres_.begin(), handGenres_.end(), st.genre) != handGenres_.end(); };
  auto bitOk = [&](const StyleInfo& st) { return std::find(bitStyles_.begin(), bitStyles_.end(), st.key) != bitStyles_.end(); };
  auto charCut = [&](const StyleInfo& st, const Shares& sh) {
    const double grit = GRIT_K * std::max(0.0, sh.ind - st.grit);
    return grit + (handOk(st) ? 0.0 : CHAR_K * sh.hand) + (bitOk(st) ? 0.0 : CHAR_K * sh.bit);
  };
  std::vector<Shares> SH(sources_.size());
  for (size_t i = 0; i < nPack; ++i) SH[i] = shares(sources_[i], sources_[i].id);
  fit_.assign(styles_.size(), std::vector<double>());
  for (size_t st = 0; st < styles_.size(); ++st)
    for (size_t i = 0; i < nPack; ++i) {
      const double f = sourceFit((int) st, sources_[i], desc[i], nullptr);
      fit_[st].push_back(std::max(0.0, f - charCut(styles_[st], SH[i])));
    }
  for (size_t i = 0; i < nPack; ++i) { sources_[i].desc = desc[i]; sources_[i].shares = SH[i]; }
  // kits (D32): scored from their own sounds
  for (size_t i = nPack; i < sources_.size(); ++i) {
    Source& k = sources_[i];
    const Source& par = sources_[(size_t) k.pack];
    const Shares sh = shares(k, par.id);
    // describeKit
    std::vector<int> ids, all;
    for (int v : { (int) HAT_CLOSED, (int) SNARE, (int) CLAP }) ids.insert(ids.end(), k.pools[(size_t) v].begin(), k.pools[(size_t) v].end());
    for (const auto& p : k.pools) all.insert(all.end(), p.begin(), p.end());
    const std::vector<int>* use = ids.size() >= 2 ? &ids : all.size() >= 2 ? &all : nullptr;
    const Desc& pd = desc[(size_t) k.pack];
    Desc d; d.bright = pd.bright; d.tight = pd.tight;
    if (use) {
      std::vector<double> cs, ds;
      for (int id : *use) { cs.push_back(sounds_[(size_t) id].f.centroid_hz); ds.push_back(sounds_[(size_t) id].f.decay_ms); }
      const double c = med(cs), dd = med(ds);
      d.bright = clamp01((v8fd::log2(c) - c0) / (c1 - c0)); d.tight = clamp01(1 - (v8fd::log2(std::max(dd, 5.0)) - d0) / (d1 - d0));
    }
    int core = 0; for (int v : CORE_V) if (k.pools[(size_t) v].size() >= 1) ++core;
    d.cov = 0.5 * ((double) core / 5.0) + 0.5 * pd.cov;
    d.hand = sh.hand >= 0.5;
    k.desc = d; k.shares = sh;
    const std::vector<int>* kicks = k.pools[KICK].empty() ? &par.pools[KICK] : &k.pools[KICK];
    for (size_t st = 0; st < styles_.size(); ++st) {
      Source pseudo; pseudo.id = par.id;   // only id and the kick pool are read by sourceFit
      fit_[st].push_back(std::max(0.0, sourceFit((int) st, pseudo, d, kicks) - charCut(styles_[st], sh)));
    }
  }
  return true;
}

// sourcefit.js sourceFit; kickOverride = the pool to use for the kick fit instead of src.pools.kick
double Bank::sourceFit(int style, const Source& src, const Desc& desc, const std::vector<int>* kickOverride) const {
  const StyleInfo& p = styles_[(size_t) style];
  const std::vector<int>& kicks = kickOverride ? *kickOverride : src.pools[KICK];
  double kickFit = 0.4;
  if (!kicks.empty()) {
    double acc = 0;
    for (int i : kicks) acc = acc + clamp01((soundFit(KICK, sounds_[(size_t) i].f, style) + 4) / 7);
    kickFit = acc / (double) kicks.size();
  }
  const double brightFit = 1 - std::fabs(desc.bright - p.bright), tightFit = 1 - std::fabs(desc.tight - p.tight);
  const double w = p.world;
  const double wK = 0.4 - 0.15 * w, wB = 0.2 - 0.05 * w, wT = 0.2 - 0.05 * w, wC = 0.2 - 0.2 * w, wW = 0.45 * w;
  const double cover = desc.cov, worldTerm = 1 - 0.0 * (desc.hand ? 1 : 0);
  const double base = wK * kickFit + wB * brightFit + wT * tightFit + wC * cover + wW * (desc.hand ? 1.0 : 0.0);
  double aff = 0;
  auto it = p.affinity.find(src.id); if (it != p.affinity.end()) aff = it->second;
  const double off = desc.hand && w < 0.3 ? HAND_OFF : 0;
  return clamp01(base / (wK + wB + wT + wC + wW) * worldTerm + aff - off);
}

// ------------------------------------------------------------------------------------------------ judge
namespace {
double semis(double a, double b) { return 12 * v8fd::log2(a / b); }
double outside(bool has, double hz, const double r[2]) {
  if (!has || hz <= 0) return 0;
  if (hz < r[0]) return -semis(hz, r[0]);
  if (hz > r[1]) return semis(hz, r[1]);
  return 0;
}
bool isLongLow(const Features& f) { return f.is808 || (f.duration_s >= LONG_MIN_S && f.low_ratio >= LONG_LOW_RATIO); }
double cosine(const std::array<double, 64>& a, const std::array<double, 64>& b) {
  double d = 0, na = 0, nb = 0;
  for (size_t i = 0; i < 64; ++i) { d += a[i] * b[i]; na += a[i] * a[i]; nb += b[i] * b[i]; }
  return na > 0 && nb > 0 ? d / std::sqrt(na * nb) : 0;
}
}  // namespace

double Bank::soundFit(int voice, const Features& f, int style) const {
  const StyleInfo& st = styles_[(size_t) style];
  double s = 0;
  if (f.start_offset_ms > START_MAX_MS) s -= 4;
  if (voice == KICK) {
    const int ch = st.kickChar;
    if (ch == 1) s += isLongLow(f) ? 2 : -1.5;
    else if (ch == 2) s += (!f.is808 && f.decay_ms < SHORT_DECAY_MS) ? 2 : -2;
    else s += (!f.is808 && f.decay_ms >= 120 && f.decay_ms <= 600) ? 1.5 : (f.is808 ? -1.5 : -0.5);
    const double* r = f.is808 ? st.e808Hz : st.kickHz;
    const double o = outside(f.hasPitch, f.pitch_hz, r);
    s += o == 0 ? (f.hasPitch ? 1 : 0) : -std::min(2.0, std::fabs(o) / 4);
  }
  if (voice == HAT_CLOSED && f.duration_s > 0.35) s -= 1;
  return s;
}

std::vector<std::string> Bank::violations(const std::array<int, kVoices>& kit, int style, const Pools* hist) const {
  std::vector<std::string> out;
  auto F = [&](int v) -> const Features* { return kit[(size_t) v] < 0 ? nullptr : &sounds_[(size_t) kit[(size_t) v]].f; };
  const StyleInfo& st = styles_[(size_t) style];
  for (int v = 0; v < kVoices; ++v) { auto* f = F(v); if (f && f->start_offset_ms > START_MAX_MS) out.push_back(std::string("late_start:") + kVoiceNames[v]); }
  const Features* k = F(KICK);
  if (k) {
    const int ch = st.kickChar;
    if (ch == 1 && !isLongLow(*k)) out.push_back("kick_not_long_low");
    if (ch == 2 && (k->is808 || k->decay_ms >= SHORT_DECAY_MS)) out.push_back("kick_not_short");
    if (ch == 0 && k->is808) out.push_back("kick_is_808_in_mid_style");
    if (outside(k->hasPitch, k->pitch_hz, k->is808 ? st.e808Hz : st.kickHz) != 0) out.push_back("kick_pitch_out_of_range");
  }
  const Features *hc = F(HAT_CLOSED), *sn = F(SNARE), *cl = F(CLAP), *ho = F(HAT_OPEN);
  if (hc && sn && !(hc->centroid_hz > sn->centroid_hz)) out.push_back("hat_not_brighter_than_snare");
  if (sn && k && !(sn->centroid_hz > k->centroid_hz)) out.push_back("snare_not_brighter_than_kick");
  if (cl && k && !(cl->centroid_hz > k->centroid_hz)) out.push_back("clap_not_brighter_than_kick");
  if (ho && hc && !(ho->duration_s > hc->duration_s)) out.push_back("open_hat_not_longer");
  std::vector<int> ids; for (int v = 0; v < kVoices; ++v) if (kit[(size_t) v] >= 0) ids.push_back(v);
  for (size_t i = 0; i < ids.size(); ++i) for (size_t j = i + 1; j < ids.size(); ++j) {
    const int a = ids[i], b = ids[j];
    if (kit[(size_t) a] == kit[(size_t) b] || cosine(sounds_[(size_t) kit[(size_t) a]].f.fp, sounds_[(size_t) kit[(size_t) b]].f.fp) > FP_DUP_COS)
      out.push_back(std::string("near_identical:") + kVoiceNames[a] + "+" + kVoiceNames[b]);
  }
  if (hist) for (int v = 0; v < kVoices; ++v) if (kit[(size_t) v] >= 0 && contains((*hist)[(size_t) v], kit[(size_t) v])) out.push_back(std::string("repeat_recent:") + kVoiceNames[v]);
  return out;
}

double Bank::scoreKit(const std::array<int, kVoices>& kit, int style, const Pools& hist) const {
  double s = 0;
  for (int v = 0; v < kVoices; ++v) if (kit[(size_t) v] >= 0) s += soundFit(v, sounds_[(size_t) kit[(size_t) v]].f, style);
  for (const auto& r : violations(kit, style, &hist)) {
    const std::string name = r.substr(0, r.find(':'));
    double pen = 1;
    if (name == "late_start") pen = 4; else if (name == "kick_not_long_low") pen = 3; else if (name == "kick_not_short") pen = 3;
    else if (name == "kick_is_808_in_mid_style") pen = 2; else if (name == "kick_pitch_out_of_range") pen = 1; else if (name == "hat_not_brighter_than_snare") pen = 3;
    else if (name == "snare_not_brighter_than_kick") pen = 3; else if (name == "clap_not_brighter_than_kick") pen = 2.5; else if (name == "open_hat_not_longer") pen = 3;
    else if (name == "near_identical") pen = 5; else if (name == "repeat_recent") pen = 2;
    const bool zero = r.rfind("late_start", 0) == 0 || r.rfind("kick_pitch", 0) == 0;
    s -= pen * (zero ? 0 : 1);
  }
  auto F3 = [&](int v, bool& has) { has = false; if (kit[(size_t) v] < 0) return 0.0; has = true; const Features& f = sounds_[(size_t) kit[(size_t) v]].f; return f.hasPitch ? f.pitch_hz : f.centroid_hz; };
  bool h0, h1, h2; const double t0 = F3(TOM_LOW, h0), t1 = F3(TOM_MID, h1), t2 = F3(TOM_HIGH, h2);
  if (h0 && h1) s += t0 < t1 ? 0.5 : -0.5;
  if (h1 && h2) s += t1 < t2 ? 0.5 : -0.5;
  return s;
}

RollResult Bank::rollKit(int style, const Pools& pools, const Pools& fallback, uint32_t seed, const std::string& salt, const std::array<int, kVoices>& locks, const Pools& hist, int N) const {
  const std::string& styleKey = styles_[(size_t) style].key;
  Rng r((seed) ^ hash32(styleKey + "|" + salt));
  Pools pool; std::array<std::vector<double>, kVoices> cum; std::array<bool, kVoices> borrowed{};
  for (int v = 0; v < kVoices; ++v) {
    std::vector<int> p = pools[(size_t) v];
    if (p.empty() && !fallback[(size_t) v].empty()) { p = fallback[(size_t) v]; borrowed[(size_t) v] = true; }
    std::vector<int> q = p;
    const auto& h = hist[(size_t) v];
    if (!h.empty()) { std::vector<int> w; for (int id : p) if (!contains(h, id)) w.push_back(id); if (!w.empty()) q = w; }
    { std::vector<int> w2; for (int id : q) if (!(sounds_[(size_t) id].f.start_offset_ms > START_MAX_MS)) w2.push_back(id); if (!w2.empty()) q = w2; }
    pool[(size_t) v] = q;
    auto& c = cum[(size_t) v]; c.resize(q.size()); double acc = 0;
    for (size_t i = 0; i < q.size(); ++i) { acc += v8fd::exp(soundFit(v, sounds_[(size_t) q[i]].f, style) / 1.2); c[i] = acc; }
  }
  RollResult res; res.kit.fill(-1);
  std::array<int, kVoices> best; best.fill(-1); double bestScore = -1e9; bool haveBest = false;
  for (int n = 0; n < N; ++n) {
    std::array<int, kVoices> kit;
    for (int v = 0; v < kVoices; ++v) {
      if (locks[(size_t) v] >= 0) { kit[(size_t) v] = locks[(size_t) v]; continue; }
      const auto& q = pool[(size_t) v]; const auto& c = cum[(size_t) v];
      if (q.empty()) { kit[(size_t) v] = -1; continue; }
      const double x = r.next() * c.back();
      size_t lo = 0, hi = c.size() - 1;
      while (lo < hi) { const size_t m = (lo + hi) >> 1; if (c[m] >= x) hi = m; else lo = m + 1; }
      kit[(size_t) v] = q[lo];
    }
    const double sc = scoreKit(kit, style, hist); res.scores.push_back(sc);
    if (sc > bestScore) { bestScore = sc; best = kit; haveBest = true; }
  }
  if (!haveBest) best.fill(-1);
  res.kit = best; res.score = bestScore;
  for (int v = 0; v < kVoices; ++v) res.borrowed[(size_t) v] = borrowed[(size_t) v] && best[(size_t) v] >= 0 && locks[(size_t) v] < 0;
  return res;
}

double Bank::gainDb(int voice, int id) const {
  if (id < 0) return 0;
  const Features& f = sounds_[(size_t) id].f;
  double g = KICK_RMS_DB + LEVEL_DB[voice] - f.rms_dbfs;
  g = std::min(g, PEAK_CEIL_DB - f.peak_dbfs);
  return std::max(GAIN_MIN_DB, std::min(GAIN_MAX_DB, g));
}

// ------------------------------------------------------------------------------------------------ source roll, fits
Pools Bank::effPools(int si) const {
  const Source& k = sources_[(size_t) si];
  if (k.pack < 0) return k.pools;
  Pools o;
  for (int v = 0; v < kVoices; ++v) o[(size_t) v] = k.pools[(size_t) v].empty() ? sources_[(size_t) k.pack].pools[(size_t) v] : k.pools[(size_t) v];
  return o;
}
std::pair<double, double> Bank::typedShare(int type, int si) const {
  const long key = (long) type * 100000L + si;
  { std::lock_guard<std::mutex> l(memoMx_); auto it = typedMemo_.find(key); if (it != typedMemo_.end()) return it->second; }
  const Pools pools = effPools(si);
  int core = 0, tot = 0, tg = 0, nd = 0;
  for (int i = 0; i < 4; ++i) {
    const int v = CORE_V[i];
    if (!typeDefines_[(size_t) type][(size_t) v]) continue;
    ++nd;
    for (int id : pools[(size_t) v]) if (hasTag(id, type)) { ++core; break; }
  }
  if (nd == 0) nd = 1;
  for (int v = 0; v < kVoices; ++v) for (int id : pools[(size_t) v]) { ++tot; if (hasTag(id, type)) ++tg; }
  const std::pair<double, double> r((double) core / (double) nd, tot ? (double) tg / (double) tot : 0.0);
  { std::lock_guard<std::mutex> l(memoMx_); typedMemo_[key] = r; }
  return r;
}
bool Bank::kitAllowed(int si, int style) const {
  const Gate& g = sources_[(size_t) si].gate;
  if (g.kind == 0) return true;
  const StyleInfo& st = styles_[(size_t) style];
  if (g.kind == 1) return std::find(g.items.begin(), g.items.end(), st.genre) != g.items.end();
  for (const auto& t : g.items) if (std::find(st.offered.begin(), st.offered.end(), t) == st.offered.end()) return false;
  return true;
}
std::vector<double> Bank::fitsNow(int style, int type) const {
  const auto& row = fit_[(size_t) style];
  std::vector<double> base(row.size());
  for (size_t i = 0; i < row.size(); ++i) base[i] = kitAllowed((int) i, style) ? row[i] : -1;
  if (type < 0) return base;
  std::vector<double> out(base.size());
  for (size_t i = 0; i < base.size(); ++i) {
    const auto cs = typedShare(type, (int) i);
    out[i] = cs.first < 0.5 || base[i] < 0 ? -1 : 0.6 * base[i] + 0.4 * std::min(1.0, cs.second * 2.5);
  }
  return out;
}
int Bank::rollKitSource(const std::vector<double>& fits, const std::vector<int>& idsIn, const std::vector<int>& history, uint32_t seed, int style) const {
  std::vector<int> hist = history; if (hist.size() > (size_t) KIT_HISTORY) hist.erase(hist.begin(), hist.end() - KIT_HISTORY);
  Rng r(seed ^ hash32("kit|" + styles_[(size_t) style].key));
  std::vector<int> ids;
  for (int i : idsIn) if (fits[(size_t) i] >= 0 && !contains(hist, i)) ids.push_back(i);
  if (ids.size() < 6) { ids.clear(); for (int i : idsIn) if (!contains(hist, i)) ids.push_back(i); }
  std::stable_sort(ids.begin(), ids.end(), [&](int a, int b) { const double d = fits[(size_t) b] - fits[(size_t) a]; if (d != 0) return d < 0; return a < b; });
  if (ids.size() > (size_t) KIT_TOP) ids.resize((size_t) KIT_TOP);
  if (ids.empty()) return idsIn.empty() ? 0 : idsIn[0];
  const double best = fits[(size_t) ids[0]];
  { std::vector<int> t; for (size_t k = 0; k < ids.size(); ++k) if (k < 6 || fits[(size_t) ids[k]] >= best - KIT_GAP) t.push_back(ids[k]); ids = t; }
  std::vector<double> w; double tot = 0;
  for (int i : ids) w.push_back(v8fd::exp((fits[(size_t) i] - best) / KIT_TEMP));
  for (double x : w) tot = tot + x;
  double x = r.next() * tot;
  for (size_t k = 0; k < ids.size(); ++k) { x -= w[k]; if (x <= 0) return ids[k]; }
  return ids.back();
}

Pools Bank::borrowFall(int si, int style) const {
  const auto& fit = fit_[(size_t) style];
  std::vector<int> order;
  for (size_t i = 0; i < sources_.size(); ++i) if ((int) i != si && sources_[i].kind != Kind::All && sources_[i].kind != Kind::Kit) order.push_back((int) i);
  std::stable_sort(order.begin(), order.end(), [&](int a, int b) { const double d = fit[(size_t) b] - fit[(size_t) a]; if (d != 0) return d < 0; return a < b; });
  Pools out; const int par = sources_[(size_t) si].pack;
  for (int v = 0; v < kVoices; ++v) {
    if (!sources_[(size_t) si].pools[(size_t) v].empty()) continue;
    if (par >= 0 && !sources_[(size_t) par].pools[(size_t) v].empty()) { out[(size_t) v] = sources_[(size_t) par].pools[(size_t) v]; continue; }
    int d = -1;
    for (int i : order) if (sources_[(size_t) i].pools[(size_t) v].size() >= 3) { d = i; break; }
    if (d < 0) for (int i : order) if (!sources_[(size_t) i].pools[(size_t) v].empty()) { d = i; break; }
    if (d >= 0) out[(size_t) v] = sources_[(size_t) d].pools[(size_t) v];
  }
  return out;
}

void Bank::typedPools(int type, const Pools& pools, const Pools& fall, Pools& P, Pools& F, std::array<bool, kVoices>& anyV) const {
  anyV.fill(false);
  if (type < 0) { P = pools; F = fall; return; }
  for (int v = 0; v < kVoices; ++v) {
    const auto& p = pools[(size_t) v]; const auto& f = fall[(size_t) v];
    std::vector<int> pt, ft;
    for (int id : p) if (hasTag(id, type)) pt.push_back(id);
    for (int id : f) if (hasTag(id, type)) ft.push_back(id);
    P[(size_t) v] = pt.empty() ? p : pt; F[(size_t) v] = ft.empty() ? f : ft;
    if (pt.empty() && (!p.empty() || ft.empty())) anyV[(size_t) v] = true;   // BORROW holds every voice
  }
}

// ------------------------------------------------------------------------------------------------ session
int Bank::rollSrc(State& s, uint32_t seed) const {
  std::vector<int> kits; for (int x : vis_) if (sources_[(size_t) x].kind == Kind::Kit) kits.push_back(x);
  const int i = rollKitSource(fitsNow(s.style, s.type), kits, s.srcHist, seed, s.style);
  s.srcHist.push_back(i); if (s.srcHist.size() > (size_t) kSrcHistMax) s.srcHist.erase(s.srcHist.begin());
  return i;
}

void Bank::resetFall(State& s) const {
  s.fall = borrowFall(s.src, s.style);
  Pools P, F; typedPools(s.type, sources_[(size_t) s.src].pools, s.fall, P, F, s.anyV);
}

void Bank::rollSounds(State& s) const {
  const Source& src = sources_[(size_t) s.src];
  std::array<int, kVoices> locks; locks.fill(-1);
  for (int row = 0; row < kRows; ++row) if (s.sLock[(size_t) row]) for (int v : rowVoices(row)) if (s.kit[(size_t) v] >= 0) locks[(size_t) v] = s.kit[(size_t) v];
  s.fall = borrowFall(s.src, s.style);
  Pools P, F; typedPools(s.type, src.pools, s.fall, P, F, s.anyV);
  const RollResult res = rollKit(s.style, P, F, s.sseed, src.id, locks, s.hist, kCandidates);
  for (int v = 0; v < kVoices; ++v) {
    if (locks[(size_t) v] >= 0 || res.kit[(size_t) v] < 0) continue;
    s.hist[(size_t) v].push_back(res.kit[(size_t) v]);
    if (s.hist[(size_t) v].size() > (size_t) kHistory) s.hist[(size_t) v].erase(s.hist[(size_t) v].begin());
  }
  s.kit = res.kit; s.borrowed = res.borrowed;
}

bool Bank::stepSound(State& s, int v, int dir) const {
  const std::vector<int>* pool = &sources_[(size_t) s.src].pools[(size_t) v];
  if (pool->empty()) pool = &s.fall[(size_t) v];
  if (pool->empty()) return false;
  const int n = (int) pool->size();
  int i = -1; for (int k = 0; k < n; ++k) if ((*pool)[(size_t) k] == s.kit[(size_t) v]) { i = k; break; }
  i = i < 0 ? (dir > 0 ? 0 : n - 1) : ((i + dir) % n + n) % n;
  s.kit[(size_t) v] = (*pool)[(size_t) i];
  return true;
}

void Bank::opGenerate(State& s, uint32_t seed, bool keepSrc) const {
  s.sseed = seed;
  if (!s.srcLock && !keepSrc) s.src = rollSrc(s, s.sseed);
  rollSounds(s);
}
void Bank::opSounds(State& s, uint32_t seed) const {
  s.sseed = seed;
  if (!s.srcLock) s.src = rollSrc(s, s.sseed);
  rollSounds(s);
}
void Bank::opSetType(State& s, int type) const {
  s.type = type;
  if (!s.srcLock) s.src = rollSrc(s, s.sseed);
  rollSounds(s);
}
void Bank::opSetStyle(State& s, int style) const {
  const int old = s.style; s.style = style;
  if (s.type >= 0 && !offers(style, s.type)) s.type = -1;
  if (style != old) rollSounds(s);
}
void Bank::opPickSource(State& s, int src, uint32_t seed) const {
  s.srcLock = true;
  const int n = (int) sources_.size(); src = ((src % n) + n) % n;
  s.srcHist.push_back(src); if (s.srcHist.size() > (size_t) kSrcHistMax) s.srcHist.erase(s.srcHist.begin());
  s.src = src; s.sseed = seed;
  rollSounds(s);
}

}}  // namespace sensei::sound
