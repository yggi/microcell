#pragma once
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>

#include "route/decl.h"

namespace mc {

// ============================================================================
// Declarative controls: a device declares every control once, in a const table, and everything
// else is derived from it: the manifest (JSON, served over HTTP and SysEx), the wire address
// (a pinned 14-bit NRPN number), the web UI's widgets, NVS persistence and what a preset holds.
// Pure and zero-heap: the table is static data, the device supplies get/set by index.
// ============================================================================

enum class CtlType : uint8_t { Float = 0, Int = 1, Bool = 2, Enum = 3, Trigger = 4 };

enum CtlFlag : uint8_t {
  CTL_PRESET  = 1 << 0, // held by its engine's presets and the device's snapshots
  CTL_PERSIST = 1 << 1, // a device setting kept in NVS
  CTL_REBOOT  = 1 << 2, // takes effect after a restart: never on a knob
  CTL_HIDDEN  = 1 << 3, // left out of generic UIs (still in the manifest)
};

static constexpr uint8_t CTL_NO_CC = 0xFF;
static constexpr uint16_t CTL_NO_NRPN = 0xFFFF;

// One control. `scope` 0 is the device; 1..n the engine of that index in the engine table.
struct Control {
  const char*        id;           // stable, never reused: "<scope>.<name>"
  const char*        label;
  const char*        group;
  uint8_t            scope;
  CtlType            type;
  float              lo;
  float              hi;
  float              def;
  uint16_t           nrpn;         // pinned 14-bit address, never renumbered
  uint8_t            cc;           // default performance CC (learnable), CTL_NO_CC for none
  uint8_t            flags;
  const char* const* options;      // Enum labels, value lo + i
  uint8_t            optionCount;
  const char*        unit;         // "" or e.g. "bpm"
};

// An engine the device runs: its presets are a program bank of their own.
struct EngineDecl {
  const char*        id;           // e.g. "chroma_melody"
  const char*        label;
  uint8_t            bank;         // Bank Select MSB that addresses its presets
  uint8_t            factoryCount; // read-only presets, slots 0..factoryCount-1
  const char* const* factoryNames;
};

// The device's own program bank (bank 0): snapshots of every CTL_PRESET control.
struct ProgramBankDecl {
  uint8_t            bank;
  uint8_t            slots;
  bool               storable;
};

// The cells pieces a device takes over SysEx (cells/library.h): what its interpreter reads, and its slots, each a
// program of the engine `bank`. A host sends nothing a device doesn't declare here.
struct CellsDecl {
  uint8_t           bytecode;      // the bytecode's version
  uint32_t          dictionary;    // its dictionary's hash
  uint8_t           profile;       // the highest profile it reads (cells decision 139)
  uint8_t           voices;        // voices an instrument may have
  uint8_t           bank;
  uint16_t          first, last;   // the slots
  // Slots for processors, where a part of the stage names a control for one (0: none taken). The control's options after
  // Off, but the last, are the firmware's own, read at `processors` + 1 and on; the last plays what a host wrote for that
  // part's channel, at `processorOf` + 1 to 16. A device with a bank of patterns any channel may play has them at
  // `patternOf` + 1 and on: a channel's slot is then the one it plays (0: none).
  uint16_t          processors = 0, processorOf = 0, patternOf = 0;
  uint8_t           patterns = 0;  // how many
  // Slots for whole plays (cells/play.h) at `playOf` + 1 and on: how many, the parts one may have, and the control that
  // chooses one (0: none; its number is the slot's past `playOf`)
  uint16_t          playOf = 0;
  uint8_t           plays = 0, playParts = 0;
  const char*       playControl = nullptr;
  // A chain of processors before each track's gear, whatever it is (lib cells/places.h): how many links one has, each
  // chosen by the control `t<track>.p<link>` as the slot of a piece sent (0: none). 0: no chains.
  uint8_t           chain = 0;
  // The value of such a control that plays the track's own steps in cells' Sequencer, not a slot's piece (0: none)
  uint8_t           chainSteps = 0;
};

// The files a host may list, read, write and erase over SysEx 52 to 5F (files/files.h): the folders they are in, and the
// largest one's bytes.
struct FilesDecl {
  const char* const* folders;
  uint8_t           count;
  uint32_t          largest;
};

// A device's inside as a stage (cell-universe's decision 196): where notes come from, its parts and what sets each, what
// the whole mix passes, and the jacks it leaves by. Controls by id; streams by cell-universe's key (`usb.midi.in`).
struct StageSourceDecl {
  const char*       id;
  const char*       label;
  const char*       sub;      // a word on it, or nullptr
  const char*       stream;   // the jack's stream it comes by; nullptr for one of the device's own (its pins)
};
struct StagePartDecl {
  const char*       id;       // e.g. "ch3"
  const char*       label;
  const char*       note;     // a word on it beside its name, or nullptr
  uint8_t           channel;  // 1 to 16
  uint8_t           from;     // the sources that reach it, a bit each
  uint8_t           engine;   // what plays it: an engine's scope (1 the first)
  const char*       program;  // the control that chooses its program
  int16_t           none;     // the program that means the part has no instrument of its own; -1: it always has one
  const char*       level;    // the control that sets its level, or nullptr
  const char*       pan;      // and its pan
  const char*       processor = nullptr;  // the control that chooses what its notes pass before what plays them
  const char* const* processing = nullptr;  // and those that set how that takes them
  uint8_t           processingCount = 0;
};
struct StageEffectDecl {
  const char*       id;
  const char*       label;
  const char*       sub;
  const char* const* controls;
  uint8_t           controlCount;
};
struct StageDecl {
  const StageSourceDecl* sources;
  uint8_t           sourceCount;
  const StagePartDecl* parts;
  uint8_t           partCount;
  uint8_t           atOnce;   // how many parts may have an instrument of their own at once
  const StageEffectDecl* main;  // what the whole mix passes, in turn
  uint8_t           mainCount;
  const char* const* to;      // the streams it is heard on
  uint8_t           toCount;
};

struct DeviceDecl {
  const char*       id;            // e.g. "chromafield"
  const char*       label;
  const char*       version;       // firmware version
  uint8_t           identityModel; // Universal Device Inquiry model code
  const Control*    controls;
  uint16_t          controlCount;
  const EngineDecl* engines;
  uint8_t           engineCount;
  ProgramBankDecl   snapshots;
  // Optional (route/decl.h): the signals its inputs publish and the default routes. A device
  // without them has the manifest it always had.
  const route::InputDecl* inputs = nullptr;
  uint8_t           inputCount = 0;
  const route::Route* routes = nullptr;
  uint8_t           routeCount = 0;
  // Optional (ui/face.h): the face it draws, as JSON in cell-universe's DeviceFace shape; the
  // manifest carries it as "layouts":{"face":...}, its whitespace dropped.
  const char*       layoutFace = nullptr;
  // Optional (cells/library.h): the cells pieces it takes, the manifest's "cells".
  const CellsDecl*  cells = nullptr;
  // Optional: its inside as a stage, the manifest's "stage".
  const StageDecl*  stage = nullptr;
  // Optional: the files a host may reach, the manifest's "files".
  const FilesDecl*  files = nullptr;
};

static constexpr uint16_t WIRE_MAX = 16383;

// Values travel as 14 bits over [lo, hi]: 0 is lo, 16383 is hi, every type alike, so a 7-bit
// sender (CC 6 alone) still sweeps the whole range.
inline uint16_t toWire(const Control& c, float v) {
  float span = c.hi - c.lo;
  if (span <= 0.0f) return 0;
  float n = (v - c.lo) / span;
  if (n < 0.0f) n = 0.0f;
  if (n > 1.0f) n = 1.0f;
  return static_cast<uint16_t>(std::lround(n * WIRE_MAX));
}

inline float fromWire(const Control& c, uint16_t w) {
  if (w > WIRE_MAX) w = WIRE_MAX;
  float v = c.lo + (c.hi - c.lo) * (static_cast<float>(w) / WIRE_MAX);
  if (c.type != CtlType::Float) v = std::round(v);
  return v;
}

// A value clamped to the control's range and rounded where it is not a float.
inline float clampControl(const Control& c, float v) {
  if (v < c.lo) v = c.lo;
  if (v > c.hi) v = c.hi;
  if (c.type != CtlType::Float) v = std::round(v);
  return v;
}

inline const char* typeName(CtlType t) {
  switch (t) {
    case CtlType::Float:   return "float";
    case CtlType::Int:     return "int";
    case CtlType::Bool:    return "bool";
    case CtlType::Enum:    return "enum";
    case CtlType::Trigger: return "trigger";
  }
  return "float";
}

class ControlTable {
public:
  explicit ControlTable(const DeviceDecl& d) : dev(d) {}

