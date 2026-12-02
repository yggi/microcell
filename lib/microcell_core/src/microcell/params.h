#pragma once
#include <Arduino.h>
#include <cstdint>
#include <cstring>
#include "midi.h"
#include "storage.h"

namespace mc {

enum class ParamType : uint8_t {
  Int     = 0,
  Bool    = 1,
  Enum    = 2,
  Trigger = 3,
};

// Static, zero-heap descriptor for a runtime-mutable musical control
// (maps cleanly onto Web UIs, NVS persistence, MIDI CC Learn, and future `yggi/cells` `free()` params).
struct ParamDesc {
  const char*        id         = "";
  const char*        label      = "";
  const char*        group      = "General";
  ParamType          type       = ParamType::Int;
  int32_t            minVal     = 0;
  int32_t            maxVal     = 127;
  const char* const* enumLabels = nullptr;
  uint8_t            enumCount  = 0;
  void*              ctx        = nullptr;
  int32_t (*getter)(void* ctx)  = nullptr;
  void    (*setter)(void* ctx, int32_t val) = nullptr;
  const char*        nvsKey     = nullptr; // Optional NVS key (<=15 chars) for Storage load/save
  uint8_t            midiCh     = 0;       // 0 = omni (any ch 1..16), 1..16 = channel filter
  uint8_t            midiCc     = 0xFF;    // 0xFF = unbound, 0..127 = bound MIDI CC
};

class ParamRegistry {
public:
  static constexpr size_t MAX_PARAMS = 32;

  bool add(const ParamDesc& desc) {
    if (count >= MAX_PARAMS || !desc.id || !desc.id[0]) return false;
    params[count++] = desc;
    return true;
  }

  bool addInt(const char* id, const char* label, const char* group,
              int32_t minVal, int32_t maxVal, void* ctx,
              int32_t (*getter)(void*), void (*setter)(void*, int32_t),
              const char* nvsKey = nullptr, uint8_t midiCc = 0xFF, uint8_t midiCh = 0) {
    return add({id, label, group, ParamType::Int, minVal, maxVal, nullptr, 0,
                ctx, getter, setter, nvsKey, midiCh, midiCc});
  }

  bool addBool(const char* id, const char* label, const char* group,
               void* ctx, int32_t (*getter)(void*), void (*setter)(void*, int32_t),
               const char* nvsKey = nullptr, uint8_t midiCc = 0xFF, uint8_t midiCh = 0) {
    return add({id, label, group, ParamType::Bool, 0, 1, nullptr, 0,
                ctx, getter, setter, nvsKey, midiCh, midiCc});
  }

  bool addEnum(const char* id, const char* label, const char* group,
               const char* const* labels, uint8_t labelCount, void* ctx,
               int32_t (*getter)(void*), void (*setter)(void*, int32_t),
               const char* nvsKey = nullptr, uint8_t midiCc = 0xFF, uint8_t midiCh = 0) {
    int32_t maxV = labelCount > 0 ? static_cast<int32_t>(labelCount - 1) : 0;
    return add({id, label, group, ParamType::Enum, 0, maxV, labels, labelCount,
                ctx, getter, setter, nvsKey, midiCh, midiCc});
  }

  bool addTrigger(const char* id, const char* label, const char* group,
                  void* ctx, void (*setter)(void*, int32_t),
                  uint8_t midiCc = 0xFF, uint8_t midiCh = 0) {
    return add({id, label, group, ParamType::Trigger, 0, 1, nullptr, 0,
                ctx, nullptr, setter, nullptr, midiCh, midiCc});
  }

  size_t size() const { return count; }
  const ParamDesc& at(size_t i) const { return params[i]; }
  ParamDesc& at(size_t i) { return params[i]; }

  int findIndex(const char* id) const {
    if (!id) return -1;
    for (size_t i = 0; i < count; ++i) {
      if (std::strcmp(params[i].id, id) == 0) return static_cast<int>(i);
    }
    return -1;
  }

  const ParamDesc* find(const char* id) const {
    int idx = findIndex(id);
    return (idx >= 0) ? &params[idx] : nullptr;
  }

  bool setByIndex(size_t i, int32_t val) const {
    if (i >= count || !params[i].setter) return false;
    const ParamDesc& p = params[i];
    if (p.type == ParamType::Bool) {
      val = val ? 1 : 0;
    } else if (p.type != ParamType::Trigger) {
      if (val < p.minVal) val = p.minVal;
      if (val > p.maxVal) val = p.maxVal;
    }
    p.setter(p.ctx, val);
    return true;
  }

  bool setById(const char* id, int32_t val) const {
    int idx = findIndex(id);
    return (idx >= 0) ? setByIndex(static_cast<size_t>(idx), val) : false;
  }

