#pragma once
// In-memory NVS for tools/companion_golden: every run starts empty, as a fresh device does.
#include <cstring>
#include <map>
#include <string>
#include <vector>
class Preferences {
public:
  bool begin(const char* ns, bool = false) { ns_ = ns; return true; }
  void end() {}
  size_t getBytes(const char* k, void* dst, size_t len) {
    auto it = store().find(key(k));
    if (it == store().end() || it->second.size() != len) return 0;
    std::memcpy(dst, it->second.data(), len);
    return len;
  }
  size_t putBytes(const char* k, const void* src, size_t len) {
    auto& v = store()[key(k)];
    v.assign(static_cast<const uint8_t*>(src), static_cast<const uint8_t*>(src) + len);
    return len;
  }
  template <typename T> T get(const char* k, T def) { T v; return getBytes(k, &v, sizeof v) ? v : def; }
  template <typename T> size_t put(const char* k, T v) { return putBytes(k, &v, sizeof v); }
  uint8_t getUChar(const char* k, uint8_t d = 0) { return get(k, d); }
  size_t putUChar(const char* k, uint8_t v) { return put(k, v); }
  bool getBool(const char* k, bool d = false) { return get(k, d); }
  size_t putBool(const char* k, bool v) { return put(k, v); }
  int32_t getInt(const char* k, int32_t d = 0) { return get(k, d); }
  size_t putInt(const char* k, int32_t v) { return put(k, v); }
  uint32_t getUInt(const char* k, uint32_t d = 0) { return get(k, d); }
  size_t putUInt(const char* k, uint32_t v) { return put(k, v); }
  uint16_t getUShort(const char* k, uint16_t d = 0) { return get(k, d); }
  size_t putUShort(const char* k, uint16_t v) { return put(k, v); }
  bool isKey(const char* k) { return store().count(key(k)) > 0; }
  bool remove(const char* k) { return store().erase(key(k)) > 0; }
private:
  std::string ns_;
  std::string key(const char* k) const { return ns_ + "/" + k; }
  static std::map<std::string, std::vector<uint8_t>>& store() { static std::map<std::string, std::vector<uint8_t>> s; return s; }
};
