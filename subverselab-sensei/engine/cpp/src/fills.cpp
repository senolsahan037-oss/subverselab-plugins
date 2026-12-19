// engine/fills.js: the fill vocabulary (23 types) and planFill().
#include <algorithm>
#include <cstring>
#include <map>
#include "internal.h"
#include "sensei_data.h"

namespace sensei {
namespace {

typedef std::array<bool, kNumVoices> VSet;

VSet vset(std::initializer_list<int> l) { VSet s{}; for (int v : l) s[(size_t)v] = true; return s; }
VSet vmerge(const VSet& a, const VSet& b) { VSet r = a; for (int i = 0; i < kNumVoices; i++) if (b[(size_t)i]) r[(size_t)i] = true; return r; }

const VSet LIGHT = vset({HAT_CLOSED, HAT_OPEN, RIDE, SHAKER, PERC});
const VSet SNARES = vset({SNARE, CLAP, RIM});
const VSet TOMS = vset({TOM_LOW, TOM_MID, TOM_HIGH});
const VSet ALLV = vset({KICK, SNARE, CLAP, RIM, HAT_CLOSED, HAT_OPEN, RIDE, TOM_LOW, TOM_MID, TOM_HIGH, PERC, SHAKER});

double shortMin(int S, double n) { return S >= 16 ? n : std::max(2.0, std::floor(n * S / 16 + 0.5)); }

struct Ctx {
  int S;
  double T, B, beatSteps;
  bool odd;
  int barTicks;
  std::string style;
  double lv;
  Rng* rng;
  const std::array<bool, kNumVoices>* hasV;
  int snare;  // voice or -1
  std::vector<int> toms, tomLike, bbv, bbs;
  double len;
  bool mined;
  bool has(int v) const { return (*hasV)[(size_t)v]; }
};

struct GenRes {
  bool ok = false;
  double len = 0;
  VSet clear{};
  std::vector<int> cuts;
  bool crash = true;
  std::vector<FillEvent> events;
  bool hasTemplate = false;
  std::string templateId;
};

int velOf(const Ctx& c, double x) {
  return (int)clampI(roundInt(34 + 93 * c01(x) * (0.72 + 0.28 * c.lv)), 1, 127);
}
FillEvent ev(int voice, double pos, int vel, int maxDur = 0) { return FillEvent{voice, (int)roundInt(pos), vel, maxDur}; }

template <class T>
const T& pickOf(Ctx& c, const std::vector<T>& arr) { return arr[(size_t)c.rng->int_((int)arr.size())]; }

GenRes finish(double len, const VSet& clear, const std::vector<int>& cuts, bool crash, std::vector<FillEvent> events) {
  GenRes r;
  r.ok = true; r.len = len; r.clear = clear; r.cuts = cuts; r.crash = crash; r.events = std::move(events);
  return r;
}

// ---- designed generators -------------------------------------------------------------------------

GenRes gen_kick_pickup(Ctx& c) {
  double S = c.S, T = c.T;
  static const std::vector<std::vector<double>> opts = {{-1}, {-2}, {-3, -1}, {-3, -2}, {-2, -1}};
  const std::vector<double>& pat = pickOf(c, opts);
  std::vector<FillEvent> events;
  for (size_t j = 0; j < pat.size(); j++) events.push_back(ev(KICK, (S + pat[j]) * T, velOf(c, 0.78 + 0.22 * (double)(j + 1) / (double)pat.size())));
  if (c.snare >= 0 && c.rng->float_() < 0.3) events.push_back(ev(c.snare, (S - 1) * T, velOf(c, 0.4)));
  return finish(S - (S + pat[0]), vset({KICK}), {}, true, events);
}

GenRes gen_kick_double(Ctx& c) {
  double S = c.S, T = c.T;
  int v = c.rng->int_(3);
  std::vector<FillEvent> events;
  double first;
  if (v == 0) { events.push_back(ev(KICK, (S - 2) * T, velOf(c, 0.85))); events.push_back(ev(KICK, (S - 1) * T, velOf(c, 1))); first = S - 2; }
  else if (v == 1) { events.push_back(ev(KICK, (S - 3) * T, velOf(c, 0.8))); events.push_back(ev(KICK, (S - 2) * T + T / 2, velOf(c, 0.7))); events.push_back(ev(KICK, (S - 1) * T, velOf(c, 1))); first = S - 3; }
  else { events.push_back(ev(KICK, (S - 1) * T - T / 2, velOf(c, 0.7))); events.push_back(ev(KICK, (S - 1) * T, velOf(c, 1))); first = S - 2; }
  return finish(S - first, vset({KICK, HAT_CLOSED, HAT_OPEN}), {}, true, events);
}

GenRes gen_hat_open_lift(Ctx& c) {
  double S = c.S, T = c.T;
  int v = c.rng->int_(4);
  std::vector<FillEvent> events;
  double first;
  if (v == 0) { events.push_back(ev(HAT_OPEN, (S - 2) * T, velOf(c, 0.85))); events.push_back(ev(HAT_CLOSED, (S - 1) * T, velOf(c, 0.7))); first = S - 2; }
  else if (v == 1) { events.push_back(ev(HAT_OPEN, (S - 3) * T, velOf(c, 0.8))); events.push_back(ev(HAT_CLOSED, (S - 2) * T, velOf(c, 0.6))); events.push_back(ev(HAT_CLOSED, (S - 1) * T, velOf(c, 0.75))); first = S - 3; }
  else if (v == 2) { events.push_back(ev(HAT_OPEN, (S - 1) * T, velOf(c, 0.9))); first = S - 1; }
  else { events.push_back(ev(HAT_OPEN, (S - 4) * T + 2 * T, velOf(c, 0.85))); events.push_back(ev(HAT_OPEN, (S - 1) * T, velOf(c, 0.95))); events.push_back(ev(HAT_CLOSED, (S - 3) * T, velOf(c, 0.6))); first = S - 3; }
  if (c.has(KICK) && c.rng->float_() < 0.35) events.push_back(ev(KICK, (S - 1) * T, velOf(c, 0.8)));
  return finish(S - first, vset({HAT_CLOSED, HAT_OPEN, RIDE}), {}, true, events);
}

GenRes gen_drop(Ctx& c) {
  double S = c.S, T = c.T, beat = c.beatSteps;
  double len = c.lv > 0.45 && c.rng->float_() < 0.5 ? beat * 2 : beat;
  std::vector<FillEvent> events;
  int tail = c.rng->int_(5);
  if (tail == 1 && c.has(KICK)) events.push_back(ev(KICK, (S - 1) * T, velOf(c, 0.8)));
  else if (tail == 2 && c.snare >= 0) events.push_back(ev(c.snare, (S - 1) * T, velOf(c, 0.45)));
  else if (tail == 3 && c.has(HAT_CLOSED)) events.push_back(ev(HAT_CLOSED, (S - 1) * T, velOf(c, 0.4)));
  else if (tail == 4 && c.has(HAT_OPEN)) events.push_back(ev(HAT_OPEN, (S - 1) * T, velOf(c, 0.6)));
  return finish(len, ALLV, {KICK, SNARE, CLAP, RIM, HAT_CLOSED, HAT_OPEN, RIDE, PERC, SHAKER, TOM_LOW, TOM_MID, TOM_HIGH}, true, events);
}

GenRes gen_snare_clap_stack(Ctx& c) {
  double S = c.S, T = c.T;
  static const std::vector<std::vector<double>> opts = {{-2}, {-2, -1}, {-6, -2}, {-3, -1}, {-5, -2}};
  const std::vector<double>& pat = pickOf(c, opts);
  int second = c.snare != CLAP && c.has(CLAP) ? CLAP : c.snare != RIM && c.has(RIM) ? RIM : c.snare != SNARE && c.has(SNARE) ? SNARE : -1;
  std::vector<FillEvent> events;
  for (size_t j = 0; j < pat.size(); j++) {
    double x = 0.7 + 0.3 * (double)(j + 1) / (double)pat.size();
    double pos = (S + pat[j]) * T;
    events.push_back(ev(c.snare, pos, velOf(c, x)));
    if (second >= 0) events.push_back(ev(second, pos, velOf(c, x * 0.9)));
    else events.push_back(ev(c.snare, pos + 60, velOf(c, x * 0.55)));
  }
  return finish(S - (S + pat[0]), vmerge(LIGHT, SNARES), {}, true, events);
}

GenRes gen_snare_run16(Ctx& c) {
  double S = c.S, T = c.T;
  Rng& r = *c.rng;
  double len = clampI(c.len, 3, S - 4);
  double so = len > 4 ? r.int_(3) : 0;
  double eo = r.float_() < 0.35 ? 1 : 0;
  int acc = r.int_(5);
  double z0 = S - len;
  std::vector<FillEvent> events;
  double n = len - so - eo;
  for (int j = 0; j < n; j++) {
    if (r.float_() > 0.88 && j > 0 && j < n - 1) continue;
    double f = n > 1 ? j / (n - 1) : 1;
    double x;
    if (acc == 0) x = 0.3 + 0.7 * f;
    else if (acc == 1) x = (j % 4 == 0) ? 1 : 0.62;
    else if (acc == 2) x = 1 - 0.6 * f;
    else if (acc == 3) x = (j % 2 == 0) ? 0.95 : 0.5;
    else x = f < 0.5 ? 0.35 + 1.1 * f : 0.9 - 0.9 * (f - 0.5);
    events.push_back(ev(c.snare, (z0 + so + j) * T, velOf(c, x)));
  }
  if (eo != 0 && c.has(KICK) && r.float_() < 0.6) events.push_back(ev(KICK, (S - 1) * T, velOf(c, 0.85)));
  return finish(len, vmerge(LIGHT, SNARES), {}, true, events);
}

GenRes gen_snare_triplet(Ctx& c) {
  double S = c.S, T = c.T, B = c.B;
  Rng& r = *c.rng;
  double len = clampI(c.len, 4, 8);
  double g = r.float_() < 0.55 ? B / 3 : B / 6;
  double total = len * T;
  double p0 = S * T - total;
  int alt = -1;
  if (!c.tomLike.empty() && r.float_() < 0.5) alt = c.tomLike[c.tomLike.size() > 1 ? (size_t)r.int_((int)c.tomLike.size()) : 0];
  std::vector<FillEvent> events;
  double n = std::floor(total / g + 0.0001);
  for (int k = 0; k < n; k++) {
    int group = g == B / 3 ? 3 : 6;
    bool first = k % group == 0;
    double x = (first ? 0.95 : 0.62) * (0.7 + 0.3 * (k / n));
    int voice = alt >= 0 && k % group != 0 && (k % 3 != 0) ? alt : c.snare;
    events.push_back(ev(voice, p0 + k * g, velOf(c, x), (int)roundInt(g) - 1));
  }
  return finish(len, vmerge(vmerge(LIGHT, SNARES), TOMS), {}, true, events);
}

GenRes gen_snare_roll32(Ctx& c) {
  double S = c.S, T = c.T;
  Rng& r = *c.rng;
  double len = clampI(c.len, 2, 8);
  double g = T / 2;
  double p0 = S * T - len * T;
  int n = (int)(len * 2);
  std::vector<FillEvent> events;
  int curve = r.int_(2);
  for (int k = 0; k < n; k++) {
    double f = (double)k / (double)(n - 1);
    events.push_back(ev(c.snare, p0 + k * g, velOf(c, curve == 0 ? 0.2 + 0.8 * f : 0.3 + 0.7 * f * f), (int)roundInt(g) - 1));
  }
  return finish(len, vmerge(LIGHT, SNARES), {}, true, events);
}

GenRes gen_snare_figure(Ctx& c) {
  double S = c.S, T = c.T;
  Rng& r = *c.rng;
  static const std::vector<std::vector<double>> opts = {{-6, -5, -3, -1}, {-5, -2, -1}, {-8, -7, -4.5, -3, -1}, {-3, -2, -1}, {-7, -5, -3, -1}, {-6, -3, -2, -1}, {-5.5, -3.5, -1.5, -1}};
  const std::vector<double>& fig = pickOf(c, opts);
  std::vector<FillEvent> events;
  double first = S;
  for (size_t j = 0; j < fig.size(); j++) {
    if (j > 0 && j < fig.size() - 1 && r.float_() < 0.15) continue;
    double st = S + fig[j];
    if (st < first) first = std::floor(st);
    events.push_back(ev(c.snare, st * T, velOf(c, 0.55 + 0.45 * (double)(j + 1) / (double)fig.size())));
  }
  return finish(S - first, vmerge(LIGHT, SNARES), {}, true, events);
}

GenRes tomCascade(Ctx& c, bool down) {
  double S = c.S, T = c.T;
  Rng& r = *c.rng;
  double len = clampI(c.len, 4, S);
  double z0 = S - len;
  std::vector<int> list = c.tomLike;
  if (!down) std::reverse(list.begin(), list.end());
  bool eighth = len >= 8 && r.float_() < 0.4;
  double stepSz = eighth ? 2 : 1;
  std::vector<FillEvent> events;
  int n = (int)std::floor(len / stepSz);
  bool crescendo = r.float_() < 0.6;
  for (int j = 0; j < n; j++) {
    if (j == 0 && n > 3 && r.float_() < 0.25) continue;
    double pos = (z0 + j * stepSz) * T;
    double f = n > 1 ? (double)j / (double)(n - 1) : 1;
    double x = crescendo ? 0.45 + 0.55 * f : 0.85 + 0.15 * (j % 2 == 0 ? 1 : 0.8);
    int ti = list.size() > 1 ? (int)clampI(std::floor(f * (double)list.size() * 0.999), 0, (double)list.size() - 1) : 0;
    if (j % 4 == 0 && c.snare >= 0 && r.float_() < 0.4) events.push_back(ev(c.snare, pos, velOf(c, x)));
    else events.push_back(ev(list[(size_t)ti], pos, velOf(c, x)));
  }
  return finish(len, vmerge(vmerge(LIGHT, SNARES), TOMS), {}, true, events);
}
GenRes gen_tom_down(Ctx& c) { return tomCascade(c, true); }
GenRes gen_tom_up(Ctx& c) { return tomCascade(c, false); }

GenRes gen_tom_broken(Ctx& c) {
  double S = c.S, T = c.T;
  Rng& r = *c.rng;
  double len = clampI(c.len, 4, S);
  double z0 = S - len;
  std::vector<FillEvent> events;
  int cur = r.int_((int)c.tomLike.size());
  for (int j = 0; j < len; j++) {
    bool last = j == len - 1;
    if (!last && r.float_() > 0.58) continue;
    int move = r.int_(3) - 1;
    cur = (int)clampI(cur + move, 0, (double)c.tomLike.size() - 1);
    double bump = r.float_() < 0.25 ? 0.12 : 0;
    events.push_back(ev(c.tomLike[(size_t)cur], (z0 + j) * T, velOf(c, 0.55 + 0.45 * (j / len) + bump)));
  }
  if (c.snare >= 0 && r.float_() < 0.5) events.push_back(ev(c.snare, (S - 1) * T, velOf(c, 0.9)));
  return finish(len, vmerge(vmerge(LIGHT, SNARES), TOMS), {}, true, events);
}

GenRes gen_flam_drag(Ctx& c) {
  double S = c.S, T = c.T;
  Rng& r = *c.rng;
  double bs = S - 4;
  for (size_t i = 0; i < c.bbs.size(); i++) if (c.bbs[i] < S && c.bbs[i] > S / 2 && c.bbs[i] > bs - 99) bs = c.bbs[i];
  int v = !c.bbv.empty() ? c.bbv[0] : c.snare;
  bool drag = r.float_() < 0.45;
  double g = 44;
  std::vector<FillEvent> events;
  std::vector<double> graces;
  if (drag) { graces.push_back(2 * g); graces.push_back(g); } else graces.push_back(g);
  for (size_t j = 0; j < graces.size(); j++) events.push_back(ev(v, bs * T - graces[j], velOf(c, 0.38 + 0.08 * (double)j)));
  events.push_back(ev(v, bs * T, velOf(c, 0.95)));
  if (r.float_() < 0.45) {
    events.push_back(ev(c.snare, (S - 1) * T - g, velOf(c, 0.35)));
    events.push_back(ev(c.snare, (S - 1) * T, velOf(c, 0.7)));
  }
  return finish(S - bs + 1, VSet{}, {}, true, events);
}

GenRes gen_unison_stabs(Ctx& c) {
  double S = c.S, T = c.T;
  static const std::vector<std::vector<double>> opts = {{-6, -3, -1}, {-5, -3, -1}, {-4, -2}, {-8, -6, -4, -2}, {-3, -2, -1}, {-7, -4.5, -2}, {-5, -2}};
  const std::vector<double>& pat = pickOf(c, opts);
  std::vector<FillEvent> events;
  double first = S;
  for (size_t j = 0; j < pat.size(); j++) {
    double st = S + pat[j];
    if (st < first) first = std::floor(st);
    double x = 0.8 + 0.2 * (double)(j + 1) / (double)pat.size();
    events.push_back(ev(KICK, st * T, velOf(c, x)));
    events.push_back(ev(c.snare, st * T, velOf(c, x)));
  }
  return finish(S - first, vmerge(vmerge(LIGHT, SNARES), vset({KICK})), {}, true, events);
}

GenRes gen_hat_ratchet(Ctx& c) {
  double S = c.S, T = c.T, B = c.B;
  Rng& r = *c.rng;
  double len = clampI(c.len, 2, 8);
  int shape = r.int_(3);
  double total = len * T;
  double p0 = S * T - total;
  std::vector<FillEvent> events;
  double pos = 0;
  while (pos < total - 1) {
    double p = pos / total;
    double gap;
    if (shape == 0) gap = p < 0.4 ? T : p < 0.75 ? B / 6 : T / 2;
    else if (shape == 1) gap = T / 2;
    else gap = B / 6;
    gap = roundInt(gap);
    int vel = velOf(c, 0.3 + 0.7 * p);
    events.push_back(ev(HAT_CLOSED, p0 + pos, vel, (int)gap - 1));
    pos += gap;
  }
  if (c.has(HAT_OPEN) && r.float_() < 0.3) events.push_back(ev(HAT_OPEN, (S - 1) * T + T / 2, velOf(c, 0.7)));
  return finish(len, vset({HAT_CLOSED, HAT_OPEN, RIDE, SHAKER}), {}, true, events);
}

GenRes gen_perc_call(Ctx& c) {
  double S = c.S, T = c.T;
  double len = clampI(c.len, shortMin(c.S, 6), S);
  double z0 = S - len;
  double half = std::floor(len / 2);
  static const std::vector<std::vector<int>> cells = {{0, 1, 3}, {0, 2, 3}, {0, 3}, {0, 1, 2}, {1, 2, 3}, {0, 2}};
  const std::vector<int>& call = pickOf(c, cells);
  const std::vector<int>& resp = pickOf(c, cells);
  int rv = c.has(RIM) ? RIM : PERC;
  std::vector<FillEvent> events;
  auto put = [&](int voice, const std::vector<int>& cell, double start, double count, double x) {
    for (double q = 0; q + 3 < count + 0.0001; q += 4) {
      for (size_t j = 0; j < cell.size(); j++) events.push_back(ev(voice, (start + q + cell[j]) * T, velOf(c, x * (0.8 + 0.2 * (j == 0 ? 1 : 0.6)))));
    }
  };
  put(PERC, call, z0, half, 0.8);
  put(rv, resp, z0 + half, len - half, rv == PERC ? 0.95 : 0.75);
  return finish(len, vset({PERC, SHAKER}), {}, true, events);
}

GenRes gen_reverse_build(Ctx& c) {
  double S = c.S, T = c.T;
  Rng& r = *c.rng;
  double len = clampI(c.len, shortMin(c.S, 8), S);
  double z0 = S - len;
  int v = c.has(SHAKER) && (r.float_() < 0.6 || !c.has(HAT_CLOSED)) ? SHAKER : HAT_CLOSED;
  double sz = r.float_() < 0.4 ? 2 : 1;
  std::vector<FillEvent> events;
  int n = (int)std::floor(len / sz);
  for (int j = 0; j < n; j++) {
    double f = (double)j / (double)(n - 1);
    events.push_back(ev(v, (z0 + j * sz) * T, velOf(c, 0.18 + 0.82 * f * f)));
  }
  if (c.snare >= 0 && r.float_() < 0.5) events.push_back(ev(c.snare, (S - 1) * T, velOf(c, 0.9)));
  VSet clr = vset({SHAKER});
  if (v == HAT_CLOSED) clr[HAT_CLOSED] = true;
  return finish(len, clr, {}, true, events);
}

GenRes gen_halftime(Ctx& c) {
  double S = c.S, T = c.T;
  Rng& r = *c.rng;
  std::vector<int> voices = !c.bbv.empty() ? c.bbv : std::vector<int>{c.snare};
  std::vector<FillEvent> events;
  for (size_t j = 0; j < voices.size(); j++) events.push_back(ev(voices[j], (S / 2) * T, velOf(c, 1)));
  if (r.float_() < 0.5 && c.has(KICK)) events.push_back(ev(KICK, (S / 2 + 3) * T, velOf(c, 0.7)));
  VSet clr{};
  for (int v : voices) clr[(size_t)v] = true;
  return finish(S, clr, voices, true, events);
}

GenRes gen_ride_choke(Ctx& c) {
  double S = c.S, T = c.T;
  int v = c.rng->int_(3);
  std::vector<FillEvent> events;
  double first;
  if (v == 0) {
    events.push_back(ev(RIDE, (S - 2) * T, velOf(c, 0.9), 240));
    if (c.has(HAT_CLOSED)) events.push_back(ev(HAT_CLOSED, (S - 1) * T, velOf(c, 0.7)));
    first = S - 2;
  } else if (v == 1) {
    events.push_back(ev(RIDE, (S - 4) * T + 2 * T, velOf(c, 0.7), 240));
    events.push_back(ev(RIDE, (S - 2) * T, velOf(c, 0.95), 240));
    events.push_back(ev(RIDE, (S - 1) * T, velOf(c, 0.5), 120));
    first = S - 2;
  } else {
    events.push_back(ev(RIDE, (S - 3) * T, velOf(c, 0.8), 240));
    events.push_back(ev(RIDE, (S - 2) * T, velOf(c, 0.7), 240));
    events.push_back(ev(RIDE, (S - 1) * T, velOf(c, 0.95), 120));
    first = S - 3;
  }
  return finish(S - first, vset({RIDE, HAT_CLOSED, HAT_OPEN}), {}, true, events);
}

GenRes gen_groove_variant(Ctx& c) {
  double S = c.S, T = c.T;
  Rng& r = *c.rng;
  std::vector<FillEvent> events;
  VSet clear = vset({HAT_CLOSED, HAT_OPEN});
  int n = 1 + r.int_(2);
  std::vector<int> used;
  double first = S - 2;
  for (int j = 0; j < n; j++) {
    int k = r.int_(4);
    for (int tries = 0; tries < 4 && std::find(used.begin(), used.end(), k) != used.end(); tries++) k = (k + 1) % 4;
    used.push_back(k);
    if (k == 0 && c.has(KICK)) {
      static const std::vector<double> o = {-6, -5, -3};
      double st = S + pickOf(c, o);
      events.push_back(ev(KICK, st * T, velOf(c, 0.75))); clear[KICK] = true;
      if (st < first) first = st;
    } else if (k == 1 && c.snare >= 0) {
      static const std::vector<double> o = {-3, -1};
      double st = S + pickOf(c, o);
      events.push_back(ev(c.snare, st * T, velOf(c, 0.26)));
      if (st < first) first = st;
    } else if (k == 2 && c.has(HAT_OPEN)) {
      events.push_back(ev(HAT_OPEN, (S - 2) * T, velOf(c, 0.7)));
    } else if (c.has(PERC)) {
      static const std::vector<double> o = {-3, -2, -1};
      double st = S + pickOf(c, o);
      events.push_back(ev(PERC, st * T, velOf(c, 0.6)));
      if (st < first) first = st;
    }
  }
  if (events.empty() && c.has(KICK)) events.push_back(ev(KICK, (S - 3) * T, velOf(c, 0.75)));
  return finish(S - first, clear, {}, false, events);
}

// ---- mined types ---------------------------------------------------------------------------------

const char* templateClass(const data::TemplateData& t, double barTicks) {
  const data::Tables& TB = data::tables();
  double half = barTicks / 2;
  int tom = 0, sn = 0, other = 0;
  for (int i = 0; i < t.nEv; i++) {
    const data::TemplateEv& e = TB.tevs[t.evOff + i];
    if (e.tick < half) continue;
    if (e.voice == TOM_LOW || e.voice == TOM_MID || e.voice == TOM_HIGH) tom++;
    else if (e.voice == SNARE || e.voice == CLAP || e.voice == RIM) sn++;
    else if (e.voice != CRASH) other++;
  }
  if (tom >= 2) return "tom";
  if (sn >= 3 && sn >= other * 0.6) return "snare";
  return "groove";
}

std::vector<std::string> templatePool(const std::string& style) {
  static const std::map<std::string, std::vector<std::string>> base = {
    {"boom_bap", {"boom_bap", "funk"}}, {"trap", {"trap", "drill", "boom_bap"}}, {"drill", {"drill", "trap"}},
    {"house", {"house", "uk_garage", "hard_techno"}}, {"hard_techno", {"hard_techno", "house"}}, {"funk", {"funk", "boom_bap"}},
    {"uk_garage", {"uk_garage", "house"}}, {"soul", {"funk", "boom_bap"}}, {"synthwave", {"house", "uk_garage", "hard_techno"}},
    {"chiptune", {"hard_techno", "house", "trap"}}, {"afro_latin", {"funk", "boom_bap", "house"}}, {"anatolian", {"funk", "boom_bap", "house"}}};
  static const char* const alias[][2] = {
    {"phonk", "trap"}, {"memphis", "trap"}, {"grime", "drill"}, {"footwork", "trap"}, {"dubstep", "trap"}, {"jersey_club", "uk_garage"},
    {"rnb", "soul"}, {"gospel", "soul"}, {"reggae", "soul"}, {"blues_shuffle", "soul"}, {"jazz_swing", "soul"},
    {"deep_house", "house"}, {"trance", "house"}, {"hardstyle", "hard_techno"}, {"metal", "hard_techno"},
    {"afrobeats", "afro_latin"}, {"amapiano", "afro_latin"}, {"reggaeton", "afro_latin"}, {"dancehall", "afro_latin"}, {"salsa", "afro_latin"},
    {"cumbia", "afro_latin"}, {"baile_funk", "afro_latin"},
    {"halay", "anatolian"}, {"arabesk", "anatolian"}, {"maqsum", "anatolian"}, {"roman", "anatolian"}, {"zeybek", "anatolian"}, {"aksak", "anatolian"}};
  auto it = base.find(style);
  if (it != base.end()) return it->second;
  for (auto& a : alias) if (style == a[0]) return base.at(a[1]);
  return {"boom_bap", "funk", "house"};
}

int mapVoice(const Ctx& c, int v) {
  if (v == CRASH) return -1;
  if (v == TOM_LOW || v == TOM_MID || v == TOM_HIGH) {
    if (c.has(v)) return v;
    if (!c.tomLike.empty()) {
      size_t want = v == TOM_HIGH ? 0 : v == TOM_LOW ? c.tomLike.size() - 1 : c.tomLike.size() / 2;
      return c.tomLike[want];
    }
    return c.snare;
  }
  std::vector<int> fb;
  switch (v) {
    case KICK: fb = {KICK}; break;
    case SNARE: fb = {SNARE, CLAP, RIM}; break;
    case CLAP: fb = {CLAP, SNARE, RIM}; break;
    case RIM: fb = {RIM, SNARE, CLAP}; break;
    case HAT_CLOSED: fb = {HAT_CLOSED}; break;
    case HAT_OPEN: fb = {HAT_OPEN, HAT_CLOSED}; break;
    case RIDE: fb = {RIDE, HAT_CLOSED}; break;
    case PERC: fb = {PERC, RIM, SHAKER}; break;
    case SHAKER: fb = {SHAKER, PERC, HAT_CLOSED}; break;
    default: return -1;
  }
  for (int x : fb) if (c.has(x)) return x;
  return -1;
}

GenRes genMined(Ctx& c, const char* cls) {
  const data::Tables& TB = data::tables();
  double S = c.S, T = c.T;
  Rng& r = *c.rng;
  std::vector<std::string> pools = templatePool(c.style);
  std::vector<const data::TemplateData*> cands;
  std::vector<double> w;
  double tot = 0;
  for (int i = 0; i < TB.nTemplates; i++) {
    const data::TemplateData& t = TB.templates[i];
    if (std::strcmp(templateClass(t, c.barTicks), cls) != 0) continue;
    auto pi = std::find(pools.begin(), pools.end(), std::string(t.style));
    if (pi == pools.end()) continue;
    double wt = pi == pools.begin() ? 4 : 1;
    cands.push_back(&t); w.push_back(wt); tot += wt;
  }
  if (cands.empty()) return GenRes();
  double u = r.float_() * tot;
  size_t k = 0;
  while (k + 1 < cands.size() && u >= w[k]) { u -= w[k]; k++; }
  const data::TemplateData& t = *cands[k];
  double z0 = S - clampI(c.len, 2, S);
  auto inZone = [&]() {
    int n = 0;
    for (int i = 0; i < t.nEv; i++) { const data::TemplateEv& e = TB.tevs[t.evOff + i]; if (e.tick >= z0 * T && e.voice != CRASH) n++; }
    return n;
  };
  while (z0 > 0 && inZone() < 4) z0--;
  std::vector<FillEvent> events;
  for (int i = 0; i < t.nEv; i++) {
    const data::TemplateEv& e = TB.tevs[t.evOff + i];
    if (e.tick < z0 * T) continue;
    int v = mapVoice(c, e.voice);
    if (v < 0) continue;
    bool dup = false;
    for (FillEvent& q : events) if (q.voice == v && q.pos == e.tick) { dup = true; if (e.vel > q.vel) q.vel = e.vel; }
    if (!dup) events.push_back(ev(v, e.tick, (int)clampI(roundInt(e.vel * (0.8 + 0.2 * c.lv)), 1, 127)));
  }
  if (events.size() < 2) return GenRes();
  GenRes res = finish(S - z0, ALLV, {}, true, events);
  res.hasTemplate = true;
  res.templateId = t.id;
  return res;
}
GenRes gen_mined_groove(Ctx& c) { return genMined(c, "groove"); }
GenRes gen_mined_snare(Ctx& c) { return genMined(c, "snare"); }
GenRes gen_mined_tom(Ctx& c) { return genMined(c, "tom"); }

// ---- registry ------------------------------------------------------------------------------------

bool need_kick(const Ctx& c) { return c.has(KICK); }
bool need_hatlift(const Ctx& c) { return c.has(HAT_OPEN) && c.has(HAT_CLOSED); }
bool need_true(const Ctx&) { return true; }
bool need_snare(const Ctx& c) { return c.snare >= 0; }
bool need_tom(const Ctx& c) { return !c.tomLike.empty(); }
bool need_kicksnare(const Ctx& c) { return c.has(KICK) && c.snare >= 0; }
bool need_hatc(const Ctx& c) { return c.has(HAT_CLOSED); }
bool need_perc(const Ctx& c) { return c.has(PERC); }
bool need_rev(const Ctx& c) { return c.has(SHAKER) || c.has(HAT_CLOSED); }
bool need_half(const Ctx& c) { return c.snare >= 0 && !c.odd; }
bool need_ride(const Ctx& c) { return c.has(RIDE); }
bool need_mined(const Ctx& c) { return c.mined; }

struct TypeDef {
  const char* name;
  double minLv;
  bool hasMax;
  double maxLv;
  double cx;
  bool big;
  bool crashFalse;
  bool (*need)(const Ctx&);
  GenRes (*gen)(Ctx&);
};

const TypeDef TYPES[kNumFillTypes] = {
  {"kick_pickup", 0.06, true, 0.75, 0, false, false, need_kick, gen_kick_pickup},
  {"kick_double", 0.1, true, 0.85, 0.2, false, false, need_kick, gen_kick_double},
  {"hat_open_lift", 0.06, true, 0.8, 0.1, false, false, need_hatlift, gen_hat_open_lift},
  {"drop", 0.06, false, 0, 0.2, false, false, need_true, gen_drop},
  {"snare_clap_stack", 0.06, true, 0.8, 0.2, false, false, need_snare, gen_snare_clap_stack},
  {"snare_run16", 0.12, false, 0, 0.1, false, false, need_snare, gen_snare_run16},
  {"snare_triplet", 0.2, false, 0, 0.5, false, false, need_snare, gen_snare_triplet},
  {"snare_roll32", 0.4, false, 0, 0.85, false, false, need_snare, gen_snare_roll32},
  {"snare_figure", 0.12, true, 0.9, 0.4, false, false, need_snare, gen_snare_figure},
  {"tom_down", 0.3, false, 0, 0.5, true, false, need_tom, gen_tom_down},
  {"tom_up", 0.3, false, 0, 0.6, true, false, need_tom, gen_tom_up},
  {"tom_broken", 0.25, false, 0, 0.7, false, false, need_tom, gen_tom_broken},
  {"flam_drag", 0.06, true, 0.85, 0.4, false, false, need_snare, gen_flam_drag},
  {"unison_stabs", 0.15, false, 0, 0.5, false, false, need_kicksnare, gen_unison_stabs},
  {"hat_ratchet", 0.1, false, 0, 0.6, false, false, need_hatc, gen_hat_ratchet},
  {"perc_call", 0.1, false, 0, 0.4, false, false, need_perc, gen_perc_call},
  {"reverse_build", 0.45, false, 0, 0.6, true, false, need_rev, gen_reverse_build},
  {"halftime", 0.6, false, 0, 0.7, true, false, need_half, gen_halftime},
  {"ride_choke", 0.06, true, 0.8, 0.3, false, false, need_ride, gen_ride_choke},
  {"groove_variant", 0.06, true, 0.7, 0.1, false, true, need_true, gen_groove_variant},
  {"mined_groove", 0.06, false, 0, 0.3, false, false, need_mined, gen_mined_groove},
  {"mined_snare", 0.1, false, 0, 0.5, false, false, need_mined, gen_mined_snare},
  {"mined_tom", 0.2, false, 0, 0.6, true, false, need_mined, gen_mined_tom},
};

double fillLength(int S, double lv, Rng& rng) {
  if (lv >= 0.92) return S;
  double t = lv * lv * (1.2 - 0.2 * lv);
  double n = std::floor(1 + (S - 1) * t + 0.5);
  if (n > 3) n += rng.int_(3) - 1;
  return clampI(n, 1, S);
}

}  // namespace

bool planFill(const FillParams& p, FillPlan* outPlan) {
  int S = p.S;
  double T = (double)p.barTicks / S;
  Rng& rng = *p.rng;
  const auto& has = p.hasVoice;
  Ctx c;
  c.S = S; c.T = T;
  c.B = p.beatTicks != 0 ? p.beatTicks : (double)p.barTicks / 4;
  c.beatSteps = p.beatSteps != 0 ? p.beatSteps : S / 4.0;
  c.odd = p.odd; c.barTicks = p.barTicks; c.style = p.style;
  c.hasV = &has;
  c.snare = has[SNARE] ? SNARE : has[CLAP] ? CLAP : has[RIM] ? RIM : has[PERC] ? PERC : -1;
  for (int v : {TOM_HIGH, TOM_MID, TOM_LOW}) if (has[(size_t)v]) c.toms.push_back(v);
  c.lv = c01(p.level);
  c.rng = &rng;
  c.tomLike = !c.toms.empty() ? c.toms : has[PERC] ? std::vector<int>{PERC} : std::vector<int>{};
  c.bbv = p.bbv; c.bbs = p.bbs;
  c.len = fillLength(S, c.lv, rng);
  c.mined = data::tables().nTemplates > 0 && p.barTicks == 3840;
  WeightSet wt = p.weights ? *p.weights : fillWeightsFor(p.style);
  double cx = c01(p.complexity);
  std::vector<const TypeDef*> elig;
  std::vector<double> ws;
  auto build = [&](bool strict) {
    elig.clear(); ws.clear();
    for (const TypeDef& t : TYPES) {
      if (c.lv < t.minLv || (t.hasMax && c.lv > t.maxLv)) continue;
      if (strict && p.sizeMid && t.big) continue;
      if (!t.need(c)) continue;
      int ti = (int)(&t - TYPES);
      double w = wt.has[ti] ? wt.w[ti] : 1;
      if (w <= 0) continue;
      w *= 1 + (cx - 0.5) * 2 * (t.cx - 0.4) * 0.8;
      if (strict && std::find(p.avoid.begin(), p.avoid.end(), std::string(t.name)) != p.avoid.end()) continue;
      elig.push_back(&t); ws.push_back(w);
    }
  };
  build(true);
  if (elig.empty()) build(false);
  if (elig.empty()) return false;
  for (int attempt = 0; attempt < 6 && !elig.empty(); attempt++) {
    double tot = 0;
    for (double w : ws) tot += w;
    double u = rng.float_() * tot;
    size_t k = 0;
    while (k + 1 < elig.size() && u >= ws[k]) { u -= ws[k]; k++; }
    const TypeDef* t = elig[k];
    GenRes r = t->gen(c);
    if (r.ok && !r.events.empty()) {
      double zs = S;
      for (const FillEvent& e : r.events) { double s = std::floor(e.pos / T); if (s < zs) zs = s; }
      double lenStep = S - r.len;
      if (lenStep < zs) zs = lenStep < 0 ? 0 : lenStep;
      if (std::strcmp(t->name, "drop") == 0 || std::strcmp(t->name, "halftime") == 0) zs = S - r.len;
      FillPlan& o = *outPlan;
      o.type = t->name;
      o.zoneStep = (int)zs;
      o.len = (int)r.len;
      o.clear = r.clear;
      o.cuts = r.cuts;
      o.crash = r.crash && !t->crashFalse;
      o.events = r.events;
      o.hasTemplate = r.hasTemplate;
      o.templateId = r.templateId;
      return true;
    }
    elig.erase(elig.begin() + (long)k);
    ws.erase(ws.begin() + (long)k);
  }
  return false;
}

}  // namespace sensei