  const DeviceDecl& device() const { return dev; }
  uint16_t size() const { return dev.controlCount; }
  const Control& at(uint16_t i) const { return dev.controls[i]; }

  int indexOf(const char* id) const {
    if (!id) return -1;
    for (uint16_t i = 0; i < dev.controlCount; ++i) {
      if (std::strcmp(dev.controls[i].id, id) == 0) return i;
    }
    return -1;
  }

  int indexOfNrpn(uint16_t nrpn) const {
    for (uint16_t i = 0; i < dev.controlCount; ++i) {
      if (dev.controls[i].nrpn == nrpn) return i;
    }
    return -1;
  }

  const char* scopeId(uint8_t scope) const {
    if (scope == 0 || scope > dev.engineCount) return "device";
    return dev.engines[scope - 1].id;
  }

  const EngineDecl* engineByBank(uint8_t bank) const {
    for (uint8_t i = 0; i < dev.engineCount; ++i) {
      if (dev.engines[i].bank == bank) return &dev.engines[i];
    }
    return nullptr;
  }

  // Problems a table can have, for tests: duplicate ids or NRPN numbers, bad ranges or defaults.
  // Returns the index of the first bad control, or -1.
  int firstProblem() const {
    for (uint16_t i = 0; i < dev.controlCount; ++i) {
      const Control& c = dev.controls[i];
      if (!c.id || !c.id[0] || c.hi < c.lo || c.def < c.lo || c.def > c.hi) return i;
      if (c.nrpn != CTL_NO_NRPN && c.nrpn > WIRE_MAX) return i;
      if (c.type == CtlType::Enum && (!c.options || c.optionCount != static_cast<uint8_t>(c.hi - c.lo + 1))) return i;
      if (c.scope > dev.engineCount) return i;
      for (uint16_t j = 0; j < i; ++j) {
        if (std::strcmp(dev.controls[j].id, c.id) == 0) return i;
        if (c.nrpn != CTL_NO_NRPN && dev.controls[j].nrpn == c.nrpn) return i;
      }
    }
    return -1;
  }

