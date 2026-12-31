#pragma once
// A set: what the brain plays, saved as one JSON file (fifth keeps them on its card, /sets/<name>.json)
// that cell-universe's library can read without the firmware. The controls by their manifest id, so a
// set outlives NRPN renumbering it never sees; the eight tracks' steps and Euclid lanes, which no
// control holds. Left out: what is the rig's and not the music's (the L6max's channel, which ports the
// gear sits on), what is the moment's (play, record) and triggers. Reading is forgiving: an unknown id
// or a missing field keeps the default, so a set from an older firmware still loads.
//
//   {"format":"microcell-set","version":1,"device":"fifth","firmware":"0.0.0-next.2","name":"...",
//    "saved":"2026-12-15T06:12:00",
//    "controls":{"clock.bpm":120,"t1.length":16,...},
//    "tracks":[{"steps":[{"i":0,"on":true,"notes":[[60,100]],"vel":100,"gate":75,...}],
//               "lanes":[{"i":0,"steps":16,"pulses":5,...}]}, ... eight ...]}
//
// A step lists only what differs from a new step; a track lists only steps that play, hold notes or
// hold locks, and only lanes in use. Pure: the native tests include it (test/test_set); the brain side
// is set_io.h.
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include <microcell/controls.h>
#include <microcell/seq/euclid.h>
#include <microcell/ui/json.h>

namespace mc {
namespace brain {

static constexpr int SET_FORMAT_VERSION = 1;
static constexpr uint8_t SET_TRACKS = 8, SET_STEPS = 32, SET_STEP_NOTES = 16, SET_LANES = 16;

struct SetStep {
  uint8_t index = 0;
  bool active = false;
  int8_t pitchOff = 0;
  uint8_t vel = 100, gatePct = 75, tieSteps = 1, prob = 100;
  uint8_t cutLock = 0xFF, resLock = 0xFF, fxLock = 0xFF;  // 0xFF: no lock
  uint8_t ratchet = 1;
  uint8_t noteCount = 0;
  uint8_t notes[SET_STEP_NOTES] = {};
  uint8_t vels[SET_STEP_NOTES] = {};

  bool worthKeeping() const {
    const SetStep d;
    return active || noteCount || pitchOff != d.pitchOff || vel != d.vel || gatePct != d.gatePct || tieSteps != d.tieSteps ||
           prob != d.prob || cutLock != d.cutLock || resLock != d.resLock || fxLock != d.fxLock || ratchet != d.ratchet;
  }
};

struct SetLane {
  uint8_t index = 0;
  mc::seq::EuclidLane lane;  // its settings; the runtime fields are not saved
};

struct SetTrack {
  std::vector<SetStep> steps;
  std::vector<SetLane> lanes;
};

// A touch surface's motion going round (touch.h): each tick's place as four hex digits, across and
// up, "ffff" where no finger was; the tracks each of the two reaches, a bit each, the L6max channel and
// the track its notes are on, from 0.
struct SetMotion {
  std::string path;
  uint8_t tracks = 0, tracksUp = 0, channel = 0, track = 0;
};

struct Set {
  std::string name, saved, device, firmware;
  std::vector<std::pair<std::string, float>> controls;  // by manifest id
  SetTrack tracks[SET_TRACKS];
  SetMotion motion;  // its path empty: none

