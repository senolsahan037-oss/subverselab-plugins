// Canonical text of a Pattern / Dna: the exchange format of the golden fixtures (mirrored by tools/write_golden.mjs).
#include <cstdio>
#include <cstring>
#include "internal.h"

namespace sensei {

std::string hexBits(double x) {
  if (x == 0) x = 0;  // -0 -> +0
  uint64_t u;
  std::memcpy(&u, &x, sizeof u);
  char buf[20];
  std::snprintf(buf, sizeof buf, "%016llx", (unsigned long long)u);
  return buf;
}

namespace {
template <class It, class F>
std::string joinWith(It b, It e, const char* sep, F f, const char* emptyText) {
  std::string out;
  for (It i = b; i != e; ++i) { if (!out.empty()) out += sep; out += f(*i); }
  return out.empty() ? emptyText : out;
}
std::string num(long long v) { return std::to_string(v); }
}  // namespace

std::string canonPattern(const Pattern& p) {
  std::string o;
  const Meta& m = p.meta;
  o += "pattern 1\n";
  o += "bars " + num(p.bars) + " " + num(p.stepsPerBar) + " " + num(p.barTicks) + " " + num(p.ppq) + "\n";
  o += "meter " + num(p.meter.num) + " " + num(p.meter.den) + " " + joinWith(p.meter.groups.begin(), p.meter.groups.end(), ",", [](int g) { return num(g); }, "-") + "\n";
  o += "engine " + m.engine + "\n";
  o += "seed " + num(m.seed) + "\n";
  o += "style " + m.style + "\n";
  o += "bpm " + hexBits(m.bpm) + "\n";
  o += "cand " + num(m.candidates) + " chosen " + num(m.chosen) + " mutated " + num(m.mutated ? 1 : 0) + "\n";
  o += "feel " + m.feel + "\n";
  o += "variation " + m.variation + "\n";
  o += "scores " + hexBits(m.scores.total) + " " + hexBits(m.scores.density) + " " + hexBits(m.scores.syncopation) + " " + hexBits(m.scores.backbeat) + " " + hexBits(m.scores.repetition) + "\n";
  o += "controls";
  for (double c : m.controls) o += " " + hexBits(c);
  o += "\n";
  o += "fillTypes " + joinWith(m.fillTypes.begin(), m.fillTypes.end(), ",", [](const std::string& s) { return s; }, "-") + "\n";
  o += "fillBars " + joinWith(m.fillBars.begin(), m.fillBars.end(), ",", [](int g) { return num(g); }, "-") + "\n";
  o += "crashBars " + joinWith(m.crashBars.begin(), m.crashBars.end(), ",", [](int g) { return num(g); }, "-") + "\n";
  if (m.hasTempoFit) o += "tempoFit " + hexBits(m.tempoFactor) + " " + (m.tempoLabel.empty() ? std::string("-") : m.tempoLabel) + "\n";
  else o += "tempoFit none\n";
  if (m.hasEvolve) o += "evolve " + num(m.evolveStep) + " " + hexBits(m.evolveBaseCount) + " " + num(m.evolveSeed) + " " + hexBits(m.evolveAmount) + " " + num(m.evolveBar) + "\n";
  else o += "evolve none\n";
  for (const FillInfo& f : m.fills) {
    o += "fill " + num(f.bar) + " " + f.type + " " + num(f.zoneStep) + " " + num(f.len) + " "
         + joinWith(f.cuts.begin(), f.cuts.end(), ",", [](int v) { return std::string(kVoiceNames[v]); }, "-") + " " + num(f.crash ? 1 : 0) + " "
         + (f.hasTemplate ? f.templateId : std::string("-")) + " " + hexBits(f.level) + " "
         + (f.fitted ? num(f.styleBar) : std::string("-")) + " " + (f.fitted ? num(f.styleZoneStep) : std::string("-")) + "\n";
  }
  o += "events " + num((long long)p.events.size()) + "\n";
  for (const Event& e : p.events) {
    o += "E " + std::string(kVoiceNames[e.voice]) + " " + num(e.bar) + " " + num(e.step) + " " + num(e.tick) + " " + num(e.velocity) + " " + num(e.durationTicks) + " " + std::string(1, e.kind) + "\n";
  }
  return o;
}

std::string canonDna(const Dna& d) {
  std::string o;
  auto dl = [](const std::vector<double>& v) { return joinWith(v.begin(), v.end(), ",", [](double x) { return hexBits(x); }, "-"); };
  auto il = [](const std::vector<int>& v) { return joinWith(v.begin(), v.end(), ",", [](int x) { return num(x); }, "-"); };
  o += "dna 1\n";
  o += "style " + d.style + "\n";
  o += "grid " + num(d.stepsPerBar) + " " + num(d.barTicks) + " " + num(d.cellBars) + " live " + num(d.live ? 1 : 0) + " fixture " + num(d.fixture ? 1 : 0) + "\n";
  o += "meter " + num(d.meter.num) + " " + num(d.meter.den) + " " + il(d.meter.groups) + " odd " + num(d.meter.odd ? 1 : 0) + "\n";
  o += "beat " + hexBits(d.beatSteps) + " " + hexBits(d.beatTicks) + "\n";
  o += "tempo " + hexBits(d.tempoMin) + " " + hexBits(d.tempoMax) + " " + hexBits(d.tempoDef) + "\n";
  o += "swing " + hexBits(d.swing) + " " + hexBits(d.swing8) + "\n";
  o += "rules " + hexBits(d.kickMaxOffbeats) + " " + num(d.kickAvoidSnare ? 1 : 0) + " " + hexBits(d.pickupRate) + "\n";
  o += "variation " + d.variation + "\n";
  o += "feel " + d.feelSource + "\n";
  if (d.hasFillWeights) o += "fillWeights " + dl(std::vector<double>(d.fillWeights.begin(), d.fillWeights.end())) + "\n";
  else o += "fillWeights none\n";
  o += "fillStyle " + (d.hasFillStyle ? d.fillStyle : std::string("-")) + "\n";
  o += "backbeat " + il(d.backbeat) + "\n";
  std::string bits;
  for (char c : d.strong) bits += c ? '1' : '0';
  o += "strong " + bits + "\n";
  o += "pulse " + dl(d.pulse) + "\n";
  bits.clear();
  for (char c : d.offbeat8) bits += c ? '1' : '0';
  o += "offbeat8 " + bits + "\n";
  for (int v = 0; v < kNumVoices; v++) {
    const VoiceDna& x = d.voices[(size_t)v];
    if (!x.present) continue;
    o += std::string("voice ") + kVoiceNames[v] + "\n";
    o += " probs " + dl(x.probs) + "\n";
    o += " velMed " + dl(x.velMed) + "\n";
    o += " velSpread " + dl(x.velSpread) + "\n";
    o += " anchors " + il(x.anchors) + "\n";
    o += " energyMin " + hexBits(x.energyMin) + "\n";
    o += " timing " + hexBits(x.timMed) + " " + hexBits(x.timP10) + " " + hexBits(x.timP90) + "\n";
    o += " scales " + hexBits(x.swingScale) + " " + hexBits(x.ghostShare) + " " + hexBits(x.flamRate) + " " + hexBits(x.rollRate) + "\n";
    o += " rollTypes " + hexBits(x.rollR32) + " " + hexBits(x.rollR24) + " " + hexBits(x.rollR48) + " " + hexBits(x.rollR64) + "\n";
    static const char* ramps[] = {"flat", "up", "down", "mixed"};
    o += std::string(" ramp ") + ramps[x.rollRamp] + "\n";
    std::string cy;
    for (const Cycle& c : x.cycles) {
      if (!cy.empty()) cy += ";";
      if (c.intervals) cy += "i:" + (c.hasList ? joinWith(c.list.begin(), c.list.end(), ".", [](int g) { return num(g); }, "") : std::string("-"));
      else cy += "e:" + num(c.k) + "." + num(c.n) + "." + num(c.rot);
    }
    o += " cycles " + (cy.empty() ? std::string("-") : cy) + "\n";
    o += " cycleProb " + hexBits(x.cycleProb) + "\n";
    o += " hold " + (x.hasHold ? hexBits(x.holdScale) : std::string("-")) + "\n";
  }
  return o;
}

}  // namespace sensei