  // What is wrong with the stage, for tests: a control, an engine or a source it names that the device hasn't, a part
  // twice. Its first problem in words, or nullptr.
  const char* stageProblem() const {
    if (!dev.stage) return nullptr;
    const StageDecl& s = *dev.stage;
    const auto known = [&](const char* id) { return !id || indexOf(id) >= 0; };
    for (uint8_t i = 0; i < s.partCount; ++i) {
      const StagePartDecl& p = s.parts[i];
      if (p.channel < 1 || p.channel > 16) return "a part's channel is not 1 to 16";
      if (!p.program || !known(p.program)) return "a part's program is no control";
      if (!known(p.level) || !known(p.pan)) return "a part's level or pan is no control";
      if (!known(p.processor)) return "a part's processor is no control";
      for (uint8_t k = 0; k < p.processingCount; ++k)
        if (!known(p.processing[k])) return "what sets a part's processor is no control";
      if (p.engine < 1 || p.engine > dev.engineCount) return "a part's engine is not the device's";
      if (!p.from || p.from >> s.sourceCount) return "a part's source is not the stage's";
      for (uint8_t j = 0; j < i; ++j)
        if (std::strcmp(s.parts[j].id, p.id) == 0) return "two parts share an id";
    }
    for (uint8_t i = 0; i < s.mainCount; ++i)
      for (uint8_t k = 0; k < s.main[i].controlCount; ++k)
        if (!known(s.main[i].controls[k])) return "the main chain names no control";
    return nullptr;
  }

