// Plain-data tables written by tools/gen_data.mjs into generated/sensei_data.cpp.
#pragma once
namespace sensei {
namespace data {

struct CycleData { int intervals, k, n, rot, hasList, listOff, listN; };
struct VoiceData {
  int present, n, probsOff, velMedOff, velSpreadOff, anchorsOff, nAnchors;
  double energyMin, tmed, tp10, tp90, swingScale, ghostShare, flamRate, rollRate, r32, r24, r48, r64;
  int ramp, cyclesOff, nCycles;
  double cycleProb;
};
struct StyleData {
  const char* name; const char* genre; const char* displayName;
  int live, S, barTicks, cellBars, hasMeter, mnum, mden, groupsOff, nGroups;
  double tmin, tmax, tdef, swing, swing8, kickMaxOffbeats;
  int kickAvoidSnare;
  double pickupRate;
  const char* variation; const char* feelSource;
  int voicesOff;
};
struct GenreData { const char* name; int firstStyle; int nStyles; };
struct WeightRow { const char* style; int mask; double w[23]; };
struct TemplateEv { int voice, tick, vel; };
struct TemplateData { const char* id; const char* style; const char* kind; int evOff, nEv; };

struct Tables {
  const double* D; const int* I; const CycleData* cycles; const VoiceData* voices;
  const StyleData* styles; int nStyles;
  const GenreData* genres; int nGenres;
  const WeightRow* weights; int nWeights;
  const TemplateEv* tevs; const TemplateData* templates; int nTemplates;
  const char* const* fillTypeNames; int nFillTypes;
};
const Tables& tables();

}  // namespace data
}  // namespace sensei
