#pragma once
#include <Arduino.h>
#include <cstdint>
#include <cstring>

namespace mc {

enum class ParamType : uint8_t {
  Int     = 0,
  Bool    = 1,
  Enum    = 2,
  Trigger = 3,
};

// Static, zero-heap descriptor for a runtime-mutable musical control
// (designed to map cleanly onto external UIs, MIDI learn, and future `yggi/cells` `free()` params).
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
              int32_t (*getter)(void*), void (*setter)(void*, int32_t)) {
    return add({id, label, group, ParamType::Int, minVal, maxVal, nullptr, 0, ctx, getter, setter});
  }

  bool addBool(const char* id, const char* label, const char* group,
               void* ctx, int32_t (*getter)(void*), void (*setter)(void*, int32_t)) {
    return add({id, label, group, ParamType::Bool, 0, 1, nullptr, 0, ctx, getter, setter});
  }

  bool addEnum(const char* id, const char* label, const char* group,
               const char* const* labels, uint8_t labelCount, void* ctx,
               int32_t (*getter)(void*), void (*setter)(void*, int32_t)) {
    int32_t maxV = labelCount > 0 ? static_cast<int32_t>(labelCount - 1) : 0;
    return add({id, label, group, ParamType::Enum, 0, maxV, labels, labelCount, ctx, getter, setter});
  }

  bool addTrigger(const char* id, const char* label, const char* group,
                  void* ctx, void (*setter)(void*, int32_t)) {
    return add({id, label, group, ParamType::Trigger, 0, 1, nullptr, 0, ctx, nullptr, setter});
  }

  size_t size() const { return count; }
  const ParamDesc& at(size_t i) const { return params[i]; }

  const ParamDesc* find(const char* id) const {
    if (!id) return nullptr;
    for (size_t i = 0; i < count; ++i) {
      if (std::strcmp(params[i].id, id) == 0) return &params[i];
    }
    return nullptr;
  }

  bool setById(const char* id, int32_t val) const {
    const ParamDesc* p = find(id);
    if (!p || !p->setter) return false;
    if (p->type == ParamType::Bool) {
      val = val ? 1 : 0;
    } else if (p->type != ParamType::Trigger) {
      if (val < p->minVal) val = p->minVal;
      if (val > p->maxVal) val = p->maxVal;
    }
    p->setter(p->ctx, val);
    return true;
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
};

} // namespace mc