  // --- Optional NVS Persistence (always invoke outside RT critical sections) ---
  void loadFrom(const Storage& store) const {
    store.readSession([this](Preferences& prefs) {
      for (size_t i = 0; i < count; ++i) {
        const auto& p = params[i];
        if (!p.nvsKey || !p.nvsKey[0] || !p.setter) continue;
        if (prefs.isKey(p.nvsKey)) {
          int32_t cur = p.getter ? p.getter(p.ctx) : p.minVal;
          setByIndex(i, prefs.getInt(p.nvsKey, cur));
        }
      }
    });
  }

  void saveTo(const Storage& store) const {
    store.writeSession([this](Preferences& prefs) {
      for (size_t i = 0; i < count; ++i) {
        const auto& p = params[i];
        if (!p.nvsKey || !p.nvsKey[0] || !p.getter) continue;
        prefs.putInt(p.nvsKey, p.getter(p.ctx));
      }
    });
  }

  // --- Optional MIDI CC Binding & Learn (zero heap, RT-safe) ---
  bool bindCc(const char* id, uint8_t cc, uint8_t ch = 0) {
    int idx = findIndex(id);
    if (idx < 0 || cc > 127) return false;
    params[idx].midiCc = cc;
    params[idx].midiCh = (ch <= 16) ? ch : 0;
    return true;
  }

  bool unbindCc(const char* id) {
    int idx = findIndex(id);
    if (idx < 0) return false;
    params[idx].midiCc = 0xFF;
    return true;
  }

  bool startCcLearn(const char* id) {
    int idx = findIndex(id);
    if (idx < 0) return false;
    learnIndex = idx;
    return true;
  }

  void cancelCcLearn() { learnIndex = -1; }
  bool isLearningCc() const { return learnIndex >= 0; }
  const char* learningParamId() const {
    return (learnIndex >= 0 && static_cast<size_t>(learnIndex) < count) ? params[learnIndex].id : nullptr;
  }

  // Dispatches an incoming MIDI CC message to learned/bound params.
  // Returns true if learn captured a CC or at least one param was updated.
  bool handleMidiCc(const MidiMsg& msg) {
    if (!msg.isCc()) return false;
    uint8_t cc = msg.data1 & 0x7F;
    uint8_t val7 = msg.data2 & 0x7F;
    uint8_t ch = msg.channel();

    if (learnIndex >= 0 && static_cast<size_t>(learnIndex) < count) {
      params[learnIndex].midiCc = cc;
      params[learnIndex].midiCh = 0; // Omni by default on learn
      learnIndex = -1;
      return true;
    }

    bool matched = false;
    for (size_t i = 0; i < count; ++i) {
      const auto& p = params[i];
      if (p.midiCc != cc || !p.setter) continue;
      if (p.midiCh != 0 && p.midiCh != ch) continue;

      if (p.type == ParamType::Bool) {
        setByIndex(i, val7 >= 64 ? 1 : 0);
      } else if (p.type == ParamType::Trigger) {
        if (val7 >= 64) setByIndex(i, 1);
      } else {
        int32_t span = p.maxVal - p.minVal;
        int32_t mapped = p.minVal + ((static_cast<int32_t>(val7) * span + 63) / 127);
        setByIndex(i, mapped);
      }
      matched = true;
    }
    return matched;
  }

  void appendJsonArray(String& out) const {
    out += '[';
    for (size_t i = 0; i < count; ++i) {
      const auto& p = params[i];
      if (i > 0) out += ',';
      int32_t cur = p.getter ? p.getter(p.ctx) : 0;
      out += "{\"id\":\""; out += p.id;
      out += "\",\"lbl\":\""; out += p.label;
      out += "\",\"grp\":\""; out += p.group;
      out += "\",\"type\":"; out += String(static_cast<uint8_t>(p.type));
      out += ",\"min\":"; out += String(p.minVal);
      out += ",\"max\":"; out += String(p.maxVal);
      out += ",\"val\":"; out += String(cur);
      if (p.midiCc <= 127) {
        out += ",\"cc\":"; out += String(p.midiCc);
      }
      if (p.type == ParamType::Enum && p.enumLabels && p.enumCount > 0) {
        out += ",\"opts\":[";
        for (uint8_t k = 0; k < p.enumCount; ++k) {
          if (k > 0) out += ',';
          out += '"';
          out += p.enumLabels[k];
          out += '"';
        }
        out += ']';
      }
      out += '}';
    }
    out += ']';
  }

private:
  ParamDesc params[MAX_PARAMS];
  size_t count = 0;
  int learnIndex = -1;
};

} // namespace mc
