// engine/sensei.js: generate(), evolve(), tempoFit() and the metrics. Same operation order, same draws, same double arithmetic.
#include <algorithm>
#include <cstring>
#include <unordered_map>
#include <map>
#include <tuple>
#include "internal.h"

namespace sensei {
namespace {

const int DUR[kNumVoices] = {240, 240, 240, 120, 120, 480, 480, 1920, 360, 360, 360, 240, 120};
const int GIVE_WAY[12] = {SHAKER, PERC, RIDE, HAT_OPEN, HAT_CLOSED, RIM, CLAP, SNARE, TOM_LOW, TOM_MID, TOM_HIGH, CRASH};

struct Cell {
  bool present = false;
  double vel = 0;
  char kind = 'n';
  bool anchor = false;
  int roll = 0;
  int gap = 0;
};
typedef std::vector<Cell> CellRow;

struct RawEv {
  int voice = 0, bar = 0, step = 0, pos = 0;
  double vel = 0;
  char kind = 'n';
  bool anchor = false;
  int swingStep = 0, gi = 0, maxDur = 0;
  bool final_ = false;
  Event ev;  // for final (locked) events
};

struct Ctx {
  const Dna* dna = nullptr;
  int S = 16, barTicks = 3840, st = 240, cellBars = 2;
  int bars = 4;
  double density = 0, complexity = 0, swing = 0, humanize = 0, fill = 0, energy = 0;
  double bpm = 0, wf = 1;
  double densityK = 1, offK = 1, ghostMul = 1, rollMul = 1, varMul = 1;
  std::array<bool, kNumVoices> locked{};
  std::vector<std::string> avoidFills;
  bool hasFitBack = false;
  double fbFactor = 1;
  bool odd() const { return dna->meter.odd; }
};

Ctx makeCtx(const Dna& dna, int bars, double density, double complexity, double swing, double humanize, double fill, double energy, double bpm, double wf) {
  Ctx c;
  c.dna = &dna;
  c.S = dna.stepsPerBar; c.barTicks = dna.barTicks; c.st = dna.barTicks / dna.stepsPerBar; c.cellBars = dna.cellBars;
  c.bars = bars;
  double d = c01(density), cx = c01(complexity);
  c.density = d; c.complexity = cx; c.swing = c01(swing); c.humanize = c01(humanize); c.fill = c01(fill); c.energy = c01(energy);
  c.bpm = bpm; c.wf = wf;
  c.densityK = d < 0.5 ? 0.3 + 1.4 * d : 1 + 3 * (d - 0.5);
  c.offK = 0.5 + cx; c.ghostMul = 0.5 + cx; c.rollMul = 0.6 + 0.8 * cx; c.varMul = 0.4 + 1.2 * cx;
  return c;
}

bool isAnchorIdx(const VoiceDna& vd, int idx) {
  for (int a : vd.anchors) if (a == idx) return true;
  return false;
}
bool anchorAt(const Dna& dna, int voice, double bar, double step) {
  const VoiceDna& vd = dna.voices[(size_t)voice];
  if (!vd.present) return false;
  return isAnchorIdx(vd, (int)(jsmod(bar, dna.cellBars) * dna.stepsPerBar + step));
}

// ---- voice generators ------------------------------------------------------------------------------

std::vector<bool> euclidHits(int k, int n, int rot, int S) {
  std::vector<bool> out((size_t)S, false);
  for (int s = 0; s < S; s++) {
    int i = (s + rot) % n;
    out[(size_t)s] = ((i * k) % n) < k;
  }
  return out;
}
std::vector<bool> intervalHits(const std::vector<int>& list, int S) {
  std::vector<bool> out((size_t)S, false);
  int total = 0;
  for (int x : list) total += x;
  if (total <= 0) return out;
  int pos = 0; size_t li = 0;
  while (pos < S) {
    out[(size_t)pos] = true;
    pos += list[li % list.size()];
    li++;
  }
  return out;
}
std::vector<bool> cycleHits(const Cycle& cyc, int S) {
  if (cyc.intervals) {
    if (cyc.hasList) return intervalHits(cyc.list, S);
    return intervalHits({3, 3, 2}, S);
  }
  return euclidHits(cyc.k ? cyc.k : 3, cyc.n ? cyc.n : 8, cyc.rot ? cyc.rot : 0, S);
}

void setRoll(const Ctx& ctx, Cell& cell, const VoiceDna& vd, double wsum, double u3, double u5) {
  double x = u5 * wsum;
  double st = ctx.st;
  double gap;
  if (x < vd.rollR32) gap = st / 2;
  else if (x < vd.rollR32 + vd.rollR24) gap = floorInt(st * 2 / 3);
  else if (x < vd.rollR32 + vd.rollR24 + vd.rollR48) gap = floorInt(st / 3);
  else gap = floorInt(st / 4);
  cell.roll = u3 < 0.3 ? 3 : u3 < 0.55 ? 4 : u3 < 0.75 ? 5 : u3 < 0.9 ? 6 : 8;
  cell.gap = (int)gap;
}

void fitRolls(const Ctx& ctx, CellRow& cells) {
  int S = ctx.S, st = ctx.st;
  for (int s = 0; s < S; s++) {
    Cell& c = cells[(size_t)s];
    if (!c.present || !c.roll) continue;
    int n = c.roll;
    int limit = ctx.barTicks - 1 - s * st;
    while (n > 0 && (n - 1) * c.gap > limit - 30) n--;
    for (int s2 = s + 1; s2 < S && n > 0; s2++) {
      const Cell& d = cells[(size_t)s2];
      if (d.present && d.anchor && (s2 - s) * st <= (n - 1) * c.gap && ((s2 - s) * st) % c.gap != 0) {
        while (n > 0 && (n - 1) * c.gap >= (s2 - s) * st) n--;
        break;
      }
    }
    if (n < 3) { c.roll = 0; continue; }
    c.roll = n;
    for (int s2 = s + 1; s2 < S && (s2 - s) * st <= (n - 1) * c.gap; s2++) {
      Cell& d = cells[(size_t)s2];
      if (!d.present || !d.anchor) d.present = false;
    }
  }
}

void applyKickRules(const Ctx& ctx, const VoiceDna& vd, CellRow& cells, int base) {
  int S = ctx.S;
  const Dna& dna = *ctx.dna;
  if (dna.kickAvoidSnare && !dna.backbeat.empty()) {
    for (int s = 0; s < S; s++) {
      Cell& c = cells[(size_t)s];
      if (c.present && !c.anchor && std::find(dna.backbeat.begin(), dna.backbeat.end(), base + s) != dna.backbeat.end()) c.present = false;
    }
  }
  double maxOff = dna.kickMaxOffbeats + (ctx.complexity > 0.75 ? 1 : 0);
  std::vector<int> off;
  for (int s = 0; s < S; s++) if (cells[(size_t)s].present && !cells[(size_t)s].anchor && !dna.strong[(size_t)s]) off.push_back(s);
  while ((double)off.size() > maxOff) {
    size_t wi = 0;
    for (size_t i = 1; i < off.size(); i++) {
      double a = vd.probs[(size_t)(base + off[i])], b = vd.probs[(size_t)(base + off[wi])];
      if (a < b || (a == b && off[i] > off[wi])) wi = i;
    }
    cells[(size_t)off[wi]].present = false;
    off.erase(off.begin() + (long)wi);
  }
}

CellRow genVoiceBar(const Ctx& ctx, int voice, int dnaBar, Rng& rng) {
  const VoiceDna& vd = ctx.dna->voices[(size_t)voice];
  int S = ctx.S;
  CellRow cells((size_t)S);
  int base = dnaBar * S;
  std::vector<bool> hits;
  bool haveHits = false;
  double uc = rng.float_();
  if (!vd.cycles.empty()) {
    double n = (double)vd.cycles.size();
    int ci = (int)std::min(n - 1, floorInt(c01(ctx.complexity * 0.7 + uc * 0.5) * n));
    hits = cycleHits(vd.cycles[(size_t)ci], S);
    haveHits = true;
  }
  bool ghostCapable = vd.ghostShare > 0;
  bool rollOn = vd.rollRate > 0;
  double ghostK = c01(vd.ghostShare * ctx.ghostMul);
  double rollK = c01(vd.rollRate * ctx.rollMul);
  double wsum = vd.rollR32 + vd.rollR24 + vd.rollR48 + vd.rollR64;
  for (int s = 0; s < S; s++) {
    int idx = base + s;
    double u1 = rng.float_(), u2 = rng.float_(), u3 = rng.float_(), u4 = rng.float_(), u5 = rng.float_();
    bool anchor = isAnchorIdx(vd, idx);
    if (anchor) {
      Cell& c = cells[(size_t)s];
      c.present = true; c.vel = vd.velMed[(size_t)idx]; c.kind = 'n'; c.anchor = true; c.roll = 0;
      if (rollOn && wsum > 0 && u4 < rollK) setRoll(ctx, c, vd, wsum, u3, u5);
      continue;
    }
    double p = vd.probs[(size_t)idx];
    if (haveHits) p = hits[(size_t)s] ? std::max(vd.cycleProb, p) : p * 0.35;
    double weak = ctx.dna->strong[(size_t)s] ? 1 : ctx.offK;
    double pe = c01(p * ctx.densityK * weak * (vd.hasHold ? vd.holdScale : 1));
    if (!(u1 < pe)) continue;
    Cell& c = cells[(size_t)s];
    c.present = true; c.vel = vd.velMed[(size_t)idx]; c.kind = 'n'; c.anchor = false; c.roll = 0;
    if (ghostCapable && u2 < ghostK) {
      c.kind = 'g';
      c.vel = 15 + floorInt(u3 * 31);
    } else if (rollOn && wsum > 0 && u4 < rollK) {
      setRoll(ctx, c, vd, wsum, u3, u5);
    }
  }
  if (voice == KICK) applyKickRules(ctx, vd, cells, base);
  fitRolls(ctx, cells);
  return cells;
}

CellRow deriveCells(const Ctx& ctx, const CellRow& baseCells, const CellRow& freshCells, Rng& mixRng, double v) {
  int S = ctx.S;
  CellRow out((size_t)S);
  for (int s = 0; s < S; s++) {
    double u = mixRng.float_();
    const Cell& b = baseCells[(size_t)s];
    if (b.present && b.anchor) out[(size_t)s] = b;
    else out[(size_t)s] = u < v ? freshCells[(size_t)s] : b;
  }
  return out;
}

// ---- phrase plan -----------------------------------------------------------------------------------

struct BarSpec { int src; double v; };
BarSpec barSpec(int b, int bars) {
  if (bars == 1) return {0, 0};
  if (bars == 2) return b == 0 ? BarSpec{0, 0} : BarSpec{1, 0.3};
  int p = b % 4;
  bool second = b >= 4;
  if (p == 0) return {0, 0};
  if (p == 1) return {1, 0};
  if (p == 2) return {0, second ? 0.35 : 0.3};
  return {1, second ? 0.85 : 0.6};
}

struct FillStep { int bar; double level; bool mid; };
std::vector<FillStep> fillPlan(int bars, double fillCtl) {
  std::vector<FillStep> plan;
  if (bars == 1) plan.push_back({0, fillCtl * 0.4, true});
  else if (bars == 2) plan.push_back({1, fillCtl, false});
  else if (bars == 4) plan.push_back({3, fillCtl, false});
  else { plan.push_back({3, fillCtl * 0.55, true}); plan.push_back({7, fillCtl, false}); }
  std::vector<FillStep> out;
  for (const FillStep& f : plan) if (f.level >= 0.06) out.push_back(f);
  return out;
}

double barEnergy(const Ctx& ctx, int b) {
  double e = ctx.energy;
  if (ctx.bars >= 8 && b >= 4) e += 0.12;
  return c01(e);
}

// ---- raw events ------------------------------------------------------------------------------------

RawEv rawEv(int voice, int bar, int step, int pos, double vel, char kind, bool anchor, int swingStep, int gi, int maxDur) {
  RawEv r;
  r.voice = voice; r.bar = bar; r.step = step; r.pos = pos; r.vel = vel; r.kind = kind; r.anchor = anchor;
  r.swingStep = swingStep; r.gi = gi; r.maxDur = maxDur; r.final_ = false;
  return r;
}

double rampVel(const VoiceDna& vd, double vel, int k, int n) {
  double f = n > 1 ? (double)k / (double)(n - 1) : 0;
  double m;
  if (vd.rollRamp == 1) m = 0.6 + 0.4 * f;
  else if (vd.rollRamp == 2) m = 1 - 0.4 * f;
  else if (vd.rollRamp == 3) m = (k % 2 == 0) ? 1 : 0.7;
  else m = k == 0 ? 1 : 0.8;
  return vel * m;
}

void emitBar(const Ctx& ctx, int b, const std::array<const CellRow*, kNumVoices>& cellsByVoice, double eb, std::vector<RawEv>& out) {
  int S = ctx.S, st = ctx.st;
  for (int vi = 0; vi < kNumVoices; vi++) {
    const CellRow* cells = cellsByVoice[(size_t)vi];
    if (!cells) continue;
    const VoiceDna& vd = ctx.dna->voices[(size_t)vi];
    if (vd.energyMin > eb) continue;
    int coverUntil = 0;
    for (int s = 0; s < S; s++) {
      const Cell& c = (*cells)[(size_t)s];
      if (!c.present) continue;
      if (s * st < coverUntil) continue;
      if (c.roll == 0) {
        out.push_back(rawEv(vi, b, s, s * st, c.vel, c.kind, c.anchor, s, 0, 0));
      } else {
        int n = c.roll;
        for (int k = 0; k < n; k++) {
          int pos = s * st + k * c.gap;
          if (pos >= ctx.barTicks) break;
          int stp = (int)floorInt((double)pos / st);
          bool onAnchor = pos == stp * st && anchorAt(*ctx.dna, vi, b, stp);
          out.push_back(rawEv(vi, b, stp, pos, rampVel(vd, c.vel, k, n), 'r', onAnchor, s, k, c.gap - 1));
        }
        coverUntil = s * st + (n - 1) * c.gap + 1;
      }
    }
  }
}

// ---- fill + crash layer ----------------------------------------------------------------------------

std::vector<RawEv> removeInZone(const std::vector<RawEv>& evs, int bar, int zonePos, const std::array<bool, kNumVoices>& clear, const std::vector<int>& cuts) {
  std::vector<RawEv> out;
  for (const RawEv& e : evs) {
    bool kill = e.bar == bar && e.pos >= zonePos && !e.final_ && clear[(size_t)e.voice]
                && (!e.anchor || std::find(cuts.begin(), cuts.end(), e.voice) != cuts.end());
    if (!kill) out.push_back(e);
  }
  return out;
}

struct ApplyFillResult { std::vector<RawEv> evs; bool hasInfo = false; FillInfo info; };

ApplyFillResult applyFill(const Ctx& ctx, const std::vector<RawEv>& evsIn, int bar, double level, Rng& rng, bool sizeMid, const std::vector<std::string>& avoid) {
  int S = ctx.S, st = ctx.st;
  const Dna& dna = *ctx.dna;
  double eb = barEnergy(ctx, bar);
  std::array<bool, kNumVoices> has{};
  for (int v = 0; v < kNumVoices; v++) has[(size_t)v] = dna.voices[(size_t)v].present && !ctx.locked[(size_t)v] && dna.voices[(size_t)v].energyMin <= eb;
  double jit = (rng.float_() - 0.5) * 0.1;
  double lv = c01(level + jit * 0.5);
  std::vector<int> bbv, bbs;
  for (int v : {SNARE, CLAP, RIM}) {
    const VoiceDna& vd = dna.voices[(size_t)v];
    if (!vd.present || !has[(size_t)v]) continue;
    bool any = false;
    for (int a : vd.anchors) {
      if ((int)floorInt((double)a / S) != bar % ctx.cellBars) continue;
      any = true;
      if (std::find(bbs.begin(), bbs.end(), a % S) == bbs.end()) bbs.push_back(a % S);
    }
    if (any) bbv.push_back(v);
  }
  std::sort(bbs.begin(), bbs.end());
  std::vector<std::string> tried = avoid;
  FillPlan plan;
  std::vector<RawEv> out = evsIn, mine;
  WeightSet ws;
  bool haveWs = false;
  if (dna.hasFillWeights) {
    for (int i = 0; i < kNumFillTypes; i++) { ws.has[i] = true; ws.w[i] = dna.fillWeights[(size_t)i]; }
    haveWs = true;
  }
  for (int attempt = 0; attempt < 6; attempt++) {
    FillParams p;
    p.S = S; p.barTicks = ctx.barTicks; p.beatSteps = dna.beatSteps; p.beatTicks = dna.beatTicks; p.odd = ctx.odd();
    p.style = dna.hasFillStyle ? dna.fillStyle : dna.style;
    p.weights = haveWs ? &ws : nullptr;
    p.hasVoice = has; p.bbv = bbv; p.bbs = bbs; p.level = lv; p.complexity = ctx.complexity; p.sizeMid = sizeMid;
    p.rng = &rng; p.avoid = tried;
    plan = FillPlan();
    if (!planFill(p, &plan)) { ApplyFillResult r; r.evs = evsIn; return r; }
    out = removeInZone(evsIn, bar, plan.zoneStep * st, plan.clear, plan.cuts);
    mine.clear();
    for (const FillEvent& pe : plan.events) {
      if (!dna.voices[(size_t)pe.voice].present || ctx.locked[(size_t)pe.voice]) continue;
      int pos = pe.pos;
      if (pos < 0) pos = 0;
      if (pos > ctx.barTicks - 1) pos = ctx.barTicks - 1;
      bool dup = false;
      for (const RawEv& e : out) if (e.bar == bar && e.voice == pe.voice && std::abs(e.pos - pos) < 20) { dup = true; break; }
      if (dup) continue;
      for (const RawEv& e : mine) if (e.voice == pe.voice && std::abs(e.pos - pos) < 20) { dup = true; break; }
      if (dup) continue;
      int step = std::min(S - 1, (int)floorInt((double)pos / st));
      mine.push_back(rawEv(pe.voice, bar, step, pos, pe.vel, 'f', false, pos % st == 0 ? step : 0, 0, pe.maxDur));
    }
    if (!mine.empty()) break;
    tried.push_back(plan.type);
  }
  ApplyFillResult r;
  r.evs = out;
  for (const RawEv& e : mine) r.evs.push_back(e);
  r.hasInfo = true;
  r.info.bar = bar; r.info.type = plan.type; r.info.zoneStep = plan.zoneStep; r.info.len = plan.len; r.info.cuts = plan.cuts;
  r.info.crash = plan.crash; r.info.hasTemplate = plan.hasTemplate; r.info.templateId = plan.templateId; r.info.level = lv;
  return r;
}

void addCrash(const Ctx& ctx, std::vector<RawEv>& evs, int bar, Rng& rng) {
  if (!ctx.dna->voices[CRASH].present || ctx.locked[CRASH]) return;
  evs.push_back(rawEv(CRASH, bar, 0, 0, 100 + floorInt(rng.float_() * 15), 'f', true, 0, 0, 0));
}

// ---- hand limit, run trimming, step conflicts ------------------------------------------------------

template <class E, class Prot, class Fin>
std::vector<E> limitHands(const std::vector<E>& list, int S, Prot isProtected, bool force, Fin isFinal) {
  std::vector<std::vector<size_t>> groups;
  std::unordered_map<long, size_t> index;
  for (size_t i = 0; i < list.size(); i++) {
    long key = (long)list[i].bar * S + list[i].step;
    auto it = index.find(key);
    if (it == index.end()) { index[key] = groups.size(); groups.push_back({}); it = index.find(key); }
    groups[it->second].push_back(i);
  }
  std::vector<char> drop(list.size(), 0);
  bool anyDrop = false;
  for (const auto& g : groups) {
    std::vector<int> hv;
    for (size_t i : g) { int v = list[i].voice; if (isHand(v) && std::find(hv.begin(), hv.end(), v) == hv.end()) hv.push_back(v); }
    if (hv.size() <= 2) continue;
    int count = (int)hv.size();
    for (int v : GIVE_WAY) {
      if (count <= 2) break;
      if (std::find(hv.begin(), hv.end(), v) == hv.end()) continue;
      bool any = false;
      for (size_t i : g) if (list[i].voice == v && isProtected(list[i])) any = true;
      if (any) continue;
      for (size_t i : g) if (list[i].voice == v) { drop[i] = 1; anyDrop = true; }
      count--;
    }
    if (force) {
      for (int v : GIVE_WAY) {
        if (count <= 2) break;
        if (v == CRASH || std::find(hv.begin(), hv.end(), v) == hv.end()) continue;
        bool lockedAny = false;
        for (size_t i : g) if (list[i].voice == v && isFinal(list[i])) lockedAny = true;
        if (lockedAny) continue;
        bool had = false;
        for (size_t i : g) if (list[i].voice == v && !drop[i]) { drop[i] = 1; anyDrop = true; had = true; }
        if (had) count--;
      }
    }
  }
  if (!anyDrop) return list;
  std::vector<E> out;
  for (size_t i = 0; i < list.size(); i++) if (!drop[i]) out.push_back(list[i]);
  return out;
}

std::vector<RawEv> trimBrokenRuns(std::vector<RawEv> evs) {
  typedef std::tuple<int, int, int, int> K4;
  typedef std::tuple<int, int, int> K3;
  std::map<K4, bool> have;
  for (const RawEv& e : evs) if (e.kind == 'r' && !e.final_) have[K4(e.voice, e.bar, e.swingStep, e.gi)] = true;
  std::map<K3, int> prefix;
  auto lenOf = [&](const RawEv& e) {
    K3 k(e.voice, e.bar, e.swingStep);
    auto it = prefix.find(k);
    if (it == prefix.end()) {
      int n = 0;
      while (have.count(K4(e.voice, e.bar, e.swingStep, n))) n++;
      it = prefix.insert({k, n}).first;
    }
    return it->second;
  };
  std::vector<RawEv> out;
  for (RawEv e : evs) {
    if (e.kind == 'r' && !e.final_) {
      int L = lenOf(e);
      if (L < 3 || e.gi >= L) {
        if (!e.anchor) continue;
        e.kind = 'n';
      }
    }
    out.push_back(e);
  }
  return out;
}

std::vector<RawEv> stepConflicts(const std::vector<RawEv>& evs) {
  std::unordered_map<long, bool> open;
  for (const RawEv& e : evs) if (e.voice == HAT_OPEN) open[(long)e.bar * 1000 + e.step] = true;
  std::vector<RawEv> out;
  for (const RawEv& e : evs) {
    bool drop = e.voice == HAT_CLOSED && !e.anchor && !e.final_ && e.kind != 'r' && open.count((long)e.bar * 1000 + e.step);
    if (!drop) out.push_back(e);
  }
  return out;
}

// ---- candidate -------------------------------------------------------------------------------------

struct Candidate { std::vector<RawEv> evs; std::vector<int> fillBars, crashBars; std::vector<FillInfo> fillInfo; };

Candidate buildCandidate(const Ctx& ctx, uint32_t cseed, const std::vector<RawEv>& lockedEvents) {
  int bars = ctx.bars;
  const Dna& dna = *ctx.dna;
  std::vector<int> gen;
  for (int v = 0; v < kNumVoices; v++) if (dna.voices[(size_t)v].present && !isFillOnly(v) && !ctx.locked[(size_t)v]) gen.push_back(v);
  int nb = std::min(2, ctx.cellBars);
  std::vector<std::array<CellRow, kNumVoices>> base((size_t)nb);
  for (int k = 0; k < nb; k++) {
    for (int v : gen) { Rng r(subSeed(cseed, v, 1, k)); base[(size_t)k][(size_t)v] = genVoiceBar(ctx, v, k, r); }
  }
  std::vector<RawEv> evs;
  for (int b = 0; b < bars; b++) {
    BarSpec sp = barSpec(b, bars);
    int srcIdx = sp.src % nb;
    std::array<CellRow, kNumVoices> derived;
    std::array<const CellRow*, kNumVoices> cells{};
    for (int v : gen) {
      const CellRow& bc = base[(size_t)srcIdx][(size_t)v];
      if (sp.v == 0) { cells[(size_t)v] = &bc; continue; }
      Rng rf(subSeed(cseed, v, 100, b));
      CellRow fresh = genVoiceBar(ctx, v, srcIdx % ctx.cellBars, rf);
      Rng rm(subSeed(cseed, v, 200, b));
      derived[(size_t)v] = deriveCells(ctx, bc, fresh, rm, sp.v * ctx.varMul);
      cells[(size_t)v] = &derived[(size_t)v];
    }
    emitBar(ctx, b, cells, barEnergy(ctx, b), evs);
  }
  for (const RawEv& e : lockedEvents) evs.push_back(e);

  std::vector<FillStep> fills = fillPlan(bars, ctx.fill);
  Candidate cand;
  std::string prevType;
  bool havePrev = false;
  for (const FillStep& f : fills) {
    Rng rng(subSeed(cseed, 300, f.bar));
    std::vector<std::string> avoid;
    if (havePrev) avoid.push_back(prevType); else avoid = ctx.avoidFills;
    ApplyFillResult res = applyFill(ctx, evs, f.bar, f.level, rng, f.mid, avoid);
    evs = res.evs;
    cand.fillBars.push_back(f.bar);
    if (res.hasInfo) { cand.fillInfo.push_back(res.info); prevType = res.info.type; havePrev = true; }
    if (f.level >= 0.3 && res.hasInfo && res.info.crash) {
      int cb = (f.bar + 1) % bars;
      Rng cr(subSeed(cseed, 301, f.bar));
      addCrash(ctx, evs, cb, cr);
      cand.crashBars.push_back(cb);
    }
  }
  evs = stepConflicts(evs);
  if (dna.live) evs = limitHands(evs, ctx.S, [](const RawEv& e) { return e.anchor || e.final_; }, true, [](const RawEv& e) { return e.final_; });
  evs = trimBrokenRuns(evs);
  cand.evs = evs;
  return cand;
}

// ---- metrics + judge -------------------------------------------------------------------------------

template <class E>
double syncImpl(const std::vector<E>& events, int S, const std::vector<double>* pulse) {
  double sum = 0, n = 0;
  for (const E& e : events) {
    if (e.kind == 'f' || e.kind == 'r') continue;
    if (e.voice == CRASH || e.voice == TOM_LOW || e.voice == TOM_MID || e.voice == TOM_HIGH) continue;
    sum += weakness(e.step, S, pulse);
    n++;
  }
  return n ? sum / n : 0;
}

double expectedCount(const Ctx& ctx, int voice, int dnaBar) {
  const VoiceDna& vd = ctx.dna->voices[(size_t)voice];
  int S = ctx.S;
  double sum = 0;
  std::vector<double> cycAvg;
  bool haveCyc = false;
  if (!vd.cycles.empty()) {
    cycAvg.assign((size_t)S, 0.0);
    haveCyc = true;
    for (const Cycle& c : vd.cycles) {
      std::vector<bool> h = cycleHits(c, S);
      for (int s = 0; s < S; s++) cycAvg[(size_t)s] += h[(size_t)s] ? 1 : 0;
    }
    for (int s = 0; s < S; s++) cycAvg[(size_t)s] /= (double)vd.cycles.size();
  }
  for (int s = 0; s < S; s++) {
    int idx = dnaBar * S + s;
    if (isAnchorIdx(vd, idx)) { sum += 1; continue; }
    double p = vd.probs[(size_t)idx];
    if (haveCyc) p = cycAvg[(size_t)s] * std::max(vd.cycleProb, p) + (1 - cycAvg[(size_t)s]) * p * 0.35;
    double weak = ctx.dna->strong[(size_t)s] ? 1 : ctx.offK;
    sum += c01(p * ctx.densityK * weak);
  }
  return sum;
}

double expectedSync(const Ctx& ctx) {
  double num = 0, den = 0;
  int S = ctx.S;
  const std::vector<double>* pulse = ctx.odd() ? &ctx.dna->pulse : nullptr;
  for (int v = 0; v < kNumVoices; v++) {
    const VoiceDna& vd = ctx.dna->voices[(size_t)v];
    if (!vd.present || isFillOnly(v) || vd.energyMin > ctx.energy) continue;
    for (int i = 0; i < S * ctx.cellBars; i++) {
      int s = i % S;
      double p = isAnchorIdx(vd, i) ? 1 : c01(vd.probs[(size_t)i] * ctx.densityK * (ctx.dna->strong[(size_t)s] ? 1 : ctx.offK));
      num += p * weakness(s, S, pulse);
      den += p;
    }
  }
  return den != 0 ? num / den : 0;
}

std::vector<int> barSig(const std::vector<RawEv>& evs, int bar) {
  std::vector<int> sig;
  for (const RawEv& e : evs) if (e.bar == bar && e.kind != 'f') sig.push_back(e.voice * 1000 + e.step);
  std::sort(sig.begin(), sig.end());
  std::vector<int> out;
  for (int x : sig) if (out.empty() || out.back() != x) out.push_back(x);
  return out;
}
double jaccard(const std::vector<int>& a, const std::vector<int>& b) {
  size_t i = 0, j = 0;
  int inter = 0;
  while (i < a.size() && j < b.size()) {
    if (a[i] == b[j]) { inter++; i++; j++; } else if (a[i] < b[j]) i++; else j++;
  }
  double uni = (double)(a.size() + b.size()) - inter;
  return uni != 0 ? inter / uni : 1;
}

Scores score(const Ctx& ctx, const std::vector<RawEv>& evs, const std::vector<int>& fillBars) {
  int bars = ctx.bars;
  const Dna& dna = *ctx.dna;
  double dsum = 0, dn = 0;
  for (int v = 0; v < kNumVoices; v++) {
    const VoiceDna& vd = dna.voices[(size_t)v];
    if (!vd.present || isFillOnly(v) || ctx.locked[(size_t)v] || vd.energyMin > ctx.energy) continue;
    double exp = 0;
    for (int k = 0; k < ctx.cellBars; k++) exp += expectedCount(ctx, v, k);
    exp /= ctx.cellBars;
    double cnt = 0;
    for (const RawEv& e : evs) if (e.voice == v && e.kind != 'f' && !(e.kind == 'r' && e.gi > 0)) cnt++;
    cnt /= bars;
    double w = exp + 1;
    dsum += w * (1 - std::min(1.0, std::fabs(cnt - exp) / (0.5 * exp + 1)));
    dn += w;
  }
  double density = dn != 0 ? dsum / dn : 1;

  double sc = syncImpl(evs, ctx.S, ctx.odd() ? &dna.pulse : nullptr);
  double sync = 1 - std::min(1.0, std::fabs(sc - expectedSync(ctx)) * 2.5);

  double bbSlots = 0, bbHit = 0, bbVel = 0, other = 0, otherLoud = 0;
  for (int bv : {SNARE, CLAP, RIM}) {
    const VoiceDna& vd = dna.voices[(size_t)bv];
    if (!vd.present) continue;
    for (int b = 0; b < bars; b++) {
      for (int a : vd.anchors) {
        if ((int)floorInt((double)a / ctx.S) != b % ctx.cellBars) continue;
        bbSlots++;
        for (const RawEv& e : evs) if (e.voice == bv && e.bar == b && e.step == a % ctx.S) { bbHit++; bbVel += e.vel; break; }
      }
    }
  }
  double bbMean = bbHit != 0 ? bbVel / bbHit : 100;
  for (const RawEv& e : evs) {
    if (e.voice == SNARE && !e.anchor && e.kind != 'f') { other++; if (e.vel > bbMean * 0.85) otherLoud++; }
  }
  double backbeat = bbSlots != 0 ? 0.6 * (bbHit / bbSlots) + 0.4 * (1 - (other != 0 ? otherLoud / other : 0)) : 1;

  double repetition = 1;
  if (bars >= 2) {
    double sim = 0, n = 0;
    for (int b = 0; b < bars; b++) {
      if (std::find(fillBars.begin(), fillBars.end(), b) != fillBars.end()) continue;
      int ref = bars == 2 ? 0 : b - 2;
      if (ref < 0 || b == ref) continue;
      sim += jaccard(barSig(evs, b), barSig(evs, ref));
      n++;
    }
    if (n != 0) {
      sim /= n;
      double target = lerp(0.85, 0.5, ctx.complexity);
      repetition = 1 - std::min(1.0, std::fabs(sim - target) * 2);
    }
  }
  double wRep = bars >= 2 ? 0.2 : 0;
  Scores r;
  r.total = (0.35 * density + 0.25 * sync + 0.2 * backbeat + wRep * repetition) / (0.8 + wRep);
  r.density = density; r.syncopation = sync; r.backbeat = backbeat; r.repetition = repetition;
  return r;
}

// ---- feel + finalisation ---------------------------------------------------------------------------

double swingPercent(const Ctx& ctx, double d) {
  double s = ctx.swing;
  return s < 0.5 ? lerp(50, d, s * 2) : lerp(d, 75, (s - 0.5) * 2);
}

std::vector<Event> finalizeEvents(const Ctx& ctx, const std::vector<RawEv>& evs, Rng& rng) {
  std::vector<RawEv> list = evs;
  std::stable_sort(list.begin(), list.end(), [](const RawEv& a, const RawEv& b) {
    if (a.bar != b.bar) return a.bar < b.bar;
    if (a.pos != b.pos) return a.pos < b.pos;
    if (a.voice != b.voice) return a.voice < b.voice;
    return a.gi < b.gi;
  });
  const Dna& dna = *ctx.dna;
  int S = ctx.S, st = ctx.st, bt = ctx.barTicks;
  double h = ctx.humanize;
  double swingOff = floorInt((swingPercent(ctx, dna.swing) * 2 * st) / 100) - st;
  double beatTicks = dna.beatTicks;
  double swing8Off = floorInt((swingPercent(ctx, dna.swing8) * beatTicks) / 100) - floorInt(beatTicks / 2);
  double msToTick = ctx.bpm * kPPQ / 60000;
  double wf = ctx.wf;
  std::vector<Event> out;
  for (const RawEv& e : list) {
    double u1 = rng.float_(), u2 = rng.float_(), u3 = rng.float_();
    if (e.final_) { out.push_back(e.ev); continue; }
    const VoiceDna& vd = dna.voices[(size_t)e.voice];
    double off = 0;
    if (e.swingStep % 2 == 1 && S % 2 == 0) off += floorInt(swingOff * vd.swingScale);
    if (dna.offbeat8[(size_t)e.swingStep]) off += floorInt(swing8Off * vd.swingScale);
    if (wf != 1) off = floorInt(off * wf);
    double tri = (u1 + u2) * 0.5;
    double ms = vd.timMed + h * ((vd.timP10 + (vd.timP90 - vd.timP10) * tri) - vd.timMed);
    off += floorInt(ms * msToTick + 0.5);
    double vel;
    double spread = vd.velSpread[(size_t)((e.bar % ctx.cellBars) * S + std::min(e.step, S - 1))];
    if (e.kind == 'g') vel = e.vel + (u3 * 2 - 1) * 4 * h;
    else vel = e.vel * (0.85 + 0.3 * barEnergy(ctx, e.bar)) + (u3 * 2 - 1) * spread * h;
    vel = std::max(1.0, std::min(127.0, roundInt(vel)));
    int bar = e.bar, step = e.step, pos = e.pos, maxDur = e.maxDur;
    if (wf != 1) {
      int gap = e.gi > 0 ? e.maxDur + 1 : 0;
      double a0 = (double)e.bar * bt + e.pos - e.gi * gap;
      double w = wf > 1 ? a0 * 2 + e.gi * gap * 2 : floorInt(a0 / 2);
      if (wf < 1 && e.voice == CRASH && e.pos == 0 && e.bar % 2 == 1) w = (double)(((e.bar / 2) + 1) % (ctx.bars / 2)) * bt;
      bar = (int)floorInt(w / bt);
      pos = (int)(w - bar * bt);
      if (wf < 1) pos = std::min(bt - 1, pos + e.gi * gap);
      step = std::min(S - 1, (int)floorInt((double)pos / st));
      if (e.maxDur > 0 && wf > 1) maxDur = (e.maxDur + 1) * 2 - 1;
    }
    double tickD = (double)bar * bt + pos + off;
    double lo = (double)bar * bt, hi = (double)(bar + 1) * bt - 1;
    if (tickD < lo) tickD = lo;
    if (tickD > hi) tickD = hi;
    int tick = (int)tickD;
    int dur = DUR[e.voice];
    if (wf != 1) dur = (int)std::max(1.0, floorInt(dur * wf));
    if (maxDur > 0 && dur > maxDur) dur = maxDur;
    if (tick + dur > (bar + 1) * bt) dur = (bar + 1) * bt - tick;
    if (dur < 1) dur = 1;
    Event o;
    o.voice = e.voice; o.bar = bar; o.step = step; o.tick = tick; o.velocity = (int)vel; o.durationTicks = dur; o.kind = e.kind; o.locked = false;
    out.push_back(o);
  }
  return out;
}

std::vector<Event> pruneAndChoke(std::vector<Event> events) {
  std::stable_sort(events.begin(), events.end(), [](const Event& a, const Event& b) {
    if (a.tick != b.tick) return a.tick < b.tick;
    if (a.voice != b.voice) return a.voice < b.voice;
    return a.velocity > b.velocity;
  });
  std::vector<Event> ev;
  for (const Event& e : events) {
    if (!ev.empty() && ev.back().voice == e.voice && ev.back().tick == e.tick) continue;
    ev.push_back(e);
  }
  bool anyOpen = false;
  for (const Event& e : ev) if (e.voice == HAT_OPEN) { anyOpen = true; break; }
  if (anyOpen) {
    std::vector<Event> lockedOpen;
    for (const Event& e : ev) if (e.voice == HAT_OPEN && e.locked) lockedOpen.push_back(e);
    std::vector<Event> kept;
    for (const Event& c : ev) {
      if (c.voice != HAT_CLOSED || c.locked) { kept.push_back(c); continue; }
      bool gone = false;
      for (const Event& o : lockedOpen) if (c.tick > o.tick && c.tick < o.tick + o.durationTicks) { gone = true; break; }
      if (!gone) kept.push_back(c);
    }
    ev = kept;
    std::vector<int> closedTicks;
    for (const Event& e : ev) if (e.voice == HAT_CLOSED) closedTicks.push_back(e.tick);
    for (Event& o : ev) {
      if (o.voice != HAT_OPEN || o.locked) continue;
      for (int ct : closedTicks) {
        if (ct > o.tick) {
          if (ct - o.tick < o.durationTicks) o.durationTicks = ct - o.tick;
          break;
        }
      }
    }
  }
  return ev;
}

void sortFinal(std::vector<Event>& ev) {
  std::stable_sort(ev.begin(), ev.end(), [](const Event& a, const Event& b) {
    if (a.tick != b.tick) return a.tick < b.tick;
    if (a.voice != b.voice) return a.voice < b.voice;
    return a.step < b.step;
  });
}

// ---- locks / mutate --------------------------------------------------------------------------------

struct LockedSet { std::vector<RawEv> raws; std::array<bool, kNumVoices> map{}; };

RawEv lockedRaw(const Event& e, int bar, int tick) {
  RawEv r;
  r.ev.voice = e.voice; r.ev.bar = bar; r.ev.step = e.step; r.ev.tick = tick; r.ev.velocity = e.velocity;
  r.ev.durationTicks = e.durationTicks; r.ev.kind = e.kind ? e.kind : 'n'; r.ev.locked = true;
  r.voice = e.voice; r.bar = bar; r.step = e.step; r.pos = tick; r.vel = e.velocity; r.kind = r.ev.kind; r.anchor = true;
  r.swingStep = e.step; r.gi = 0; r.maxDur = 0; r.final_ = true;
  return r;
}

LockedSet lockedRawEvents(const Dna& dna, int bars, int barTicks, const std::array<const Pattern*, kNumVoices>& locks) {
  LockedSet out;
  for (int v = 0; v < kNumVoices; v++) {
    const Pattern* p = locks[(size_t)v];
    if (!p) continue;
    if (!dna.voices[(size_t)v].present) continue;
    out.map[(size_t)v] = true;
    int pb = p->bars ? p->bars : bars;
    for (const Event& e : p->events) {
      if (e.voice != v) continue;
      if (pb == bars) {
        out.raws.push_back(lockedRaw(e, e.bar, e.tick));
      } else {
        for (int b = 0; b < bars; b++) {
          if (e.bar != b % pb) continue;
          int dt = (b - e.bar) * barTicks;
          out.raws.push_back(lockedRaw(e, b, e.tick + dt));
        }
      }
    }
  }
  return out;
}

std::string posKey(const Event& e) { return std::to_string(e.voice) + "|" + std::to_string(e.bar) + "|" + std::to_string(e.step); }

std::vector<Event> mutateMerge(const Ctx& ctx, const std::vector<Event>& orig, const std::vector<Event>& fresh, double amount, Rng& rng) {
  int S = ctx.S;
  const Dna& dna = *ctx.dna;
  auto isAnch = [&](const Event& e) {
    if (e.kind == 'g' || e.kind == 'f') return false;
    if (!ctx.hasFitBack) return anchorAt(dna, e.voice, e.bar, e.step);
    double lin = (double)e.bar * S + e.step;
    if (ctx.fbFactor > 1) return jsmod(lin, 2) == 0 && anchorAt(dna, e.voice, floorInt(lin / 2 / S), jsmod(lin / 2, S));
    return anchorAt(dna, e.voice, floorInt(lin * 2 / S), jsmod(lin * 2, S))
           || anchorAt(dna, e.voice, floorInt((lin * 2 + 1) / S), jsmod(lin * 2 + 1, S));
  };
  std::vector<size_t> candidates;
  for (size_t i = 0; i < orig.size(); i++) {
    const Event& e = orig[i];
    if (isAnch(e)) continue;
    candidates.push_back(i);
  }
  for (size_t i = candidates.size(); i-- > 1;) {
    size_t j = (size_t)rng.int_((int)i + 1);
    std::swap(candidates[i], candidates[j]);
  }
  size_t m = (size_t)std::min((double)candidates.size(), roundInt(amount * (double)orig.size()));
  std::vector<char> removed(orig.size(), 0);
  for (size_t i = 0; i < m; i++) removed[candidates[i]] = 1;
  std::vector<Event> kept, removedEv;
  for (size_t i = 0; i < orig.size(); i++) (removed[i] ? removedEv : kept).push_back(orig[i]);
  std::unordered_map<std::string, bool> occupied;
  for (const Event& e : kept) occupied[posKey(e)] = true;
  for (const Event& e : removedEv) occupied[posKey(e)] = true;
  std::vector<Event> pool;
  for (const Event& e : fresh) if (!occupied.count(posKey(e))) pool.push_back(e);
  for (size_t i = pool.size(); i-- > 1;) {
    size_t j = (size_t)rng.int_((int)i + 1);
    std::swap(pool[i], pool[j]);
  }
  std::vector<Event> added;
  std::vector<char> used(pool.size(), 0);
  auto take = [&](auto pred, Event* outE) {
    for (size_t i = 0; i < pool.size(); i++) {
      if (used[i] || !pred(pool[i])) continue;
      used[i] = 1;
      *outE = pool[i];
      return true;
    }
    return false;
  };
  size_t leftover = 0;
  for (const Event& r : removedEv) {
    Event n;
    bool rf = r.kind == 'f';
    if (take([&](const Event& e) { return e.voice == r.voice && (e.kind == 'f') == rf; }, &n)) added.push_back(n); else leftover++;
  }
  for (size_t i = 0; i < leftover; i++) {
    Event n;
    if (take([](const Event&) { return true; }, &n)) added.push_back(n);
  }
  std::vector<Event> res = kept;
  for (const Event& e : added) { res.push_back(e); res.back().locked = true; /* marker: added */ }
  if (dna.live) {
    // protected = not added; use the marker, then clear it
    res = limitHands(res, S, [](const Event& e) { return !e.locked; }, false, [](const Event&) { return false; });
    for (Event& e : res) e.locked = false;
  } else {
    for (Event& e : res) e.locked = false;
  }
  return res;
}

}  // namespace

// ---------------------------------------------------------------------------------------------
// public: metrics
// ---------------------------------------------------------------------------------------------
double weakness(int s, int S, const std::vector<double>* pulse) {
  if (pulse) return (*pulse)[(size_t)s % pulse->size()];
  double beat = S / 4.0;
  double m = jsmod(s, beat);
  if (m == 0) return 0;
  if (m * 2 == beat) return 0.5;
  return 1;
}

double syncopationIndex(const std::vector<Event>& events, int S, const std::vector<double>* pulse) { return syncImpl(events, S, pulse); }

int countRollRuns(const Pattern& p) {
  std::vector<int> hits;
  for (const Event& e : p.events) if (e.voice == HAT_CLOSED || e.voice == HAT_OPEN) hits.push_back(e.tick);
  std::sort(hits.begin(), hits.end());
  double beat = p.ppq ? p.ppq : 960;
  int runs = 0;
  auto kindOf = [&](double g) { return g <= 0.145 * beat ? 1 : std::fabs(g - beat / 6) <= 0.02 * beat ? 2 : 0; };
  int i = 0;
  int n = (int)hits.size();
  while (i < n - 1) {
    int k = kindOf(hits[(size_t)i + 1] - hits[(size_t)i]);
    if (k == 0) { i++; continue; }
    int j = i + 1;
    while (j + 1 < n && kindOf(hits[(size_t)j + 1] - hits[(size_t)j]) == k) j++;
    if (j - i + 1 >= 3) runs++;
    i = j;
  }
  return runs;
}

TempoFit tempoFit(double bpm, double lo, double hi) {
  TempoFit f;
  if (!(bpm > 0) || !(lo > 0) || !(hi > 0) || (bpm >= lo && bpm <= hi)) return f;
  auto dist = [&](double x) { return x < lo ? lo / x : x > hi ? x / hi : 1.0; };
  double d1 = dist(bpm), d2 = dist(bpm * 2), dh = dist(bpm / 2);
  if (d2 < d1 && d2 <= dh) { f.factor = 2; f.label = "DOUBLE"; return f; }
  if (dh < d1 && dh < d2) { f.factor = 0.5; f.label = "HALF"; return f; }
  return f;
}

// ---------------------------------------------------------------------------------------------
// public: generate
// ---------------------------------------------------------------------------------------------
namespace {

struct FitMeta { std::vector<FillInfo> fills; std::vector<int> fillBars, crashBars; };

FitMeta mapFitMeta(const Ctx& ctx, double factor, const std::vector<FillInfo>& fills, const std::vector<int>& crashBars) {
  int bt = ctx.barTicks, st = ctx.st, S = ctx.S;
  auto w = [&](int bar, double posTicks) { return factor > 1 ? ((double)bar * bt + posTicks) * 2 : floorInt(((double)bar * bt + posTicks) / 2); };
  FitMeta m;
  for (const FillInfo& f : fills) {
    double a = w(f.bar, (double)f.zoneStep * st);
    int ob = (int)floorInt(a / bt);
    int zs = std::min(S - 1, (int)floorInt((a - (double)ob * bt) / st));
    int endBar = factor > 1 ? f.bar * 2 + 1 : ob;
    FillInfo o = f;
    o.bar = ob; o.zoneStep = zs;
    o.len = factor > 1 ? (int)std::min((double)f.len * 2, (double)S * 2) : (int)std::max(1.0, std::ceil(f.len / 2.0));
    o.fitted = true; o.styleBar = f.bar; o.styleZoneStep = f.zoneStep;
    m.fills.push_back(o);
    for (int b = ob; b <= endBar; b++) if (std::find(m.fillBars.begin(), m.fillBars.end(), b) == m.fillBars.end()) m.fillBars.push_back(b);
  }
  for (int b : crashBars) {
    int ob = factor < 1 && b % 2 == 1 ? ((b / 2) + 1) % (ctx.bars / 2) : (int)floorInt(w(b, 0) / bt);
    if (std::find(m.crashBars.begin(), m.crashBars.end(), ob) == m.crashBars.end()) m.crashBars.push_back(ob);
  }
  return m;
}

std::vector<int> sortedCopy(std::vector<int> v) { std::sort(v.begin(), v.end()); return v; }

}  // namespace

Pattern generate(const Dna& dnaIn, const GenerateOptions& opts) {
  Pattern fail;
  fail.valid = false;
  Dna dna = normalizeDna(dnaIn);
  if (!dna.valid) return fail;
  const Pattern* mf = opts.mutateFrom;
  int bars = mf ? mf->bars : opts.bars;
  if (bars != 1 && bars != 2 && bars != 4 && bars != 8) return fail;
  uint32_t seed = opts.seed;
  double hostBpm = opts.hostBpm > 0 ? opts.hostBpm : 0;
  double bpm = hostBpm != 0 ? hostBpm : opts.bpm != 0 ? opts.bpm : dna.tempoDef;
  bool hasFit = hostBpm != 0;
  TempoFit fit;
  if (hasFit) fit = tempoFit(hostBpm, dna.tempoMin, dna.tempoMax);
  bool fitted = hasFit && fit.factor != 1;
  int outBars = bars;
  int styleBars = bars, tile = 1;
  if (fitted && fit.factor == 2) { styleBars = std::max(1, bars / 2); bars = styleBars * 2; }
  else if (fitted) { styleBars = bars * 2; if (styleBars > 8) { styleBars = 8; tile = 2; } }
  auto ctl = [](double v, double d) { return std::isnan(v) ? d : v; };
  Ctx ctx = makeCtx(dna, styleBars, ctl(opts.density, 0.5), ctl(opts.complexity, 0.5), ctl(opts.swing, 0.5), ctl(opts.humanize, 0.5),
                    ctl(opts.fill, 0.5), ctl(opts.energy, 0.75), bpm, fitted ? fit.factor : 1);
  ctx.avoidFills = opts.avoidFills;
  LockedSet lk = fitted ? lockedRawEvents(dna, bars, dna.barTicks, opts.locks) : lockedRawEvents(dna, ctx.bars, ctx.barTicks, opts.locks);
  ctx.locked = lk.map;
  int N = opts.hasCandidates ? std::max(1, opts.candidates) : 24;

  Candidate best;
  Scores bestScore;
  int bestIdx = 0;
  bool haveBest = false;
  std::vector<RawEv> noLocked;
  for (int c = 0; c < N; c++) {
    Candidate cand = buildCandidate(ctx, subSeed(seed, 7, c), fitted ? noLocked : lk.raws);
    Scores sc = score(ctx, cand.evs, cand.fillBars);
    if (!haveBest || sc.total > bestScore.total) { best = cand; bestScore = sc; bestIdx = c; haveBest = true; }
  }
  Rng frng(subSeed(seed, 9));
  std::vector<Event> events = finalizeEvents(ctx, best.evs, frng);
  std::vector<FillInfo> fillsOut = best.fillInfo;
  std::vector<int> fillBarsOut = best.fillBars, crashBarsOut = best.crashBars;
  if (fitted) {
    FitMeta m = mapFitMeta(ctx, fit.factor, best.fillInfo, best.crashBars);
    fillsOut = m.fills; fillBarsOut = m.fillBars; crashBarsOut = m.crashBars;
    std::unordered_map<std::string, bool> mainAt;
    for (const Event& e : events) if (e.kind != 'r') mainAt[std::to_string(e.voice) + "|" + std::to_string(e.tick)] = true;
    std::vector<Event> kept;
    for (const Event& e : events) if (e.kind != 'r' || !mainAt.count(std::to_string(e.voice) + "|" + std::to_string(e.tick))) kept.push_back(e);
    events = kept;
    if (tile > 1) {
      size_t n = events.size();
      int half = bars / tile;
      int shift = half * ctx.barTicks;
      for (size_t i = 0; i < n; i++) {
        Event e = events[i];
        e.bar += half; e.tick += shift;
        events.push_back(e);
      }
      size_t nf = fillsOut.size();
      for (size_t i = 0; i < nf; i++) { FillInfo f = fillsOut[i]; f.bar += half; fillsOut.push_back(f); }
      size_t nb = fillBarsOut.size();
      for (size_t i = 0; i < nb; i++) fillBarsOut.push_back(fillBarsOut[i] + half);
      size_t nc = crashBarsOut.size();
      for (size_t i = 0; i < nc; i++) crashBarsOut.push_back(crashBarsOut[i] + half);
    }
  }

  if (mf) {
    std::vector<Event> origNoLocked;
    for (const Event& e : mf->events) {
      Event o = e;
      if (!o.kind) o.kind = 'n';
      o.locked = lk.map[(size_t)e.voice];
      if (!o.locked) origNoLocked.push_back(o);
    }
    std::vector<Event> lockedKept, fresh;
    if (fitted) { for (const RawEv& r : lk.raws) lockedKept.push_back(r.ev); }
    else { for (const Event& e : events) if (lk.map[(size_t)e.voice]) lockedKept.push_back(e); }
    for (const Event& e : events) if (!lk.map[(size_t)e.voice]) fresh.push_back(e);
    ctx.hasFitBack = fitted;
    ctx.fbFactor = fitted ? fit.factor : 1;
    double ma = c01(std::isnan(opts.mutateAmount) ? 0.2 : opts.mutateAmount);
    Rng mrng(subSeed(seed, 11));
    std::vector<Event> merged = mutateMerge(ctx, origNoLocked, fresh, ma, mrng);
    events = merged;
    for (const Event& e : lockedKept) events.push_back(e);
  } else if (fitted) {
    for (const RawEv& r : lk.raws) events.push_back(r.ev);
  }
  events = pruneAndChoke(events);
  sortFinal(events);
  for (Event& e : events) e.locked = false;

  Pattern p;
  p.valid = true;
  Meta& m = p.meta;
  m.seed = seed; m.style = dna.style; m.bpm = bpm; m.scores = bestScore; m.candidates = N; m.chosen = bestIdx;
  m.fills = fillsOut;
  for (const FillInfo& f : best.fillInfo) m.fillTypes.push_back(f.type);
  m.fillBars = sortedCopy(fillBarsOut); m.crashBars = sortedCopy(crashBarsOut);
  m.controls[0] = ctx.density; m.controls[1] = ctx.complexity; m.controls[2] = ctx.swing; m.controls[3] = ctx.humanize;
  m.controls[4] = ctx.fill; m.controls[5] = ctx.energy;
  m.mutated = mf != nullptr;
  m.feel = dna.feelSource; m.variation = dna.variation;
  if (hasFit) { m.hasTempoFit = true; m.tempoFactor = fit.factor; m.tempoLabel = fit.label; }
  p.bars = fitted ? bars : outBars;
  p.stepsPerBar = ctx.S; p.barTicks = ctx.barTicks; p.ppq = kPPQ;
  p.meter = dna.meter;
  p.events = events;
  return p;
}

// ---------------------------------------------------------------------------------------------
// public: evolve (D37)
// ---------------------------------------------------------------------------------------------
Pattern evolve(const Pattern& prev, const EvolveOptions& o) {
  double amount = c01(std::isnan(o.amount) ? 0.3 : o.amount);
  Pattern out = prev;
  if (amount <= 0) return out;
  uint32_t seed = o.seed;
  int barNo = o.bar;
  int S = prev.stepsPerBar, BT = prev.barTicks;
  double st = (double)BT / S;
  const std::array<bool, kNumVoices>& locked = o.locks;

  std::vector<Event>& evs = out.events;
  double n0 = (double)evs.size();
  bool havePrevEvolve = prev.meta.hasEvolve;
  double baseCount = havePrevEvolve && prev.meta.evolveBaseCount > 0 ? prev.meta.evolveBaseCount : n0;
  const std::vector<FillInfo>& fills = prev.meta.fills;
  auto zoneOf = [&](int bar) { for (const FillInfo& f : fills) if (f.bar == bar) return f.zoneStep; return -1; };

  const std::vector<int>& groups = prev.meter.groups;
  std::vector<char> strong((size_t)S, 0), back((size_t)S, 0);
  {
    int acc = 0;
    for (size_t i = 0; i < groups.size() && acc < S; i++) { strong[(size_t)acc] = 1; acc += groups[i]; }
    strong[0] = 1;
  }
  if (prev.meter.num == 4 && prev.meter.den == 4) {
    int a = (int)floorInt(S / 4.0), b = (int)floorInt(3.0 * S / 4);
    if (a >= 0 && a < S) back[(size_t)a] = 1;
    if (b >= 0 && b < S) back[(size_t)b] = 1;
  } else {
    int a2 = 0;
    for (size_t i = 0; i < groups.size() && a2 < S; i++) { if (i > 0) back[(size_t)a2] = 1; a2 += groups[i]; }
  }
  bool haveDna = o.dna != nullptr;
  Dna adna;
  double fac = 1;
  if (haveDna) { adna = normalizeDna(*o.dna); fac = prev.meta.hasTempoFit ? prev.meta.tempoFactor : 1; }
  auto dnaAnch = [&](const Event& e) {
    double lin = (double)e.bar * S + e.step;
    if (fac == 2) return jsmod(lin, 2) == 0 && anchorAt(adna, e.voice, floorInt(lin / 2 / S), jsmod(lin / 2, S));
    if (fac < 1) return anchorAt(adna, e.voice, floorInt(lin * 2 / S), jsmod(lin * 2, S)) || anchorAt(adna, e.voice, floorInt((lin * 2 + 1) / S), jsmod(lin * 2 + 1, S));
    return anchorAt(adna, e.voice, e.bar, e.step);
  };
  auto inRange = [&](const std::vector<char>& v, int i) { return i >= 0 && i < (int)v.size() && v[(size_t)i]; };
  auto isProtected = [&](const Event& e) {
    return e.voice == CRASH || e.kind == 'r'
           || (haveDna && e.kind != 'f' && e.kind != 'g' && dnaAnch(e))
           || (e.voice == KICK && inRange(strong, e.step) && e.kind != 'f')
           || ((e.voice == SNARE || e.voice == CLAP) && inRange(back, e.step) && e.kind != 'f');
  };

  double offSum[kNumVoices][2] = {}, offN[kNumVoices][2] = {};
  std::vector<std::vector<int>> hitAt((size_t)kNumVoices, std::vector<int>((size_t)std::max(S, 1), 0));
  size_t maxHands = 2;
  std::unordered_map<long, std::vector<int>> handsPer;
  for (const Event& e : evs) {
    int k = e.step & 1;
    if (e.kind == 'n' || e.kind == 'g') {
      double d = e.tick - ((double)e.bar * BT + e.step * st);
      if (d > -st / 2 && d < st / 2) { offSum[e.voice][k] += d; offN[e.voice][k] += 1; }
    }
    if (e.step >= 0 && e.step < S) hitAt[(size_t)e.voice][(size_t)e.step]++;
    if (isHand(e.voice)) {
      long key = (long)e.bar * S + e.step;
      auto& l = handsPer[key];
      if (std::find(l.begin(), l.end(), e.voice) == l.end()) l.push_back(e.voice);
      if (l.size() > maxHands) maxHands = l.size();
    }
  }
  auto voiceOff = [&](int v, int step) { int k = step & 1; return offN[v][k] != 0 ? roundInt(offSum[v][k] / offN[v][k]) : 0.0; };
  auto handsAt = [&](int bar, int step, size_t except) {
    std::vector<int> list;
    for (size_t i = 0; i < evs.size(); i++) {
      const Event& e = evs[i];
      if (i != except && e.bar == bar && e.step == step && isHand(e.voice) && std::find(list.begin(), list.end(), e.voice) == list.end()) list.push_back(e.voice);
    }
    return list.size();
  };
  auto occupied = [&](int v, int bar, int step, size_t except) {
    for (size_t i = 0; i < evs.size(); i++) if (i != except && evs[i].voice == v && evs[i].bar == bar && evs[i].step == step) return true;
    return false;
  };
  auto inOpenRing = [&](int tick, size_t except) {
    for (size_t i = 0; i < evs.size(); i++) {
      const Event& e = evs[i];
      if (i != except && e.voice == HAT_OPEN && e.tick < tick && tick < e.tick + e.durationTicks) return true;
    }
    return false;
  };

  Rng rng(subSeed(seed, 41, barNo));
  std::vector<size_t> pool;
  for (size_t i = 0; i < evs.size(); i++) {
    const Event& e = evs[i];
    if (locked[(size_t)e.voice] || isProtected(e)) continue;
    pool.push_back(i);
  }
  if (pool.empty()) return out;
  for (size_t i = pool.size(); i-- > 1;) { size_t j = (size_t)rng.int_((int)i + 1); std::swap(pool[i], pool[j]); }
  size_t K = (size_t)std::min((double)pool.size(), roundInt(amount * (double)pool.size()));
  double maxNet = floorInt(0.1 * n0);
  double net = 0;
  std::vector<size_t> drop;

  auto tickFor = [&](int v, int bar, int step, char kind) {
    double t = (double)bar * BT + floorInt(step * st) + (kind == 'f' ? 0 : voiceOff(v, step));
    double lo = (double)bar * BT, hi = (double)(bar + 1) * BT - 1;
    return (int)(t < lo ? lo : t > hi ? hi : t);
  };
  auto stepOk = [&](size_t idx, int bar, int step, char kind) {
    const Event& e = evs[idx];
    if (step < 0 || step >= S) return false;
    int z = zoneOf(bar);
    if (kind == 'f') { if (z >= 0 && step < z) return false; }
    else if (z >= 0 && step >= z) return false;
    if (occupied(e.voice, bar, step, idx)) return false;
    if (isHand(e.voice) && (double)handsAt(bar, step, idx) + 1 > (double)maxHands) return false;
    if (e.voice == KICK && inRange(back, step)) return false;
    int t = tickFor(e.voice, bar, step, kind);
    if (e.voice == HAT_CLOSED && inOpenRing(t, idx)) return false;
    return true;
  };
  auto pickStep = [&](size_t idx, bool wide) {
    std::vector<int> cand;
    std::vector<double> w;
    double tot = 0;
    const Event& e = evs[idx];
    for (int s = 0; s < S; s++) {
      if (s == e.step && !wide) continue;
      if (!stepOk(idx, e.bar, s, e.kind)) continue;
      double dist = std::abs(s - e.step);
      double near = wide ? 1 : (dist <= 3 ? 4 - dist : 0.3);
      double wt = near * (1 + 2 * (double)hitAt[(size_t)e.voice][(size_t)s] / std::max(1.0, (double)prev.bars)) * (strong[(size_t)s] ? 1.5 : 1);
      cand.push_back(s); w.push_back(wt); tot += wt;
    }
    if (cand.empty()) return -1;
    double x = rng.float_() * tot;
    for (size_t i = 0; i < cand.size(); i++) { x -= w[i]; if (x < 0) return cand[i]; }
    return cand.back();
  };
  auto place = [&](size_t idx, int step) {
    Event& e = evs[idx];
    e.step = step;
    e.tick = tickFor(e.voice, e.bar, step, e.kind);
    int room = (e.bar + 1) * BT - e.tick;
    if (e.durationTicks > room) e.durationTicks = std::max(1, room);
  };
  auto nudge = [&](Event& e) {
    int r = e.kind == 'g' ? 3 : 8;
    int d = rng.int_(2 * r + 1) - r;
    e.velocity = std::max(1, std::min(127, e.velocity + (d == 0 ? 1 : d)));
  };

  for (size_t i = 0; i < K; i++) {
    size_t idx = pool[i];
    double u = rng.float_();
    double cur = n0 + net;
    if (u < 0.55 || evs[idx].kind == 'f') {
      int s = pickStep(idx, false);
      if (s < 0) nudge(evs[idx]); else place(idx, s);
    } else if (u < 0.8) {
      nudge(evs[idx]);
    } else {
      bool wantAdd = cur < baseCount ? true : cur > baseCount ? false : rng.float_() < 0.5;
      if (!wantAdd) {
        if (net - 1 >= -maxNet && cur - 1 >= 0.8 * baseCount - 1e-9 && cur - 1 >= 1) { drop.push_back(idx); net--; }
        else nudge(evs[idx]);
      } else if (net + 1 <= maxNet && cur + 1 <= 1.2 * baseCount + 1e-9) {
        int s = pickStep(idx, true);
        if (s < 0) { nudge(evs[idx]); continue; }
        Event ne;
        {
          const Event& e = evs[idx];
          ne.voice = e.voice; ne.bar = e.bar; ne.step = s; ne.tick = 0; ne.velocity = e.velocity; ne.durationTicks = e.durationTicks; ne.kind = e.kind;
        }
        ne.tick = tickFor(ne.voice, ne.bar, s, ne.kind);
        int room = (ne.bar + 1) * BT - ne.tick;
        if (ne.durationTicks > room) ne.durationTicks = std::max(1, room);
        nudge(ne);
        evs.push_back(ne);
        net++;
      } else nudge(evs[idx]);
    }
  }
  std::vector<char> dropSet(evs.size(), 0);
  for (size_t i : drop) dropSet[i] = 1;
  std::vector<Event> res;
  for (size_t i = 0; i < evs.size(); i++) if (!dropSet[i]) res.push_back(evs[i]);
  for (Event& e : res) if (locked[(size_t)e.voice]) e.locked = true;
  res = pruneAndChoke(res);
  sortFinal(res);
  for (Event& e : res) e.locked = false;
  out.events = res;
  out.meta.hasEvolve = true;
  out.meta.evolveStep = (havePrevEvolve ? prev.meta.evolveStep : 0) + 1;
  out.meta.evolveBaseCount = baseCount;
  out.meta.evolveSeed = seed;
  out.meta.evolveAmount = amount;
  out.meta.evolveBar = barNo;
  return out;
}

}  // namespace sensei
