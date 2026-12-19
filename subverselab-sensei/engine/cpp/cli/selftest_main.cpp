// sensei_selftest: invariants over every shipped style plus generation timing. Exit 0 = all checks passed.
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <string>
#include "sensei/sensei.h"
#include "sha256.h"

using namespace sensei;

namespace {
long checks = 0, failed = 0;
void check(bool ok, const std::string& what) {
  checks++;
  if (!ok) { failed++; if (failed <= 30) std::printf("FAIL: %s\n", what.c_str()); }
}
double nowSec() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

void checkPattern(const Pattern& p, const std::string& tag, int expectBars) {
  check(p.valid, tag + " valid");
  check(p.bars == expectBars, tag + " bars " + std::to_string(p.bars));
  check(!p.events.empty(), tag + " has events");
  int total = p.bars * p.barTicks;
  int prevTick = -1;
  bool sorted = true, inRange = true, velOk = true, durOk = true, stepOk = true, barOk = true;
  for (const Event& e : p.events) {
    if (e.tick < prevTick) sorted = false;
    prevTick = e.tick;
    if (e.tick < 0 || e.tick >= total) inRange = false;
    if (e.velocity < 1 || e.velocity > 127) velOk = false;
    if (e.durationTicks <= 0) durOk = false;
    if (e.step < 0 || e.step >= p.stepsPerBar) stepOk = false;
    if (e.bar < 0 || e.bar >= p.bars) barOk = false;
  }
  check(sorted, tag + " events sorted by tick");
  check(inRange, tag + " ticks inside the loop");
  check(velOk, tag + " velocity 1..127");
  check(durOk, tag + " duration > 0");
  check(stepOk, tag + " step inside the bar");
  check(barOk, tag + " bar inside the loop");
  MidiOptions mo;
  std::vector<uint8_t> mid = patternToMidi(p, mo);
  check(mid.size() > 30 && mid[0] == 'M' && mid[1] == 'T' && mid[2] == 'h' && mid[3] == 'd', tag + " MIDI header");
  check(mid.size() >= 3 && mid[mid.size() - 3] == 0xff && mid[mid.size() - 2] == 0x2f && mid[mid.size() - 1] == 0, tag + " MIDI end of track");
}
}  // namespace

int main() {
  const int bars[4] = {1, 2, 4, 8};
  const uint32_t seeds[3] = {1, 2, 0x4f7a21};
  double t8sum = 0, t8max = 0;
  int t8n = 0;
  double tAll = nowSec();
  for (int s = 0; s < styleCount(); s++) {
    const Dna dna = styleDna(s);
    std::string name = styleEntry(s).style;
    check(dna.valid, name + " dna valid");
    for (int bi = 0; bi < 4; bi++) {
      for (uint32_t seed : seeds) {
        GenerateOptions o;
        o.seed = seed;
        o.bars = bars[bi];
        double t0 = nowSec();
        Pattern a = generate(dna, o);
        double dt = nowSec() - t0;
        if (bars[bi] == 8) { t8sum += dt; t8max = std::max(t8max, dt); t8n++; }
        std::string tag = name + " seed " + std::to_string(seed) + " bars " + std::to_string(bars[bi]);
        checkPattern(a, tag, bars[bi]);
        Pattern b = generate(dna, o);
        check(canonPattern(a) == canonPattern(b), tag + " deterministic");
        // fill-only voices never in the groove layer except at fills/crash: crash must be kind f
        for (const Event& e : a.events) if (e.voice == CRASH) check(e.kind == 'f', tag + " crash kind");
        // lock: kick copied verbatim
        if (seed == 1 && bars[bi] == 4) {
          GenerateOptions l = o;
          l.seed = seed + 99;
          l.locks[KICK] = &a;
          Pattern c = generate(dna, l);
          std::vector<std::pair<int, int>> ka, kc;
          for (const Event& e : a.events) if (e.voice == KICK) ka.push_back({e.tick, e.velocity});
          for (const Event& e : c.events) if (e.voice == KICK) kc.push_back({e.tick, e.velocity});
          check(ka == kc, tag + " locked kick unchanged");
          // evolve: amount 0 = identical copy; locked rows unchanged
          EvolveOptions eo;
          eo.seed = 3; eo.amount = 0; eo.bar = 4;
          Pattern z = evolve(a, eo);
          check(z.events.size() == a.events.size(), tag + " evolve(0) keeps the events");
          eo.amount = 0.6; eo.locks[KICK] = true;
          Pattern ev = evolve(a, eo);
          std::vector<std::pair<int, int>> ke;
          for (const Event& e : ev.events) if (e.voice == KICK) ke.push_back({e.tick, e.velocity});
          check(ke == ka, tag + " evolve keeps locked kick");
          checkPattern(ev, tag + " evolved", bars[bi]);
        }
      }
    }
  }
  // tempo fit
  TempoFit f = tempoFit(75, 128, 175);
  check(f.factor == 2 && std::string(f.label) == "DOUBLE", "tempoFit 75 in 128..175 = DOUBLE");
  f = tempoFit(300, 90, 140);
  check(f.factor == 0.5 && std::string(f.label) == "HALF", "tempoFit 300 in 90..140 = HALF");
  f = tempoFit(100, 90, 140);
  check(f.factor == 1 && std::string(f.label) == "", "tempoFit inside = 1");
  // sha256 known answer
  check(sha256Hex("abc") == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad", "sha256 abc");
  // blends keep the invariants
  for (int s = 0; s + 1 < styleCount(); s++) {
    Dna d = sliderToDna(s + 0.4);
    GenerateOptions o;
    o.seed = 7; o.bars = 4;
    checkPattern(generate(d, o), std::string("slider ") + std::to_string(s) + ".4", 4);
  }
  // host tempo fit
  for (int s = 0; s < styleCount(); s += 5) {
    GenerateOptions o;
    o.seed = 7; o.bars = 4; o.hostBpm = 60;
    Pattern p = generate(styleDna(s), o);
    check(p.valid && p.meta.hasTempoFit && !p.events.empty(), std::string("host 60 ") + styleEntry(s).style);
  }
  std::printf("selftest: %ld checks, %ld failed\n", checks, failed);
  std::printf("timing: generate 8 bars (default controls, 24 candidates): mean %.2f ms, max %.2f ms over %d runs; whole selftest %.1f s\n", t8sum / t8n * 1000, t8max * 1000, t8n, nowSec() - tAll);
  return failed == 0 ? 0 : 1;
}
