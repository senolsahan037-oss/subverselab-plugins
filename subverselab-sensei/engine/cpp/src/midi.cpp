// engine/midi.js: pattern -> Standard MIDI File (type 0, 960 PPQ, channel 10).
#include <algorithm>
#include "internal.h"

namespace sensei {

NoteMap noteMap(NoteMapId id) {
  NoteMap m;
  m.note.fill(-1);
  auto set = [&](std::initializer_list<std::pair<int, int>> l) { for (auto& p : l) m.note[(size_t)p.first] = p.second; };
  if (id == NOTEMAP_GM) {
    set({{KICK, 36}, {RIM, 37}, {SNARE, 38}, {CLAP, 39}, {TOM_LOW, 45}, {HAT_CLOSED, 42}, {HAT_OPEN, 46}, {TOM_MID, 47},
         {TOM_HIGH, 50}, {CRASH, 49}, {RIDE, 51}, {PERC, 75}, {SHAKER, 70}});
  } else if (id == NOTEMAP_ABLETON) {
    set({{KICK, 36}, {RIM, 37}, {SNARE, 38}, {CLAP, 39}, {PERC, 40}, {TOM_LOW, 41}, {HAT_CLOSED, 42}, {SHAKER, 43},
         {TOM_MID, 45}, {HAT_OPEN, 46}, {TOM_HIGH, 48}, {CRASH, 49}, {RIDE, 51}});
  } else {
    set({{KICK, 36}, {RIM, 37}, {SNARE, 38}, {CLAP, 39}, {TOM_LOW, 41}, {HAT_CLOSED, 42}, {TOM_MID, 45}, {HAT_OPEN, 46},
         {TOM_HIGH, 48}, {CRASH, 49}, {RIDE, 51}, {PERC, 56}, {SHAKER, 70}});
  }
  return m;
}

namespace {
void vlq(unsigned n, std::vector<uint8_t>& out) {
  std::vector<uint8_t> bytes;
  bytes.push_back((uint8_t)(n & 0x7f));
  n >>= 7;
  while (n > 0) { bytes.push_back((uint8_t)((n & 0x7f) | 0x80)); n >>= 7; }
  for (size_t i = bytes.size(); i-- > 0;) out.push_back(bytes[i]);
}
void u32(uint32_t n, std::vector<uint8_t>& out) { out.push_back((uint8_t)(n >> 24)); out.push_back((uint8_t)(n >> 16)); out.push_back((uint8_t)(n >> 8)); out.push_back((uint8_t)n); }
void u16(uint32_t n, std::vector<uint8_t>& out) { out.push_back((uint8_t)(n >> 8)); out.push_back((uint8_t)n); }
struct Note { int pitch, on, off, vel; };
struct Msg { int t, order; uint8_t b0, b1, b2; };
}  // namespace

std::vector<uint8_t> patternToMidi(const Pattern& pattern, const MidiOptions& opts) {
  NoteMap base = noteMap(NOTEMAP_GM);
  double bpm = opts.bpm != 0 ? opts.bpm : pattern.meta.bpm != 0 ? pattern.meta.bpm : 120;
  int ppq = pattern.ppq ? pattern.ppq : 960;
  int total = pattern.bars * pattern.barTicks;
  const int ch = 9;
  std::vector<Note> notes;
  for (const Event& e : pattern.events) {
    int pitch = opts.map.note[(size_t)e.voice] >= 0 ? opts.map.note[(size_t)e.voice] : base.note[(size_t)e.voice];
    notes.push_back({pitch, e.tick, e.tick + e.durationTicks, e.velocity});
  }
  std::stable_sort(notes.begin(), notes.end(), [](const Note& a, const Note& b) { return a.on != b.on ? a.on < b.on : a.pitch < b.pitch; });
  for (size_t i = 0; i < notes.size(); i++) {
    for (size_t j = i + 1; j < notes.size(); j++) {
      if (notes[j].pitch == notes[i].pitch && notes[j].on > notes[i].on) {
        if (notes[i].off > notes[j].on) notes[i].off = notes[j].on;
        break;
      }
    }
    if (notes[i].off > total) notes[i].off = total;
    if (notes[i].off <= notes[i].on) notes[i].off = notes[i].on + 1;
  }
  std::vector<Msg> msgs;
  for (const Note& n : notes) {
    msgs.push_back({n.on, 1, (uint8_t)(0x90 | ch), (uint8_t)n.pitch, (uint8_t)n.vel});
    msgs.push_back({n.off, 0, (uint8_t)(0x80 | ch), (uint8_t)n.pitch, 0});
  }
  std::stable_sort(msgs.begin(), msgs.end(), [](const Msg& a, const Msg& b) { return a.t != b.t ? a.t < b.t : a.order < b.order; });

  std::vector<uint8_t> tr;
  std::string name = !opts.name.empty() ? opts.name : !pattern.meta.style.empty() ? pattern.meta.style : "SENSEI";
  if (name.size() > 60) name.resize(60);
  tr.push_back(0); tr.push_back(0xff); tr.push_back(0x03); tr.push_back((uint8_t)name.size());
  for (char c : name) tr.push_back((uint8_t)(c & 0x7f));
  unsigned mpq = (unsigned)roundInt(60000000.0 / bpm);
  tr.push_back(0); tr.push_back(0xff); tr.push_back(0x51); tr.push_back(3);
  tr.push_back((uint8_t)((mpq >> 16) & 255)); tr.push_back((uint8_t)((mpq >> 8) & 255)); tr.push_back((uint8_t)(mpq & 255));
  int num = pattern.meter.num ? pattern.meter.num : 4, den = pattern.meter.den ? pattern.meter.den : 4;
  int dd = den == 8 ? 3 : den == 2 ? 1 : den == 16 ? 4 : 2;
  tr.push_back(0); tr.push_back(0xff); tr.push_back(0x58); tr.push_back(4);
  tr.push_back((uint8_t)num); tr.push_back((uint8_t)dd); tr.push_back(den == 8 ? 12 : 24); tr.push_back(8);
  int last = 0;
  for (const Msg& m : msgs) {
    vlq((unsigned)(m.t - last), tr);
    last = m.t;
    tr.push_back(m.b0); tr.push_back(m.b1); tr.push_back(m.b2);
  }
  vlq((unsigned)(total - last), tr);
  tr.push_back(0xff); tr.push_back(0x2f); tr.push_back(0);

  std::vector<uint8_t> out;
  out.push_back(0x4d); out.push_back(0x54); out.push_back(0x68); out.push_back(0x64);
  u32(6, out); u16(0, out); u16(1, out); u16((uint32_t)ppq, out);
  out.push_back(0x4d); out.push_back(0x54); out.push_back(0x72); out.push_back(0x6b);
  u32((uint32_t)tr.size(), out);
  for (uint8_t b : tr) out.push_back(b);
  return out;
}

}  // namespace sensei
