// sensei_golden: replays golden/golden.txt (written by tools/write_golden.mjs from the JS engine) and compares bytes.
// usage: sensei_golden [golden.txt] [--verbose] [--case <id-prefix>] [--dump <case-id> <name>]
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iostream>
#include <map>
#include <sstream>
#include <string>
#include <vector>
#include "sensei/sensei.h"
#include "sha256.h"

using namespace sensei;

namespace {

std::vector<std::string> split(const std::string& s, char sep) {
  std::vector<std::string> out;
  std::string cur;
  for (char c : s) {
    if (c == sep) { out.push_back(cur); cur.clear(); } else cur += c;
  }
  out.push_back(cur);
  return out;
}

std::map<std::string, std::string> kv(const std::vector<std::string>& toks, size_t from) {
  std::map<std::string, std::string> m;
  for (size_t i = from; i < toks.size(); i++) {
    size_t eq = toks[i].find('=');
    if (eq == std::string::npos) continue;
    m[toks[i].substr(0, eq)] = toks[i].substr(eq + 1);
  }
  return m;
}

Dna resolveDna(const std::string& spec) {
  std::vector<std::string> p = split(spec, ':');
  if (p[0] == "style") return styleDna(styleIndex(p[1]));
  if (p[0] == "blend") return blendDna(styleDna(styleIndex(p[1])), styleDna(styleIndex(p[2])), std::strtod(p[3].c_str(), nullptr));
  if (p[0] == "slider") return sliderToDna(std::strtod(p[1].c_str(), nullptr));
  if (p[0] == "genre") return genreSliderToDna(std::atoi(p[1].c_str()), std::strtod(p[2].c_str(), nullptr));
  std::fprintf(stderr, "bad dna spec %s\n", spec.c_str());
  std::exit(2);
}

NoteMap parseMap(const std::string& s) {
  if (s == "gm") return noteMap(NOTEMAP_GM);
  if (s == "ableton") return noteMap(NOTEMAP_ABLETON);
  if (s == "fpc") return noteMap(NOTEMAP_FPC);
  NoteMap m;
  m.note.fill(-1);
  for (const std::string& e : split(s, ',')) {
    std::vector<std::string> kvp = split(e, ':');
    int v = voiceIndex(kvp[0]);
    if (v >= 0) m.note[(size_t)v] = std::atoi(kvp[1].c_str());
  }
  return m;
}

double num(const std::map<std::string, std::string>& m, const char* k, double dflt) {
  auto it = m.find(k);
  return it == m.end() ? dflt : std::strtod(it->second.c_str(), nullptr);
}

std::string bytesToString(const std::vector<uint8_t>& b) { return std::string(b.begin(), b.end()); }

std::string firstDiff(const std::string& a, const std::string& b) {
  std::istringstream x(a), y(b);
  std::string l1, l2;
  int n = 0;
  while (true) {
    bool g1 = (bool)std::getline(x, l1), g2 = (bool)std::getline(y, l2);
    n++;
    if (!g1 && !g2) return "identical";
    if (g1 != g2 || l1 != l2) return "line " + std::to_string(n) + "\n    C++: " + (g1 ? l1 : "<end>") + "\n    JS : " + (g2 ? l2 : "<end>");
  }
}

}  // namespace

