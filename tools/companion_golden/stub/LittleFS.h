#pragma once
// No file system on the host: the Cells slot is never saved or restored, as on a blank device.
#include <cstddef>
#include <cstdint>
#define FILE_READ "r"
#define FILE_WRITE "w"
class File {
public:
  explicit operator bool() const { return false; }
  size_t write(const uint8_t*, size_t) { return 0; }
  size_t read(uint8_t*, size_t) { return 0; }
  size_t size() const { return 0; }
  void close() {}
};
class LittleFSFS {
public:
  bool begin(bool = false) { return false; }
  bool exists(const char*) { return false; }
  File open(const char*, const char*) { return File(); }
  bool remove(const char*) { return false; }
};
inline LittleFSFS LittleFS;