  // The manifest: what a host reads to know every control, engine and program bank.
  // ASCII only (labels are), so it travels in SysEx as it is.
  template <typename Str>
  void appendManifest(Str& out) const {
    out += "{\"protocol\":1,\"device\":\""; esc(out, dev.id);
    out += "\",\"label\":\""; esc(out, dev.label);
    out += "\",\"version\":\""; esc(out, dev.version);
    out += "\",\"snapshots\":{\"bank\":"; num(out, dev.snapshots.bank);
    out += ",\"slots\":"; num(out, dev.snapshots.slots);
    out += ",\"storable\":"; out += dev.snapshots.storable ? "true" : "false";
    out += "},\"engines\":[";
    for (uint8_t e = 0; e < dev.engineCount; ++e) {
      const EngineDecl& en = dev.engines[e];
      if (e) out += ',';
      out += "{\"id\":\""; esc(out, en.id);
      out += "\",\"label\":\""; esc(out, en.label);
      out += "\",\"bank\":"; num(out, en.bank);
      out += ",\"factory\":[";
      for (uint8_t k = 0; k < en.factoryCount; ++k) {
        if (k) out += ',';
        out += '"'; esc(out, en.factoryNames[k]); out += '"';
      }
      out += "]}";
    }
    out += "],\"controls\":[";
    for (uint16_t i = 0; i < dev.controlCount; ++i) {
      const Control& c = dev.controls[i];
      if (i) out += ',';
      out += "{\"id\":\""; esc(out, c.id);
      out += "\",\"label\":\""; esc(out, c.label);
      out += "\",\"group\":\""; esc(out, c.group);
      out += "\",\"scope\":\""; esc(out, scopeId(c.scope));
      out += "\",\"type\":\""; out += typeName(c.type);
      out += "\",\"lo\":"; flt(out, c.lo);
      out += ",\"hi\":"; flt(out, c.hi);
      out += ",\"def\":"; flt(out, c.def);
      if (c.nrpn != CTL_NO_NRPN) { out += ",\"nrpn\":"; num(out, c.nrpn); }
      if (c.cc != CTL_NO_CC) { out += ",\"cc\":"; num(out, c.cc); }
      if (c.unit && c.unit[0]) { out += ",\"unit\":\""; esc(out, c.unit); out += '"'; }
      if (c.flags & CTL_PRESET) out += ",\"preset\":true";
      if (c.flags & CTL_PERSIST) out += ",\"persist\":true";
      if (c.flags & CTL_REBOOT) out += ",\"reboot\":true";
      if (c.flags & CTL_HIDDEN) out += ",\"hidden\":true";
      if (c.type == CtlType::Enum && c.options) {
        out += ",\"options\":[";
        for (uint8_t k = 0; k < c.optionCount; ++k) {
          if (k) out += ',';
          out += '"'; esc(out, c.options[k]); out += '"';
        }
        out += ']';
      }
      out += '}';
    }
    out += ']';
    if (dev.inputCount && dev.inputs) {
      out += ",\"inputs\":[";
      for (uint8_t i = 0; i < dev.inputCount; ++i) {
        const route::InputDecl& in = dev.inputs[i];
        if (i) out += ',';
        out += "{\"id\":\""; esc(out, in.id);
        out += "\",\"label\":\""; esc(out, in.label);
        out += "\",\"kind\":\""; out += route::kindName(in.kind);
        out += "\"}";
      }
      out += ']';
    }
    if (dev.routeCount && dev.routes) {
      out += ",\"routes\":[";
      for (uint8_t i = 0; i < dev.routeCount; ++i) {
        if (i) out += ',';
        appendRoute(out, dev.routes[i]);
      }
      out += ']';
    }
    if (dev.layoutFace) {
      out += ",\"layouts\":{\"face\":";
      appendCompactJson(out, dev.layoutFace);
      out += '}';
    }
    if (dev.cells) {
      const CellsDecl& c = *dev.cells;
      char hash[12];
      std::snprintf(hash, sizeof(hash), "%08lx", static_cast<unsigned long>(c.dictionary));
      out += c.chain ? ",\"cells\":{\"plays\":[\"instrument\",\"processor\"],\"bytecode\":" : ",\"cells\":{\"plays\":[\"instrument\"],\"bytecode\":";
      num(out, c.bytecode);
      out += ",\"dictionary\":\""; out += hash;
      out += "\",\"profile\":"; num(out, c.profile);
      out += ",\"voices\":"; num(out, c.voices);
      out += ",\"bank\":"; num(out, c.bank);
      out += ",\"first\":"; num(out, c.first);
      out += ",\"last\":"; num(out, c.last);
      if (c.processorOf) {
        out += ",\"processors\":{\"own\":"; num(out, c.processors);
        out += ",\"channel\":"; num(out, c.processorOf);
        if (c.patterns) {
          out += ",\"pattern\":"; num(out, c.patternOf);
          out += ",\"patterns\":"; num(out, c.patterns);
        }
        out += '}';
      }
      if (c.plays) {
        out += ",\"wholes\":{\"slot\":"; num(out, c.playOf);
        out += ",\"count\":"; num(out, c.plays);
        out += ",\"parts\":"; num(out, c.playParts);
        out += ",\"control\":\""; out += c.playControl;
        out += "\"}";
      }
      if (c.chain) {
        out += ",\"chains\":{\"links\":"; num(out, c.chain);
        out += ",\"control\":\"t{track}.p{link}\"";
        if (c.chainSteps) { out += ",\"steps\":"; num(out, c.chainSteps); }
        out += '}';
      }
      out += '}';
    }
    if (dev.stage) appendStage(out, *dev.stage);
    if (dev.files) {
      out += ",\"files\":{\"folders\":[";
      for (uint8_t i = 0; i < dev.files->count; ++i) {
        out += i ? ",\"" : "\"";
        out += dev.files->folders[i];
        out += '"';
      }
      out += "],\"largest\":"; num(out, dev.files->largest);
      out += '}';
    }
    out += '}';
  }