int main(int argc, char** argv) {
  std::string path = "golden/golden.txt", only, dumpCase, dumpName;
  bool verbose = false;
  for (int i = 1; i < argc; i++) {
    std::string a = argv[i];
    if (a == "--verbose") verbose = true;
    else if (a == "--case" && i + 1 < argc) only = argv[++i];
    else if (a == "--dump" && i + 2 < argc) { dumpCase = argv[++i]; dumpName = argv[++i]; }
    else path = a;
  }
  std::ifstream in(path);
  if (!in) { std::fprintf(stderr, "cannot open %s\n", path.c_str()); return 2; }
  std::vector<std::string> lines;
  for (std::string l; std::getline(in, l);) lines.push_back(l);

  long cases = 0, casesOk = 0, casesBad = 0, expects = 0, expectsBad = 0, gens = 0, evolves = 0;
  long byKind[5] = {0, 0, 0, 0, 0}, byKindBad[5] = {0, 0, 0, 0, 0};  // pattern, midi, dna, tempo, full
  int printed = 0;
  auto t0 = std::chrono::steady_clock::now();
  size_t i = 0;
  while (i < lines.size()) {
    if (lines[i].compare(0, 5, "case ") != 0) { i++; continue; }
    std::string id = lines[i].substr(5);
    i++;
    size_t start = i;
    while (i < lines.size() && lines[i] != "end") i++;
    size_t endLine = i;
    i++;
    if (!only.empty() && id.compare(0, only.size(), only) != 0) continue;
    cases++;
    std::map<std::string, Pattern> env;
    bool bad = false;
    auto fail = [&](const std::string& what, const std::string& detail) {
      bad = true;
      expectsBad++;
      if (printed < 40 || verbose) { std::printf("MISMATCH %s: %s %s\n", id.c_str(), what.c_str(), detail.c_str()); printed++; }
    };
    for (size_t k = start; k < endLine; k++) {
      const std::string& line = lines[k];
      std::vector<std::string> t = split(line, ' ');
      const std::string& op = t[0];
      if (op == "gen") {
        auto m = kv(t, 2);
        std::string dnaSpec = m["dna"];
        Dna dna = resolveDna(dnaSpec);
        GenerateOptions o;
        o.seed = (uint32_t)num(m, "seed", 1);
        o.bars = (int)num(m, "bars", 4);
        o.density = num(m, "density", kUnset);
        o.complexity = num(m, "complexity", kUnset);
        o.swing = num(m, "swing", kUnset);
        o.humanize = num(m, "humanize", kUnset);
        o.fill = num(m, "fill", kUnset);
        o.energy = num(m, "energy", kUnset);
        o.bpm = num(m, "bpm", 0);
        o.hostBpm = num(m, "hostBpm", 0);
        o.mutateAmount = num(m, "mutateAmount", kUnset);
        if (m.count("cands")) { o.hasCandidates = true; o.candidates = (int)num(m, "cands", 24); }
        if (m.count("avoid")) o.avoidFills = split(m["avoid"], ',');
        for (auto& e : m) {
          if (e.first.compare(0, 5, "lock.") == 0) { int v = voiceIndex(e.first.substr(5)); if (v >= 0) o.locks[(size_t)v] = &env.at(e.second); }
        }
        if (m.count("mutateFrom")) o.mutateFrom = &env.at(m["mutateFrom"]);
        env[t[1]] = generate(dna, o);
        gens++;
      } else if (op == "evolve") {
        auto m = kv(t, 2);
        EvolveOptions o;
        o.seed = (uint32_t)num(m, "seed", 1);
        o.amount = num(m, "amount", kUnset);
        o.bar = (int)num(m, "bar", 0);
        if (m.count("locks")) for (const std::string& v : split(m["locks"], ',')) { int vi = voiceIndex(v); if (vi >= 0) o.locks[(size_t)vi] = true; }
        Dna dna;
        if (m.count("dna")) { dna = resolveDna(m["dna"]); o.dna = &dna; }
        env[t[1]] = evolve(env.at(m["from"]), o);
        evolves++;
      } else if (op == "expect") {
        expects++; byKind[0]++;
        std::string got = sha256Hex(canonPattern(env.at(t[1])));
        if (!dumpCase.empty() && id == dumpCase && t[1] == dumpName) std::printf("%s", canonPattern(env.at(t[1])).c_str());
        if (got != t[2]) { byKindBad[0]++; fail("pattern " + t[1], "sha " + got.substr(0, 12) + " != " + t[2].substr(0, 12)); }
      } else if (op == "expectfull") {
        expects++; byKind[4]++;
        int n = std::atoi(t[2].c_str());
        std::string want;
        for (int j = 0; j < n; j++) want += lines[++k] + "\n";
        std::string got = canonPattern(env.at(t[1]));
        if (!dumpCase.empty() && id == dumpCase && t[1] == dumpName) std::printf("%s", got.c_str());
        if (got != want) { byKindBad[4]++; fail("pattern " + t[1], "full text differs at " + firstDiff(got, want)); }
      } else if (op == "expectdna") {
        expects++; byKind[2]++;
        std::string got = sha256Hex(canonDna(resolveDna(t[1])));
        if (got != t[2]) { byKindBad[2]++; fail("dna " + t[1], "sha differs"); }
      } else if (op == "expectmidi") {
        expects++; byKind[1]++;
        auto m = kv(t, 2);
        MidiOptions mo;
        mo.map = parseMap(m["map"]);
        mo.bpm = num(m, "bpm", 0);
        if (m.count("name")) mo.name = m["name"];
        std::string got = sha256Hex(bytesToString(patternToMidi(env.at(t[1]), mo)));
        if (got != t.back()) { byKindBad[1]++; fail("midi " + t[1], "sha differs"); }
      } else if (op == "expecttempo") {
        expects++; byKind[3]++;
        auto m = kv(t, 1);
        TempoFit r = tempoFit(num(m, "bpm", 0), num(m, "min", 0), num(m, "max", 0));
        std::string label = r.label[0] ? r.label : "-";
        char buf[64];
        std::snprintf(buf, sizeof buf, "%g", r.factor);
        if (std::string(buf) != m["factor"] || label != m["label"]) { byKindBad[3]++; fail("tempoFit", line); }
      }
    }
    if (bad) casesBad++; else casesOk++;
    if (cases % 2000 == 0) { std::fprintf(stderr, "progress: %ld cases, %ld mismatching\n", cases, casesBad); }
  }
  double secs = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
  std::printf("golden: cases %ld identical %ld different %ld | expectations %ld (pattern %ld/%ld bad, full-text %ld/%ld, midi %ld/%ld, dna %ld/%ld, tempoFit %ld/%ld) | %ld generate + %ld evolve calls in %.1f s\n",
              cases, casesOk, casesBad, expects, byKindBad[0], byKind[0], byKindBad[4], byKind[4], byKindBad[1], byKind[1], byKindBad[2], byKind[2], byKindBad[3], byKind[3], gens, evolves, secs);
  return casesBad == 0 ? 0 : 1;
}
