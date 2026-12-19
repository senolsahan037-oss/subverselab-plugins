#pragma once
#include <cmath>
#include <string>
#include "sensei/sensei.h"
#include "rng.h"

namespace sensei {

// JS number helpers (all on doubles, like the JS engine)
inline double c01(double x) { return x < 0 ? 0 : x > 1 ? 1 : x; }
inline double lerp(double a, double b, double t) { return a + (b - a) * t; }
inline double floorInt(double x) { return std::floor(x); }
inline double roundInt(double x) { return std::floor(x + 0.5); }  // JS Math.round semantics are NOT std::round
inline double clampI(double x, double a, double b) { return x < a ? a : x > b ? b : x; }
inline double jsmod(double a, double b) { return std::fmod(a, b); }  // JS % on doubles (sign of the dividend)

// Fill weights by style name (FILL_WEIGHTS with aliases); unknown style = the empty "default" row.
struct WeightSet { bool has[kNumFillTypes]; double w[kNumFillTypes]; };
WeightSet fillWeightsFor(const std::string& style);

// planFill (fills.cpp)
struct FillEvent { int voice; int pos; int vel; int maxDur; };
struct FillPlan {
  std::string type;
  int zoneStep = 0;
  int len = 0;
  std::array<bool, kNumVoices> clear{};
  std::vector<int> cuts;
  bool crash = true;
  std::vector<FillEvent> events;
  bool hasTemplate = false;
  std::string templateId;
};
struct FillParams {
  int S;
  int barTicks;
  double beatSteps, beatTicks;
  bool odd;
  std::string style;
  const WeightSet* weights;  // dna.fillWeights, or null
  std::array<bool, kNumVoices> hasVoice;
  std::vector<int> bbv;   // backbeat voices
  std::vector<int> bbs;   // backbeat steps
  double level, complexity;
  bool sizeMid;
  Rng* rng;
  std::vector<std::string> avoid;
};
bool planFill(const FillParams& p, FillPlan* out);

}  // namespace sensei