  template <typename Str>
  void appendStage(Str& out, const StageDecl& s) const {
    const auto text = [&](const char* key, const char* v) {
      if (!v) return;
      out += ",\""; out += key; out += "\":\""; esc(out, v); out += '"';
    };
    out += ",\"stage\":{\"sources\":[";
    for (uint8_t i = 0; i < s.sourceCount; ++i) {
      if (i) out += ',';
      out += "{\"id\":\""; esc(out, s.sources[i].id); out += '"';
      text("label", s.sources[i].label);
      text("sub", s.sources[i].sub);
      text("stream", s.sources[i].stream);
      out += '}';
    }
    out += "],\"parts\":[";
    for (uint8_t i = 0; i < s.partCount; ++i) {
      const StagePartDecl& p = s.parts[i];
      if (i) out += ',';
      out += "{\"id\":\""; esc(out, p.id); out += '"';
      text("label", p.label);
      text("note", p.note);
      out += ",\"channel\":"; num(out, p.channel);
      out += ",\"from\":[";
      bool first = true;
      for (uint8_t k = 0; k < s.sourceCount; ++k) {
        if (!(p.from >> k & 1)) continue;
        if (!first) out += ',';
        first = false;
        out += '"'; esc(out, s.sources[k].id); out += '"';
      }
      out += ']';
      text("engine", scopeId(p.engine));
      text("program", p.program);
      if (p.none >= 0) { out += ",\"none\":"; num(out, static_cast<uint16_t>(p.none)); }
      text("level", p.level);
      text("pan", p.pan);
      text("processor", p.processor);
      for (uint8_t k = 0; k < p.processingCount; k++) {
        out += k ? "," : ",\"processing\":[";
        out += '"'; esc(out, p.processing[k]); out += '"';
        if (k + 1 == p.processingCount) out += "]";
      }
      out += '}';
    }
    out += "],\"at_once\":"; num(out, s.atOnce);
    out += ",\"main\":[";
    for (uint8_t i = 0; i < s.mainCount; ++i) {
      const StageEffectDecl& e = s.main[i];
      if (i) out += ',';
      out += "{\"id\":\""; esc(out, e.id); out += '"';
      text("label", e.label);
      text("sub", e.sub);
      out += ",\"controls\":[";
      for (uint8_t k = 0; k < e.controlCount; ++k) {
        if (k) out += ',';
        out += '"'; esc(out, e.controls[k]); out += '"';
      }
      out += "]}";
    }
    out += "],\"to\":[";
    for (uint8_t i = 0; i < s.toCount; ++i) {
      if (i) out += ',';
      out += '"'; esc(out, s.to[i]); out += '"';
    }
    out += "]}";
  }

