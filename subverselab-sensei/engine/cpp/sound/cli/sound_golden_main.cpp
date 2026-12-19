// sensei_sound_golden: replays golden/sound_golden.txt (written by tools/write_sound_golden.mjs from the real JS modules) against the C++ sound system.
// usage: sensei_sound_golden <bank.txt> <sound_golden.txt> [--verbose]      exit 0 = every case identical
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <vector>
#include "sensei/sound.h"
#include "../../cli/sha256.h"

using namespace sensei::sound;

namespace {
std::vector<std::string> split(const std::string& s, char sep) {
  std::vector<std::string> out; std::string cur;
  for (char c : s) { if (c == sep) { out.push_back(cur); cur.clear(); } else cur += c; }
  out.push_back(cur); return out;
}
std::string readFile(const char* p) { std::ifstream f(p, std::ios::binary); std::stringstream ss; ss << f.rdbuf(); return ss.str(); }
std::string hexBits(double x) { if (x == 0) x = 0; uint64_t u; std::memcpy(&u, &x, 8); char b[20]; std::snprintf(b, sizeof b, "%016llx", (unsigned long long) u); return b; }
double fromBits(const std::string& h) { uint64_t u = std::strtoull(h.c_str(), nullptr, 16); double x; std::memcpy(&x, &u, 8); return x; }
std::string hexList(const std::vector<double>& a) { std::string s; for (size_t i = 0; i < a.size(); ++i) { if (i) s += ','; s += hexBits(a[i]); } return s; }
std::string dec(std::string s) { for (auto& c : s) if (c == '~') c = ' '; return s; }
std::string enc(std::string s) { for (auto& c : s) if (c == ' ') c = '~'; return s; }
std::map<std::string, std::string> kv(const std::vector<std::string>& t, size_t from, size_t to) {
  std::map<std::string, std::string> m;
  for (size_t i = from; i < to; ++i) { const size_t e = t[i].find('='); if (e != std::string::npos) m[t[i].substr(0, e)] = t[i].substr(e + 1); }
  return m;
}
std::vector<int> ids(const std::string& s) { std::vector<int> v; if (s == "-") return v; for (auto& x : split(s, ',')) v.push_back(std::atoi(x.c_str())); return v; }
std::string joinIds(const std::vector<int>& v, char sep = ',') { if (v.empty()) return "-"; std::string s; for (size_t i = 0; i < v.size(); ++i) { if (i) s += sep; s += std::to_string(v[i]); } return s; }

struct Stats { int total = 0, same = 0; };
std::map<std::string, Stats> stats;
int verboseShown = 0; bool verbose = false;
void report(const std::string& kind, bool ok, const std::string& line, const std::string& got) {
  auto& s = stats[kind]; ++s.total; if (ok) ++s.same;
  if (!ok && verboseShown < 12) { ++verboseShown; std::printf("DIFF %s\n  golden: %s\n  c++   : %s\n", kind.c_str(), line.substr(0, 700).c_str(), got.substr(0, 700).c_str()); }
}
std::string serial(const Bank& b, const State& s) {
  auto V = [](int v) { return std::string(kVoiceNames[v]); };
  std::string kit, hist, any, bor, locks;
  for (int v = 0; v < kVoices; ++v) {
    if (v) { kit += ','; hist += ','; }
    kit += s.kit[(size_t) v] < 0 ? "-" : std::to_string(s.kit[(size_t) v]);
    hist += joinIds(s.hist[(size_t) v], '|');
    if (s.anyV[(size_t) v]) any += (any.empty() ? "" : ",") + V(v);
    if (s.borrowed[(size_t) v]) bor += (bor.empty() ? "" : ",") + V(v);
  }
  for (int r = 0; r < kRows; ++r) locks += s.sLock[(size_t) r] ? '1' : '0';
  return "st src=" + std::to_string(s.src) + " srchist=" + joinIds(s.srcHist) + " lock=" + (s.srcLock ? "1" : "0") + " type=" + (s.type < 0 ? "ANY" : enc(b.typeNames()[(size_t) s.type])) +
         " style=" + b.styles()[(size_t) s.style].key + " sseed=" + std::to_string(s.sseed) + " kit=" + kit + " hist=" + hist + " any=" + (any.empty() ? "-" : any) + " borrowed=" + (bor.empty() ? "-" : bor) + " locks=" + locks;
}
}  // namespace

