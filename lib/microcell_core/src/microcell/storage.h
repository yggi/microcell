#pragma once
#include <Arduino.h>
#include <Preferences.h>
#include <cstddef>
#include <cstdint>

namespace mc {

// Thin namespaced NVS storage wrapper (preserves existing keys without heap bloat).
class Storage {
public:
  explicit Storage(const char* ns = "microcell") : nvsNs(ns) {}

  const char* nameSpace() const { return nvsNs; }

  bool getBytes(const char* key, void* dst, size_t len) const {
    Preferences p;
    if (!p.begin(nvsNs, true)) return false;
    bool ok = (p.getBytes(key, dst, len) == len);
    p.end();
    return ok;
  }

  bool putBytes(const char* key, const void* src, size_t len) const {
    Preferences p;
    if (!p.begin(nvsNs, false)) return false;
    bool ok = (p.putBytes(key, src, len) == len);
    p.end();
    return ok;
  }

  template <typename Fn>
  bool readSession(Fn&& fn) const {
    Preferences p;
    if (!p.begin(nvsNs, true)) return false;
    fn(p);
    p.end();
    return true;
  }

  template <typename Fn>
  bool writeSession(Fn&& fn) const {
    Preferences p;
    if (!p.begin(nvsNs, false)) return false;
    fn(p);
    p.end();
    return true;
  }

private:
  const char* nvsNs;
};

} // namespace mc
