#pragma once
// The files a host reaches (files.h) on an Arduino file system: a card, or the flash.
#include <Arduino.h>
#include <FS.h>

#include <algorithm>
#include <functional>

#include "files.h"

namespace mc::files {

class FsDisk : public Disk {
public:
  // `at` gives the file system, or null while there is none; `room` how many bytes are free on it
  FsDisk(std::function<fs::FS*()> at, std::function<uint64_t()> room) : at(std::move(at)), room(std::move(room)) {}

  bool there() override { return at() != nullptr; }
  bool list(const std::string& folder, std::vector<Entry>& out) override {
    File dir = at()->open(folder.c_str());
    if (!dir || !dir.isDirectory()) return false;
    for (File f = dir.openNextFile(); f; f = dir.openNextFile()) {
      Entry e;
      e.name = f.name();
      const size_t slash = e.name.find_last_of('/');
      if (slash != std::string::npos) e.name.erase(0, slash + 1);
      if (e.name.empty()) continue;
      e.folder = f.isDirectory();
      e.size = e.folder ? 0 : static_cast<uint32_t>(f.size());
      out.push_back(std::move(e));
    }
    std::sort(out.begin(), out.end(), [](const Entry& a, const Entry& b) { return a.name < b.name; });
    return true;
  }
  bool size(const std::string& path, uint32_t& bytes) override {
    if (!at()->exists(path.c_str())) return false;
    File f = at()->open(path.c_str(), FILE_READ);
    if (!f || f.isDirectory()) return false;
    bytes = static_cast<uint32_t>(f.size());
    return true;
  }
  bool read(const std::string& path, Bytes& out) override {
    File f = at()->open(path.c_str(), FILE_READ);
    if (!f || f.isDirectory()) return false;
    out.resize(f.size());
    return f.read(out.data(), out.size()) == out.size();
  }
  // Written beside its place and read back, then put there
  bool write(const std::string& path, const Bytes& data) override {
    fs::FS& f = *at();
    const std::string folder = path.substr(0, path.find_last_of('/')), tmp = folder + "/.arriving.tmp";
    for (size_t k = path.find('/', 1); k != std::string::npos; k = path.find('/', k + 1)) {
      const std::string part = path.substr(0, k);
      if (!f.exists(part.c_str()) && !f.mkdir(part.c_str())) return false;
    }
    {
      File out = f.open(tmp.c_str(), FILE_WRITE);
      if (!out) return false;
      const bool whole = out.write(data.data(), data.size()) == data.size();
      out.close();
      Bytes back;
      if (!whole || !read(tmp, back) || back != data) return f.remove(tmp.c_str()), false;
    }
    // (in one step where the file system replaces what is there, as LittleFS does and a card's FAT doesn't)
    if (f.rename(tmp.c_str(), path.c_str())) return true;
    if (f.remove(path.c_str()) && f.rename(tmp.c_str(), path.c_str())) return true;
    return f.remove(tmp.c_str()), false;
  }
  bool erase(const std::string& path) override {
    fs::FS& f = *at();
    if (!f.exists(path.c_str())) return true;
    bool folder = false;
    {
      File what = f.open(path.c_str());
      folder = what && what.isDirectory();
    }
    return folder ? f.rmdir(path.c_str()) : f.remove(path.c_str());
  }
  uint32_t freeBytes() override {
    const uint64_t n = room();
    return static_cast<uint32_t>(n > UINT32_MAX ? UINT32_MAX : n);
  }

private:
  std::function<fs::FS*()> at;
  std::function<uint64_t()> room;
};

}  // namespace mc::files