int main(int argc, char** argv) {
  if (argc < 3) { std::fprintf(stderr, "usage: sensei_sound_golden <bank.txt> <sound_golden.txt> [--verbose]\n"); return 2; }
  for (int i = 3; i < argc; ++i) if (!std::strcmp(argv[i], "--verbose")) verbose = true;
  const std::string bankTxt = readFile(argv[1]);
  Bank b; std::string err;
  if (!b.load(bankTxt, &err)) { std::fprintf(stderr, "bank load failed: %s\n", err.c_str()); return 2; }
  std::ifstream gf(argv[2]); if (!gf) { std::fprintf(stderr, "no golden file\n"); return 2; }
  std::printf("bank: %zu sounds, %zu sources (%zu shown), %zu styles, %zu types\n", b.sounds().size(), b.sources().size(), b.visible().size(), b.styles().size(), b.typeNames().size());
  double maxFitDiff = 0; long fitExact = 0, fitCells = 0;
  State S; std::string line; bool inSess = false; std::string pendingOp;
  while (std::getline(gf, line)) {
    if (line.empty()) continue;
    const auto t = split(line, ' ');
    const std::string& k = t[0];
    size_t arrow = 0; for (size_t i = 0; i < t.size(); ++i) if (t[i] == "=>") { arrow = i; break; }
    if (k == "bankhash") { const bool ok = sha256Hex(bankTxt) == t[1]; report("bankhash", ok, line, sha256Hex(bankTxt)); }
    else if (k == "fit") {
      const auto a = kv(t, 1, arrow); const int st = b.styleIndex(a.at("style"));
      const auto exp = split(t[arrow + 1], ','); const auto& row = b.fitRow(st);
      bool ok = exp.size() == row.size();
      for (size_t i = 0; ok && i < exp.size(); ++i) { ++fitCells; const std::string h = hexBits(row[i]); if (h == exp[i]) ++fitExact; else { ok = false; maxFitDiff = std::max(maxFitDiff, std::fabs(fromBits(exp[i]) - row[i])); } }
      report("fit", ok, line, hexList(row));
    }
    else if (k == "fitsnow") {
      const auto a = kv(t, 1, arrow); const std::string tn = dec(a.at("type"));
      const auto v = b.fitsNow(b.styleIndex(a.at("style")), tn == "ANY" ? -1 : b.typeIndex(tn));
      const std::string h = sha256Hex(hexList(v)); report("fitsnow", h == t[arrow + 1], line, h);
    }
    else if (k == "src") {
      const auto a = kv(t, 1, arrow); State s; s.style = b.styleIndex(a.at("style")); const std::string tn = dec(a.at("type")); s.type = tn == "ANY" ? -1 : b.typeIndex(tn);
      s.srcHist = ids(a.at("hist")); const int i = b.rollSrc(s, (uint32_t) std::strtoull(a.at("seed").c_str(), nullptr, 10));
      const std::string got = std::to_string(i) + " " + joinIds(s.srcHist); report("src", got == t[arrow + 1] + " " + t[arrow + 2], line, got);
    }
    else if (k == "roll") {
      const auto a = kv(t, 1, arrow); const int st = b.styleIndex(a.at("style")), src = std::atoi(a.at("src").c_str());
      const std::string tn = dec(a.at("type")); const int type = tn == "ANY" ? -1 : b.typeIndex(tn);
      std::array<int, kVoices> locks; locks.fill(-1);
      if (a.at("locks") != "-") for (auto& x : split(a.at("locks"), ',')) { const size_t c = x.find(':'); for (int v = 0; v < kVoices; ++v) if (x.substr(0, c) == kVoiceNames[v]) locks[(size_t) v] = std::atoi(x.c_str() + c + 1); }
      std::array<std::vector<int>, kVoices> hist;
      if (a.at("hist") != "-") for (auto& x : split(a.at("hist"), ';')) { const size_t c = x.find(':'); for (int v = 0; v < kVoices; ++v) if (x.substr(0, c) == kVoiceNames[v]) for (auto& y : split(x.substr(c + 1), '|')) hist[(size_t) v].push_back(std::atoi(y.c_str())); }
      const auto fall = b.borrowFall(src, st); std::array<std::vector<int>, kVoices> P, F; std::array<bool, kVoices> anyV;
      b.typedPools(type, b.sources()[(size_t) src].pools, fall, P, F, anyV);
      const auto res = b.rollKit(st, P, F, (uint32_t) std::strtoull(a.at("seed").c_str(), nullptr, 10), b.sources()[(size_t) src].id, locks, hist);
      std::string kit, bor, any;
      for (int v = 0; v < kVoices; ++v) { kit += (v ? "," : "") + (res.kit[(size_t) v] < 0 ? std::string("-") : std::to_string(res.kit[(size_t) v])); if (res.borrowed[(size_t) v]) bor += (bor.empty() ? "" : ",") + std::string(kVoiceNames[v]); if (anyV[(size_t) v]) any += (any.empty() ? "" : ",") + std::string(kVoiceNames[v]); }
      const std::string got = "kit=" + kit + " borrowed=" + (bor.empty() ? "-" : bor) + " any=" + (any.empty() ? "-" : any) + " score=" + hexBits(res.score) + " scores=" + sha256Hex(hexList(res.scores));
      std::string exp; for (size_t i = arrow + 1; i < t.size(); ++i) exp += (i > arrow + 1 ? " " : "") + t[i];
      report("roll", got == exp, line, got);
    }
    else if (k == "fall") {
      const auto a = kv(t, 1, arrow); const auto f = b.borrowFall(std::atoi(a.at("src").c_str()), b.styleIndex(a.at("style")));
      std::string s; for (int v = 0; v < kVoices; ++v) { if (v) s += ';'; s += std::string(kVoiceNames[v]) + ":" + (f[(size_t) v].empty() ? "" : joinIds(f[(size_t) v])); }
      const std::string h = sha256Hex(s); report("fall", h == t[arrow + 1], line, h);
    }
    else if (k == "gain") {
      std::vector<double> g; for (size_t i = 0; i < b.sounds().size(); ++i) g.push_back(b.gainDb(b.sounds()[i].voice, (int) i));
      const std::string h = sha256Hex(hexList(g)); report("gain", h == t[arrow + 1], line, h);
    }
    else if (k == "sess") {
      const auto a = kv(t, 1, t.size()); S = State(); S.style = b.styleIndex(a.at("style")); S.sseed = (uint32_t) std::strtoull(a.at("sseed").c_str(), nullptr, 10); inSess = true; stats["session"].total++;
    }
    else if (k == "op") {
      const auto a = kv(t, 2, t.size()); const std::string& o = t[1];
      const uint32_t seed = a.count("seed") ? (uint32_t) std::strtoull(a.at("seed").c_str(), nullptr, 10) : 0;
      if (o == "gen") b.opGenerate(S, seed);
      else if (o == "sounds") b.opSounds(S, seed);
      else if (o == "type") { const std::string tn = dec(a.at("t")); b.opSetType(S, tn == "ANY" ? -1 : b.typeIndex(tn)); }
      else if (o == "style") b.opSetStyle(S, b.styleIndex(a.at("k")));
      else if (o == "pick") b.opPickSource(S, std::atoi(a.at("i").c_str()), seed);
      else if (o == "lock") S.sLock[(size_t) std::atoi(a.at("row").c_str())] = a.at("on") == "1";
      else if (o == "unlocksrc") S.srcLock = false;
      else if (o == "step") { for (int v = 0; v < kVoices; ++v) if (a.at("v") == kVoiceNames[v]) b.stepSound(S, v, std::atoi(a.at("dir").c_str())); }
    }
    else if (k == "st") { const std::string got = serial(b, S); report("session-state", got == line, line, got); }
    else if (k == "endsess") { inSess = false; ++stats["session"].same; }
  }
  (void) inSess;
  // a session counts as identical when all its states were (tracked via session-state totals): report both
  int total = 0, same = 0;
  std::printf("\n%-14s %8s %10s %10s\n", "kind", "cases", "identical", "different");
  for (const auto& kvp : stats) { if (kvp.first == "session") continue; std::printf("%-14s %8d %10d %10d\n", kvp.first.c_str(), kvp.second.total, kvp.second.same, kvp.second.total - kvp.second.same); total += kvp.second.total; same += kvp.second.same; }
  std::printf("%-14s %8d %10d %10d\n", "TOTAL", total, same, total - same);
  std::printf("fit table: %ld / %ld cells bit-identical, max abs diff of the others %.3g\n", fitExact, fitCells, maxFitDiff);
  return total == same ? 0 : 1;
}