  // JSON as it is, without the whitespace between its tokens (strings kept whole).
  template <typename Str>
  static void appendCompactJson(Str& out, const char* json) {
    bool inString = false, escaped = false;
    for (const char* p = json; *p; ++p) {
      const char c = *p;
      if (inString) {
        out += c;
        if (escaped) escaped = false;
        else if (c == '\\') escaped = true;
        else if (c == '"') inString = false;
      } else if (c == '"') {
        inString = true;
        out += c;
      } else if (c != ' ' && c != '\n' && c != '\r' && c != '\t') {
        out += c;
      }
    }
  }

  // One route as JSON, its source and control named by id: the manifest's form, and the web's.
  template <typename Str>
  void appendRoute(Str& out, const route::Route& r) const {
    using namespace route;
    out += "{\"source\":\"";
    if (r.source < dev.inputCount && dev.inputs) esc(out, dev.inputs[r.source].id);
    out += "\",\"target\":\""; out += targetName(r.target);
    out += '"';
    if (r.target == T_CONTROL || r.target == T_MOD) {
      int c = indexOfNrpn(r.number);
      out += ",\"control\":\""; if (c >= 0) esc(out, dev.controls[c].id); out += '"';
    } else {
      out += ",\"channel\":"; num(out, r.channel);
    }
    if (r.target != T_BEND && r.target != T_CHANNEL_PRESSURE) {
      if ((r.target == T_NOTE || r.target == T_POLY_PRESSURE) && r.number == NOTE_FROM_SIGNAL) out += ",\"number\":\"signal\"";
      else { out += ",\"number\":"; num(out, r.number); }
    }
    out += ",\"lo\":"; flt(out, r.lo);
    out += ",\"hi\":"; flt(out, r.hi);
    if (r.curve != sig::CURVE_LIN) {
      out += ",\"curve\":\""; out += curveName(r.curve);
      out += "\",\"amount\":"; flt(out, r.amount);
    }
    if (!(r.flags & ROUTE_ON)) out += ",\"on\":false";
    out += '}';
  }

  // FNV-1a over the manifest: a host compares it with the manifest it holds.
  uint32_t manifestHash() const {
    Fnv h;
    appendManifest(h);
    return h.v;
  }

  size_t manifestLength() const {
    Counter c;
    appendManifest(c);
    return c.n;
  }

private:
  const DeviceDecl& dev;

  struct Fnv {
    uint32_t v = 2166136261u;
    Fnv& operator+=(char ch) { v = (v ^ static_cast<uint8_t>(ch)) * 16777619u; return *this; }
    Fnv& operator+=(const char* s) { while (s && *s) *this += *s++; return *this; }
  };
  struct Counter {
    size_t n = 0;
    Counter& operator+=(char) { ++n; return *this; }
    Counter& operator+=(const char* s) { while (s && *s++) ++n; return *this; }
  };

  template <typename Str>
  static void esc(Str& out, const char* s) {
    if (!s) return;
    for (; *s; ++s) {
      char ch = *s;
      if (ch == '"' || ch == '\\') { out += '\\'; out += ch; }
      else if (static_cast<uint8_t>(ch) >= 0x20 && static_cast<uint8_t>(ch) < 0x80) out += ch;
    }
  }
  template <typename Str>
  static void num(Str& out, long v) {
    char b[16];
    std::snprintf(b, sizeof(b), "%ld", v);
    out += b;
  }
  template <typename Str>
  static void flt(Str& out, float v) {
    char b[24];
    std::snprintf(b, sizeof(b), "%.6g", static_cast<double>(v));
    out += b;
  }
};

} // namespace mc
