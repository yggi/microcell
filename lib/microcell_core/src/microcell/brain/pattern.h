#pragma once
// A pattern: one track's steps, kept apart from any set so it can be loaded into another track, another
// set (fifth keeps them on its card, /patterns/<name>.json), and the few the firmware brings along
// (presetPatterns: four on the floor, a bassline, a chord pad, an arpeggio, a melody). Its steps are a
// set's (set.h writes and reads them alike); its length and rate come with it.
//
//   {"format":"microcell-pattern","version":1,"name":"...","drums":false,"length":16,"rate":2,
//    "steps":[{"i":0,"on":true,"notes":[[48,100]],"gate":50}, ...]}
//
// Pure: the native tests include it; the brain side is set_io.h.
#include <cstdint>
#include <initializer_list>
#include <string>
#include <vector>

#include "set.h"

namespace mc {
namespace brain {

static constexpr int PATTERN_FORMAT_VERSION = 1;

struct Pattern {
  std::string name;
  bool drums = false;   // made on a drum track (its notes the GM drums)
  uint8_t length = 16;  // 1 to 32 steps
  uint8_t rate = 2;     // the track's rate (Sequencer::DIV_NAMES: 1/16)
  std::vector<SetStep> steps;
  std::vector<SetLane> lanes;  // a song's clip alone has any (song.h): the pattern library leaves a track's lanes be

  // how many steps play
  int playing() const {
    int n = 0;
    for (const auto& s : steps) n += s.active;
    return n;
  }
};

inline std::string writePattern(const Pattern& p) {
  using namespace setdetail;
  std::string out;
  out += "{\"format\":\"microcell-pattern\",\"version\":";
  out += std::to_string(PATTERN_FORMAT_VERSION);
  out += ",\"name\":";
  esc(out, p.name);
  out += p.drums ? ",\"drums\":true" : ",\"drums\":false";
  field(out, "length", p.length);
  field(out, "rate", p.rate);
  out += ",\n\"steps\":[";
  writeSteps(out, p.steps);
  out += ']';
  if (!p.lanes.empty()) {
    out += ",\n\"lanes\":[";
    writeLanes(out, p.lanes);
    out += ']';
  }
  out += "}\n";
  return out;
}

inline bool readPattern(const std::string& text, Pattern& p, std::string& err) {
  using namespace setdetail;
  namespace json = mc::ui::json;
  json::Value v;
  json::Reader r;
  if (!r.parse(text, v)) {
    err = r.error;
    return false;
  }
  if (!v.isObject() || v["format"].str() != "microcell-pattern") {
    err = "not a microcell pattern";
    return false;
  }
  if (v["version"].num(0) > PATTERN_FORMAT_VERSION) {
    err = "a pattern from a newer firmware";
    return false;
  }
  p = Pattern{};
  p.name = v["name"].str();
  p.drums = v["drums"].flag();
  p.length = u8(v["length"], 16, 1, SET_STEPS);
  p.rate = u8(v["rate"], 2, 0, 5);
  readSteps(v["steps"], p.steps);
  readLanes(v["lanes"], p.lanes);
  return true;
}

namespace patterndetail {

// A step playing `notes` (up to four, 0 ends them) at `vel`, its gate and tie.
inline SetStep step(uint8_t i, std::initializer_list<uint8_t> notes, uint8_t vel = 100, uint8_t gate = 75, uint8_t tie = 1) {
  SetStep s;
  s.index = i;
  s.active = true;
  for (uint8_t n : notes) {
    if (s.noteCount >= SET_STEP_NOTES) break;
    s.notes[s.noteCount] = n;
    s.vels[s.noteCount] = vel;
    ++s.noteCount;
  }
  s.gatePct = gate;
  s.tieSteps = tie;
  return s;
}

}  // namespace patterndetail

// The patterns the firmware brings, in C minor where they have a key (the track's transposing and
// scale lock move them like any other notes).
inline std::vector<Pattern> presetPatterns() {
  using patterndetail::step;
  std::vector<Pattern> out;
  {
    // the kick on every beat, the closed hat between, a clap on two and four (GM drums)
    Pattern p;
    p.name = "Four on the floor";
    p.drums = true;
    for (uint8_t i = 0; i < 16; ++i) {
      std::vector<uint8_t> n;
      if (i % 4 == 0) n.push_back(36);
      if (i % 4 == 2) n.push_back(42);
      if (i == 4 || i == 12) n.push_back(39);
      if (n.empty()) continue;
      SetStep s = step(i, {}, 110);
      for (uint8_t k : n) {
        s.notes[s.noteCount] = k;
        s.vels[s.noteCount] = k == 42 ? 80 : 110;
        ++s.noteCount;
      }
      p.steps.push_back(s);
    }
    out.push_back(p);
  }
  {
    Pattern p;
    p.name = "Bassline";
    const uint8_t at[] = {0, 2, 3, 6, 8, 10, 11, 14};
    const uint8_t notes[] = {36, 36, 48, 36, 39, 36, 43, 46};
    for (int k = 0; k < 8; ++k) p.steps.push_back(step(at[k], {notes[k]}, k % 2 ? 90 : 110, 50));
    out.push_back(p);
  }
  {
    // C minor, then A flat major, each held over eight steps
    Pattern p;
    p.name = "Chord pad";
    p.steps.push_back(step(0, {60, 63, 67}, 90, 85, 8));
    p.steps.push_back(step(8, {56, 60, 63}, 90, 85, 8));
    out.push_back(p);
  }
  {
    Pattern p;
    p.name = "Arpeggio";
    const uint8_t notes[] = {60, 63, 67, 72, 67, 63, 60, 63, 67, 72, 75, 72, 67, 63, 60, 55};
    for (uint8_t i = 0; i < 16; ++i) p.steps.push_back(step(i, {notes[i]}, i % 4 ? 85 : 110, 60));
    out.push_back(p);
  }
  {
    Pattern p;
    p.name = "Melody";
    p.steps.push_back(step(0, {67}, 105, 85, 2));
    p.steps.push_back(step(3, {65}, 90, 70));
    p.steps.push_back(step(4, {63}, 100, 70));
    p.steps.push_back(step(6, {62}, 90, 70));
    p.steps.push_back(step(8, {60}, 110, 85, 3));
    p.steps.push_back(step(12, {62}, 90, 70));
    p.steps.push_back(step(14, {63}, 95, 100));
    out.push_back(p);
  }
  return out;
}

}  // namespace brain
}  // namespace mc
