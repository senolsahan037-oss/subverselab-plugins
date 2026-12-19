// engine/dna.js (normalizeDna, buildMeter), engine/blend.js and the embedded style tables.
#include <algorithm>
#include <cstring>
#include "internal.h"
#include "sensei_data.h"

namespace sensei {

const char* const kVoiceNames[kNumVoices] = {"kick", "snare", "clap", "rim", "hat_closed", "hat_open", "ride",
                                             "crash", "tom_low", "tom_mid", "tom_high", "perc", "shaker"};
int voiceIndex(const std::string& name) {
  for (int i = 0; i < kNumVoices; i++) if (name == kVoiceNames[i]) return i;
  return -1;
}

static double clampd(double x, double a, double b) { return x < a ? a : x > b ? b : x; }
static double numd(double x, double d) { return std::isfinite(x) ? x : d; }

// perStep for an array input: out[i] = num(v[i % v.length], def)
static std::vector<double> perStepArr(const std::vector<double>& v, int n, double def) {
  std::vector<double> out((size_t)n, def);
  if (v.empty()) return out;
  for (int i = 0; i < n; i++) out[(size_t)i] = numd(v[(size_t)i % v.size()], def);
  return out;
}

struct MeterBuild {
  Meter meter;
  std::vector<char> strong;
  std::vector<double> pulse;
  std::vector<char> offbeat8;
  double beatSteps = 4;
  bool hasBeatTicks = false;
  double beatTicks = 0;
  bool ok = true;
};

static MeterBuild buildMeter(const Meter& m, int S, int rawBarTicks) {
  MeterBuild r;
  r.strong.assign((size_t)S, 0);
  r.pulse.assign((size_t)S, 1.0);
  r.offbeat8.assign((size_t)S, 0);
  bool plain44 = false;
  if (m.num == 4 && m.den == 4 && m.groups.size() == 4) {
    plain44 = true;
    for (int g : m.groups) if ((double)g != (double)S / 4) plain44 = false;
  }
  if (m.groups.empty() || plain44) {
    double beat = (double)S / 4;
    for (int s = 0; s < S; s++) {
      r.strong[(size_t)s] = jsmod(s, beat) == 0;
      double mm = jsmod(s, beat);
      r.pulse[(size_t)s] = mm == 0 ? 0.0 : mm * 2 == beat ? 0.5 : 1.0;
      r.offbeat8[(size_t)s] = (S % 4 == 0) && jsmod(s, beat) == beat / 2;
    }
    r.meter.num = 4; r.meter.den = 4;
    r.meter.groups.assign(4, (int)beat);
    r.meter.odd = false;
    r.beatSteps = beat;
    r.hasBeatTicks = false;
    return r;
  }
  int sum = 0;
  for (int g : m.groups) {
    if (!(g >= 2)) { r.ok = false; return r; }
    sum += g;
  }
  if (sum != S) { r.ok = false; return r; }
  int pos = 0, minG = 1000000000;
  for (int g : m.groups) {
    r.strong[(size_t)pos] = 1; r.pulse[(size_t)pos] = 0;
    for (int k = 2; k < g; k += 2) r.pulse[(size_t)(pos + k)] = 0.5;
    if (g >= 4) r.offbeat8[(size_t)(pos + 2)] = 1;
    if (g < minG) minG = g;
    pos += g;
  }
  r.meter.num = m.num ? m.num : S / 2;
  r.meter.den = m.den ? m.den : 8;
  r.meter.groups = m.groups;
  r.meter.odd = !(r.meter.den == 4 && r.meter.num == 4);
  r.beatSteps = minG;
  r.hasBeatTicks = true;
  r.beatTicks = 4.0 * (double)(rawBarTicks ? rawBarTicks : 3840) / (double)S;
  return r;
}

Dna normalizeDna(const Dna& raw) {
  Dna dna;
  int S = raw.stepsPerBar ? raw.stepsPerBar : 16;
  int barTicks = raw.barTicks ? raw.barTicks : 3840;
  if (barTicks % S != 0) { dna.valid = false; return dna; }
  int cellBars = raw.cellBars ? raw.cellBars : 2;
  int n = S * cellBars;
  MeterBuild mt = buildMeter(raw.meter, S, raw.barTicks);
  if (!mt.ok) { dna.valid = false; return dna; }
  dna.style = raw.style.empty() ? "unnamed" : raw.style;
  dna.meter = mt.meter; dna.strong = mt.strong; dna.pulse = mt.pulse; dna.offbeat8 = mt.offbeat8;
  dna.beatSteps = mt.beatSteps;
  dna.beatTicks = mt.hasBeatTicks && mt.beatTicks != 0 ? mt.beatTicks : (double)barTicks / 4;
  dna.fixture = raw.fixture;
  dna.live = raw.live;
  dna.stepsPerBar = S; dna.barTicks = barTicks; dna.cellBars = cellBars;
  dna.tempoMin = raw.tempoMin; dna.tempoMax = raw.tempoMax; dna.tempoDef = raw.tempoDef;
  dna.swing = clampd(numd(raw.swing, 50), 50, 75);
  dna.swing8 = clampd(numd(raw.swing8, 50), 50, 75);
  dna.kickMaxOffbeats = raw.kickMaxOffbeats;
  dna.kickAvoidSnare = raw.kickAvoidSnare;
  dna.pickupRate = raw.pickupRate;
  dna.variation = raw.variation.empty() ? "measured" : raw.variation;
  dna.feelSource = raw.feelSource;
  dna.hasFillWeights = raw.hasFillWeights;
  dna.fillWeights = raw.fillWeights;
  dna.hasFillStyle = raw.hasFillStyle && !raw.fillStyle.empty();
  dna.fillStyle = dna.hasFillStyle ? raw.fillStyle : std::string();
  for (int v = 0; v < kNumVoices; v++) {
    const VoiceDna& r = raw.voices[(size_t)v];
    if (!r.present) continue;
    VoiceDna vd;
    vd.present = true;
    vd.probs = perStepArr(r.probs, n, 0);
    for (double& p : vd.probs) p = clampd(p, 0, 1);
    vd.velMed = perStepArr(r.velMed, n, 90);
    for (double& x : vd.velMed) x = clampd(x, 1, 127);
    vd.velSpread = perStepArr(r.velSpread, n, 8);
    for (double& x : vd.velSpread) x = clampd(x, 0, 60);
    for (int a : r.anchors) if (a >= 0 && a < n) vd.anchors.push_back(a);
    std::sort(vd.anchors.begin(), vd.anchors.end());  // ints: stability is irrelevant
    vd.energyMin = clampd(numd(r.energyMin, 0), 0, 1);
    vd.timMed = numd(r.timMed, 0);
    vd.timP10 = numd(r.timP10, numd(r.timMed, 0));
    vd.timP90 = numd(r.timP90, numd(r.timMed, 0));
    vd.swingScale = clampd(numd(r.swingScale, 1), 0, 1);
    vd.ghostShare = clampd(numd(r.ghostShare, 0), 0, 1);
    vd.flamRate = clampd(numd(r.flamRate, 0), 0, 1);
    vd.rollRate = clampd(numd(r.rollRate, 0), 0, 1);
    vd.rollR32 = r.rollR32; vd.rollR24 = r.rollR24; vd.rollR48 = r.rollR48; vd.rollR64 = r.rollR64;
    vd.rollRamp = r.rollRamp;
    vd.cycles = r.cycles;
    vd.cycleProb = clampd(numd(r.cycleProb, 0.92), 0, 1);
    if (r.hasHold) { vd.hasHold = true; vd.holdScale = clampd(numd(r.holdScale, 1), 0.4, 1); }
    if (isFillOnly(v)) vd.anchors.clear();
    if (v == KICK) vd.rollRate = 0;
    dna.voices[(size_t)v] = std::move(vd);
  }
  if (!dna.voices[KICK].present && !dna.voices[SNARE].present) { dna.valid = false; return dna; }
  // backbeat steps = anchors of snare and clap (rim when neither exists)
  std::vector<int> bb;
  std::vector<int> bbVoices;
  if (dna.voices[SNARE].present || dna.voices[CLAP].present) { bbVoices.push_back(SNARE); bbVoices.push_back(CLAP); }
  else bbVoices.push_back(RIM);
  for (int v : bbVoices) {
    if (!dna.voices[(size_t)v].present) continue;
    for (int a : dna.voices[(size_t)v].anchors) if (std::find(bb.begin(), bb.end(), a) == bb.end()) bb.push_back(a);
  }
  std::sort(bb.begin(), bb.end());
  dna.backbeat = bb;
  if (dna.live) {
    static const int order[] = {SHAKER, PERC, RIDE, HAT_OPEN, HAT_CLOSED, RIM, CLAP, SNARE, TOM_LOW, TOM_MID, TOM_HIGH, CRASH};
    for (int i = 0; i < n; i++) {
      std::vector<int> hv;
      for (int v = 0; v < kNumVoices; v++) {
        if (!isHand(v) || !dna.voices[(size_t)v].present) continue;
        const auto& an = dna.voices[(size_t)v].anchors;
        if (std::find(an.begin(), an.end(), i) != an.end()) hv.push_back(v);
      }
      size_t k = 0;
      while (hv.size() > 2 && k < 12) {
        int want = order[k++];
        auto it = std::find(hv.begin(), hv.end(), want);
        if (it == hv.end()) continue;
        auto& an = dna.voices[(size_t)want].anchors;
        an.erase(std::find(an.begin(), an.end(), i));
        hv.erase(it);
      }
    }
  }
  return dna;
}

// ---------------------------------------------------------------------------------------------
// Embedded styles
// ---------------------------------------------------------------------------------------------
static Dna rawFromData(const data::Tables& T, const data::StyleData& s) {
  Dna d;
  d.style = s.name;
  d.live = s.live != 0;
  d.stepsPerBar = s.S; d.barTicks = s.barTicks; d.cellBars = s.cellBars;
  if (s.hasMeter) {
    d.meter.num = s.mnum; d.meter.den = s.mden;
    for (int i = 0; i < s.nGroups; i++) d.meter.groups.push_back(T.I[s.groupsOff + i]);
  }
  d.tempoMin = s.tmin; d.tempoMax = s.tmax; d.tempoDef = s.tdef;
  d.swing = s.swing; d.swing8 = s.swing8;
  d.kickMaxOffbeats = s.kickMaxOffbeats; d.kickAvoidSnare = s.kickAvoidSnare != 0; d.pickupRate = s.pickupRate;
  d.variation = s.variation; d.feelSource = s.feelSource;
  for (int v = 0; v < kNumVoices; v++) {
    const data::VoiceData& x = T.voices[s.voicesOff + v];
    if (!x.present) continue;
    VoiceDna& vd = d.voices[(size_t)v];
    vd.present = true;
    vd.probs.assign(T.D + x.probsOff, T.D + x.probsOff + x.n);
    vd.velMed.assign(T.D + x.velMedOff, T.D + x.velMedOff + x.n);
    vd.velSpread.assign(T.D + x.velSpreadOff, T.D + x.velSpreadOff + x.n);
    vd.anchors.assign(T.I + x.anchorsOff, T.I + x.anchorsOff + x.nAnchors);
    vd.energyMin = x.energyMin;
    vd.timMed = x.tmed; vd.timP10 = x.tp10; vd.timP90 = x.tp90;
    vd.swingScale = x.swingScale; vd.ghostShare = x.ghostShare; vd.flamRate = x.flamRate; vd.rollRate = x.rollRate;
    vd.rollR32 = x.r32; vd.rollR24 = x.r24; vd.rollR48 = x.r48; vd.rollR64 = x.r64;
    vd.rollRamp = x.ramp;
    for (int c = 0; c < x.nCycles; c++) {
      const data::CycleData& cd = T.cycles[x.cyclesOff + c];
      Cycle cy;
      cy.intervals = cd.intervals != 0; cy.k = cd.k; cy.n = cd.n; cy.rot = cd.rot; cy.hasList = cd.hasList != 0;
      for (int i = 0; i < cd.listN; i++) cy.list.push_back(T.I[cd.listOff + i]);
      vd.cycles.push_back(cy);
    }
    vd.cycleProb = x.cycleProb;
  }
  return d;
}

static const std::vector<Dna>& allStyles() {
  static const std::vector<Dna> v = [] {
    const data::Tables& T = data::tables();
    std::vector<Dna> out;
    for (int i = 0; i < T.nStyles; i++) out.push_back(normalizeDna(rawFromData(T, T.styles[i])));
    return out;
  }();
  return v;
}
static const std::vector<StyleEntry>& allEntries() {
  static const std::vector<StyleEntry> v = [] {
    const data::Tables& T = data::tables();
    std::vector<StyleEntry> out;
    for (int i = 0; i < T.nStyles; i++) out.push_back({T.styles[i].name, T.styles[i].genre, T.styles[i].displayName});
    return out;
  }();
  return v;
}

int styleCount() { return data::tables().nStyles; }
const StyleEntry& styleEntry(int i) { return allEntries()[(size_t)i]; }
int styleIndex(const std::string& name) {
  const auto& e = allEntries();
  for (size_t i = 0; i < e.size(); i++) if (e[i].style == name) return (int)i;
  return -1;
}
const Dna& styleDna(int i) { return allStyles()[(size_t)i]; }
int genreCount() { return data::tables().nGenres; }
std::string genreName(int g) { return data::tables().genres[g].name; }
int genreFirstStyle(int g) { return data::tables().genres[g].firstStyle; }
int genreStyleCount(int g) { return data::tables().genres[g].nStyles; }

WeightSet fillWeightsFor(const std::string& style) {
  const data::Tables& T = data::tables();
  WeightSet out;
  for (int i = 0; i < kNumFillTypes; i++) { out.has[i] = false; out.w[i] = 0; }
  const data::WeightRow* row = nullptr;
  const data::WeightRow* def = nullptr;
  for (int i = 0; i < T.nWeights; i++) {
    if (style == T.weights[i].style) row = &T.weights[i];
    if (std::strcmp(T.weights[i].style, "default") == 0) def = &T.weights[i];
  }
  if (!row) row = def;
  if (!row) return out;
  for (int i = 0; i < kNumFillTypes; i++) {
    out.has[i] = (row->mask >> i) & 1;
    out.w[i] = row->w[i];
  }
  return out;
}

// ---------------------------------------------------------------------------------------------
// Blend (engine/blend.js)
// ---------------------------------------------------------------------------------------------
static double mix(double a, double b, double t) { return (1 - t) * a + t * b; }

static std::vector<double> mixArr(const std::vector<double>& a, const std::vector<double>& b, double t) {
  std::vector<double> out(a.size());
  for (size_t i = 0; i < a.size(); i++) out[i] = mix(a[i], b[i], t);
  return out;
}
static bool hasAnchor(const std::vector<int>& v, int i) { return std::find(v.begin(), v.end(), i) != v.end(); }

static VoiceDna blendVoice(const VoiceDna* va, const VoiceDna* vb, double t) {
  const VoiceDna* near = t < 0.5 ? va : vb;  // may be null
  VoiceDna out;
  out.present = true;
  if (!va || !vb) {
    double w = va ? 1 - t : t;
    const VoiceDna* base = va ? va : vb;
    out = *base;
    for (double& p : out.probs) p = p * w;
    out.anchors = near ? near->anchors : std::vector<int>();
    out.hasHold = false; out.holdScale = 1;
    out.present = true;
    return out;
  }
  std::vector<int> keep = near->anchors;
  const std::vector<int>& other = t < 0.5 ? vb->anchors : va->anchors;
  for (int i : other) if (hasAnchor(va->anchors, i) && hasAnchor(vb->anchors, i) && !hasAnchor(keep, i)) keep.push_back(i);
  std::sort(keep.begin(), keep.end());
  out.anchors = keep;
  out.rollR32 = mix(va->rollR32, vb->rollR32, t);
  out.rollR24 = mix(va->rollR24, vb->rollR24, t);
  out.rollR48 = mix(va->rollR48, vb->rollR48, t);
  out.rollR64 = mix(va->rollR64, vb->rollR64, t);
  out.probs = mixArr(va->probs, vb->probs, t);
  auto expected = [](const VoiceDna* v) {
    double e = 0;
    for (size_t i = 0; i < v->probs.size(); i++) e += hasAnchor(v->anchors, (int)i) ? 1.0 : v->probs[i];
    return e;
  };
  double nAnch = 0, rest = 0;
  for (size_t i = 0; i < out.probs.size(); i++) {
    if (hasAnchor(out.anchors, (int)i)) nAnch++; else rest += out.probs[i];
  }
  double sc = rest > 0 ? (mix(expected(va), expected(vb), t) - nAnch) / rest : 1;
  out.velMed = mixArr(va->velMed, vb->velMed, t);
  out.velSpread = mixArr(va->velSpread, vb->velSpread, t);
  out.energyMin = mix(va->energyMin, vb->energyMin, t);
  out.timMed = mix(va->timMed, vb->timMed, t);
  out.timP10 = mix(va->timP10, vb->timP10, t);
  out.timP90 = mix(va->timP90, vb->timP90, t);
  out.swingScale = mix(va->swingScale, vb->swingScale, t);
  out.ghostShare = mix(va->ghostShare, vb->ghostShare, t);
  out.flamRate = mix(va->flamRate, vb->flamRate, t);
  out.rollRate = mix(va->rollRate, vb->rollRate, t);
  out.rollRamp = near->rollRamp;
  out.cycles = near->cycles;
  out.cycleProb = mix(va->cycleProb, vb->cycleProb, t);
  out.hasHold = false; out.holdScale = 1;
  if (sc < 0.999) { out.hasHold = true; out.holdScale = sc < 0.4 ? 0.4 : sc; }
  return out;
}

// JS: '' + (roundInt(t*1000)/1000) for a number with at most 3 decimals
static std::string jsThree(double k) {
  long v = (long)k;
  std::string s = std::to_string(v / 1000);
  long frac = v % 1000;
  if (frac != 0) {
    char buf[8];
    std::snprintf(buf, sizeof buf, "%03ld", frac);
    std::string f = buf;
    while (!f.empty() && f.back() == '0') f.pop_back();
    s += "." + f;
  }
  return s;
}

Dna blendDna(const Dna& dnaA, const Dna& dnaB, double t) {
  Dna a = normalizeDna(dnaA), b = normalizeDna(dnaB);
  t = t < 0 ? 0 : t > 1 ? 1 : t;
  const Dna& near = t < 0.5 ? a : b;
  if (a.stepsPerBar != b.stepsPerBar || a.barTicks != b.barTicks || a.cellBars != b.cellBars) return near;
  Dna raw;
  for (int v = 0; v < kNumVoices; v++) {
    const VoiceDna* va = a.voices[(size_t)v].present ? &a.voices[(size_t)v] : nullptr;
    const VoiceDna* vb = b.voices[(size_t)v].present ? &b.voices[(size_t)v] : nullptr;
    if (!va && !vb) continue;
    if (!va && t == 0) continue;
    if (!vb && t == 1) continue;
    raw.voices[(size_t)v] = blendVoice(va, vb, t);
  }
  WeightSet wa = fillWeightsFor(a.style), wb = fillWeightsFor(b.style);
  raw.hasFillWeights = true;
  for (int i = 0; i < kNumFillTypes; i++) {
    double x = wa.has[i] ? wa.w[i] : 1, y = wb.has[i] ? wb.w[i] : 1;
    raw.fillWeights[(size_t)i] = mix(x, y, t);
  }
  double k = roundInt(t * 1000);
  raw.style = a.style + "~" + b.style + "@" + jsThree(k);
  raw.fixture = a.fixture && b.fixture;
  raw.live = near.live;
  raw.stepsPerBar = a.stepsPerBar; raw.barTicks = a.barTicks; raw.cellBars = a.cellBars;
  if (near.meter.odd) raw.meter = near.meter;
  raw.tempoMin = mix(a.tempoMin, b.tempoMin, t);
  raw.tempoMax = mix(a.tempoMax, b.tempoMax, t);
  raw.tempoDef = mix(a.tempoDef, b.tempoDef, t);
  raw.swing = mix(a.swing, b.swing, t);
  raw.swing8 = mix(a.swing8, b.swing8, t);
  raw.kickMaxOffbeats = roundInt(mix(a.kickMaxOffbeats, b.kickMaxOffbeats, t));
  raw.kickAvoidSnare = near.kickAvoidSnare;
  raw.pickupRate = mix(a.pickupRate, b.pickupRate, t);
  raw.feelSource = near.feelSource;
  raw.variation = near.variation;
  raw.hasFillStyle = true;
  raw.fillStyle = near.style;
  return normalizeDna(raw);
}

static Dna sliderOver(double position, const std::vector<int>& order) {
  int n = (int)order.size();
  double pos = position < 0 ? 0 : position > n - 1 ? n - 1 : position;
  int i = (int)std::floor(pos);
  double f = pos - i;
  const Dna& A = styleDna(order[(size_t)i]);
  if (f == 0 || i >= n - 1) return A;
  const Dna& B = styleDna(order[(size_t)i + 1]);
  return blendDna(A, B, f);
}

Dna sliderToDna(double position) {
  std::vector<int> order;
  for (int i = 0; i < styleCount(); i++) order.push_back(i);
  return sliderOver(position, order);
}

Dna genreSliderToDna(int genreIndex, double position) {
  std::vector<int> order;
  for (int i = 0; i < genreStyleCount(genreIndex); i++) order.push_back(genreFirstStyle(genreIndex) + i);
  return sliderOver(position, order);
}

}  // namespace sensei