  const float* control(const char* id) const {
    for (const auto& c : controls)
      if (c.first == id) return &c.second;
    return nullptr;
  }
};

// Whether a control belongs in a set: what the music is, not the rig or the moment.
inline bool inSet(const mc::Control& c) {
  if (c.type == mc::CtlType::Trigger) return false;
  static const char* const OUT[] = {"clock.play", "seq.record", "l6.channel"};
  for (const char* id : OUT)
    if (std::strcmp(c.id, id) == 0) return false;
  return true;
}

// A name a set's file can carry on FAT: letters, digits, space, '-', '_' and '.', at most 40; others
// become '_'. Empty stays empty (the caller names it).
inline std::string setFileName(const std::string& name) {
  std::string out;
  for (char ch : name) {
    if (out.size() >= 40) break;
    const bool ok = (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') || (ch >= '0' && ch <= '9') || ch == ' ' ||
                    ch == '-' || ch == '_' || ch == '.';
    out += ok ? ch : '_';
  }
  while (!out.empty() && (out.back() == ' ' || out.back() == '.')) out.pop_back();
  return out;
}

namespace setdetail {

inline void esc(std::string& out, const std::string& s) {
  out += '"';
  for (char ch : s) {
    if (ch == '"' || ch == '\\') {
      out += '\\';
      out += ch;
    } else if (static_cast<uint8_t>(ch) < 0x20) {
      char b[8];
      std::snprintf(b, sizeof(b), "\\u%04x", static_cast<unsigned>(static_cast<uint8_t>(ch)));
      out += b;
    } else {
      out += ch;
    }
  }
  out += '"';
}

inline void num(std::string& out, float v) {
  char b[24];
  if (v == static_cast<float>(static_cast<long>(v))) std::snprintf(b, sizeof(b), "%ld", static_cast<long>(v));
  else std::snprintf(b, sizeof(b), "%.6g", static_cast<double>(v));
  out += b;
}

inline void field(std::string& out, const char* key, long v) {
  out += ",\"";
  out += key;
  out += "\":";
  out += std::to_string(v);
}

}  // namespace setdetail

inline void writePoint(std::string& out, uint8_t x, uint8_t y) {
  char b[8];
  std::snprintf(b, sizeof(b), "%02x%02x", x, y);
  out += b;
}
// The places a path holds, at most `max`; a value past 127, or no number, is no finger.
template <typename Point>
uint16_t readMotion(const std::string& path, Point* out, uint16_t max) {
  auto digit = [](char c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : 15; };
  uint16_t n = 0;
  for (size_t i = 0; i + 4 <= path.size() && n < max; i += 4, ++n) {
    const int x = digit(path[i]) * 16 + digit(path[i + 1]), y = digit(path[i + 2]) * 16 + digit(path[i + 3]);
    out[n] = Point{};
    if (x < 128 && y < 128) out[n].x = static_cast<uint8_t>(x), out[n].y = static_cast<uint8_t>(y);
  }
  return n;
}

namespace setdetail {

inline uint8_t u8(const mc::ui::json::Value& v, uint8_t fallback, int lo = 0, int hi = 255) {
  if (!v.isNumber()) return fallback;
  long n = static_cast<long>(v.n);
  if (n < lo) n = lo;
  if (n > hi) n = hi;
  return static_cast<uint8_t>(n);
}

// A track's steps, as a set and a pattern hold them: only what differs from a new step.
inline void writeSteps(std::string& out, const std::vector<SetStep>& steps) {
  const SetStep d;
  for (size_t k = 0; k < steps.size(); ++k) {
    const SetStep& st = steps[k];
    if (k) out += ',';
    out += "{\"i\":";
    out += std::to_string(st.index);
    if (st.active) out += ",\"on\":true";
    if (st.noteCount) {
      out += ",\"notes\":[";
      for (uint8_t n = 0; n < st.noteCount; ++n) {
        if (n) out += ',';
        out += '[';
        out += std::to_string(st.notes[n]);
        out += ',';
        out += std::to_string(st.vels[n]);
        out += ']';
      }
      out += ']';
    }
    if (st.pitchOff != d.pitchOff) field(out, "pitch", st.pitchOff);
    if (st.vel != d.vel) field(out, "vel", st.vel);
    if (st.gatePct != d.gatePct) field(out, "gate", st.gatePct);
    if (st.tieSteps != d.tieSteps) field(out, "tie", st.tieSteps);
    if (st.prob != d.prob) field(out, "prob", st.prob);
    if (st.cutLock != d.cutLock) field(out, "cutoff", st.cutLock);
    if (st.resLock != d.resLock) field(out, "resonance", st.resLock);
    if (st.fxLock != d.fxLock) field(out, "fx", st.fxLock);
    if (st.ratchet != d.ratchet) field(out, "ratchet", st.ratchet);
    out += '}';
  }
}

// A track's steps from their JSON (forgiving: a step out of range is skipped, a field missing kept new).
inline void readSteps(const mc::ui::json::Value& items, std::vector<SetStep>& steps) {
  for (const auto& j : items.items) {
    if (!j["i"].isNumber() || j["i"].n < 0 || j["i"].n >= SET_STEPS) continue;
    SetStep st;
    st.index = static_cast<uint8_t>(j["i"].n);
    st.active = j["on"].flag();
    for (const auto& n : j["notes"].items) {
      if (st.noteCount >= SET_STEP_NOTES) break;
      st.notes[st.noteCount] = u8(n[size_t(0)], 60, 0, 127);
      st.vels[st.noteCount] = u8(n[size_t(1)], 100, 1, 127);
      ++st.noteCount;
    }
    const long pitch = static_cast<long>(j["pitch"].num(0));
    st.pitchOff = static_cast<int8_t>(pitch < -24 ? -24 : pitch > 24 ? 24 : pitch);
    st.vel = u8(j["vel"], st.vel, 1, 127);
    st.gatePct = u8(j["gate"], st.gatePct, 5, 100);
    st.tieSteps = u8(j["tie"], st.tieSteps, 1, 32);
    st.prob = u8(j["prob"], st.prob, 0, 100);
    st.cutLock = u8(j["cutoff"], st.cutLock);
    st.resLock = u8(j["resonance"], st.resLock);
    st.fxLock = u8(j["fx"], st.fxLock);
    st.ratchet = u8(j["ratchet"], st.ratchet, 1, 4);
    steps.push_back(st);
  }
}

// A track's Euclid lanes in use, their settings alone.
inline void writeLanes(std::string& out, const std::vector<SetLane>& lanes) {
  for (size_t k = 0; k < lanes.size(); ++k) {
    const auto& l = lanes[k].lane;
    if (k) out += ',';
    out += "{\"i\":";
    out += std::to_string(lanes[k].index);
    if (l.muted) out += ",\"muted\":true";
    field(out, "steps", l.steps);
    field(out, "pulses", l.pulses);
    field(out, "rotation", l.rotation);
    field(out, "vel", l.vel);
    field(out, "gate", l.gate);
    field(out, "prob", l.prob);
    field(out, "rate", l.rate);
    field(out, "mutate", l.mutate);
    field(out, "arp", static_cast<long>(l.arp));
    if (l.noteCount) {
      out += ",\"notes\":[";
      for (uint8_t n = 0; n < l.noteCount && n < mc::seq::EuclidLane::MAX_NOTES; ++n) {
        if (n) out += ',';
        out += std::to_string(l.notes[n]);
      }
      out += ']';
    }
    if (l.flips) field(out, "flips", static_cast<long>(l.flips));
    out += '}';
  }
}

inline void readLanes(const mc::ui::json::Value& items, std::vector<SetLane>& lanes) {
  for (const auto& j : items.items) {
    if (!j["i"].isNumber() || j["i"].n < 0 || j["i"].n >= SET_LANES) continue;
    SetLane sl;
    sl.index = static_cast<uint8_t>(j["i"].n);
    auto& l = sl.lane;
    l.used = true;
    l.muted = j["muted"].flag();
    l.steps = u8(j["steps"], l.steps, 1, 32);
    l.pulses = u8(j["pulses"], l.pulses, 0, l.steps);
    l.rotation = u8(j["rotation"], l.rotation, 0, l.steps - 1);
    l.vel = u8(j["vel"], l.vel, 1, 127);
    l.gate = static_cast<uint16_t>(j["gate"].isNumber() && j["gate"].n >= 5 && j["gate"].n <= 800 ? j["gate"].n : l.gate);
    l.prob = u8(j["prob"], l.prob, 0, 100);
    l.rate = u8(j["rate"], l.rate, 0, mc::seq::RATE_COUNT - 1);
    l.mutate = u8(j["mutate"], l.mutate);
    l.arp = static_cast<mc::seq::Arp>(u8(j["arp"], 0, 0, static_cast<int>(mc::seq::Arp::COUNT) - 1));
    for (const auto& n : j["notes"].items) {
      if (l.noteCount >= mc::seq::EuclidLane::MAX_NOTES) break;
      l.notes[l.noteCount++] = u8(n, 60, 0, 127);
    }
    l.flips = static_cast<uint32_t>(j["flips"].num(0));
    lanes.push_back(sl);
  }
}

// (a member of the object being written, with its comma; nothing where none goes round)
inline void writeMotion(std::string& out, const SetMotion& m) {
  if (!m.path.empty()) {
    out += ",\n\"motion\":{\"path\":";
    esc(out, m.path);
    field(out, "tracks", m.tracks);
    field(out, "tracks_up", m.tracksUp);
    field(out, "channel", m.channel);
    field(out, "track", m.track);
    out += '}';
  }
}
inline void readMotion(const mc::ui::json::Value& v, SetMotion& m) {
  m.path = v["path"].str();
  m.tracks = u8(v["tracks"], 0);
  m.tracksUp = u8(v["tracks_up"], m.tracks);
  m.track = u8(v["track"], 0, 0, 7);
  m.channel = u8(v["channel"], 0, 0, 7);
}

}  // namespace setdetail

// The set as its file holds it.
inline std::string writeSet(const Set& s) {
  using namespace setdetail;
  std::string out;
  out.reserve(4096);
  out += "{\"format\":\"microcell-set\",\"version\":";
  out += std::to_string(SET_FORMAT_VERSION);
  out += ",\"device\":";
  esc(out, s.device);
  out += ",\"firmware\":";
  esc(out, s.firmware);
  out += ",\"name\":";
  esc(out, s.name);
  out += ",\"saved\":";
  esc(out, s.saved);
  out += ",\n\"controls\":{";
  for (size_t i = 0; i < s.controls.size(); ++i) {
    if (i) out += ',';
    esc(out, s.controls[i].first);
    out += ':';
    num(out, s.controls[i].second);
  }
  out += '}';
  writeMotion(out, s.motion);
  out += ",\n\"tracks\":[";
  for (uint8_t t = 0; t < SET_TRACKS; ++t) {
    const SetTrack& tr = s.tracks[t];
    out += t ? ",\n{" : "\n{";
    out += "\"steps\":[";
    writeSteps(out, tr.steps);
    out += "],\"lanes\":[";
    writeLanes(out, tr.lanes);
    out += "]}";
  }
  out += "\n]}\n";
  return out;
}

// A set from its file; false with `err` when it is no set (not JSON, another format, a newer version).
inline bool readSet(const std::string& text, Set& s, std::string& err) {
  using namespace setdetail;
  namespace json = mc::ui::json;
  json::Value v;
  json::Reader r;
  if (!r.parse(text, v)) {
    err = r.error;
    return false;
  }
  if (!v.isObject() || v["format"].str() != "microcell-set") {
    err = "not a microcell set";
    return false;
  }
  if (v["version"].num(0) > SET_FORMAT_VERSION) {
    err = "a set from a newer firmware (version " + std::to_string(static_cast<int>(v["version"].num())) + ")";
    return false;
  }
  s = Set{};
  s.name = v["name"].str();
  s.saved = v["saved"].str();
  s.device = v["device"].str();
  s.firmware = v["firmware"].str();
  for (const auto& m : v["controls"].members)
    if (m.second.isNumber()) s.controls.emplace_back(m.first, static_cast<float>(m.second.n));
  readMotion(v["motion"], s.motion);
  const auto& tracks = v["tracks"];
  for (uint8_t t = 0; t < SET_TRACKS && t < tracks.items.size(); ++t) {
    SetTrack& tr = s.tracks[t];
    readSteps(tracks[t]["steps"], tr.steps);
    readLanes(tracks[t]["lanes"], tr.lanes);
  }
  return true;
}

}  // namespace brain
}  // namespace mc
