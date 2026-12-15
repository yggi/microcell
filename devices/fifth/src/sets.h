#pragma once
// fifth's sets on its card: /sets/<name>.json, one file a set (lib microcell/brain/set.h has the
// format), and a layout on the card that overrides the built-in one (/layouts/face.json), so a face
// can be tried without a flash. The card is read and written on core 1, never by the brain's task.
#include <Arduino.h>
#include <FS.h>
#include <algorithm>
#include <string>
#include <vector>

#include <microcell/brain/set.h>
#include <microcell/log.h>

#include "card.h"
#include "rtc_clock.h"

namespace fifth {
namespace sets {

static constexpr const char* DIR = "/sets";
static constexpr const char* LAYOUT = "/layouts/face.json";

inline std::string pathOf(const std::string& name) { return std::string(DIR) + "/" + name + ".json"; }

// The card, mounted at boot. False (with card::notMountedWhy()) when there is none to use.
inline bool begin() {
  if (!card::mount()) {
    mc::logPrintf("fifth sets: %s", card::notMountedWhy());
    return false;
  }
  fs::FS& f = *card::fs();
  if (!f.exists(DIR)) f.mkdir(DIR);
  mc::logPrintf("fifth sets: card %s, %llu MB", card::way(), static_cast<unsigned long long>(card::sizeMb()));
  return true;
}

inline bool ready() { return card::fs() != nullptr; }

// The sets on the card, by name, newest name first (names start with their date).
inline std::vector<std::string> list() {
  std::vector<std::string> out;
  if (!ready()) return out;
  File dir = card::fs()->open(DIR);
  if (!dir || !dir.isDirectory()) return out;
  for (File f = dir.openNextFile(); f; f = dir.openNextFile()) {
    std::string n = f.name();
    const auto slash = n.find_last_of('/');
    if (slash != std::string::npos) n = n.substr(slash + 1);
    if (!f.isDirectory() && n.size() > 5 && n.compare(n.size() - 5, 5, ".json") == 0 && n[0] != '.')
      out.push_back(n.substr(0, n.size() - 5));
  }
  std::sort(out.begin(), out.end(), [](const std::string& a, const std::string& b) { return a > b; });
  return out;
}

inline bool readFile(const std::string& path, std::string& text) {
  if (!ready()) return false;
  File f = card::fs()->open(path.c_str(), FILE_READ);
  if (!f || f.isDirectory()) return false;
  text.clear();
  text.reserve(f.size());
  char buf[512];
  for (int n; (n = f.read(reinterpret_cast<uint8_t*>(buf), sizeof(buf))) > 0;) text.append(buf, static_cast<size_t>(n));
  return true;
}

// Writes the set beside its file, then puts it in place: a pulled card leaves the old set whole.
inline bool save(const std::string& name, const std::string& text, std::string& err) {
  if (!ready()) {
    err = card::notMountedWhy();
    return false;
  }
  fs::FS& f = *card::fs();
  const std::string path = pathOf(name), tmp = std::string(DIR) + "/.saving.tmp";
  File out = f.open(tmp.c_str(), FILE_WRITE);
  if (!out) {
    err = "the card refused a new file";
    return false;
  }
  const bool ok = out.write(reinterpret_cast<const uint8_t*>(text.data()), text.size()) == text.size();
  out.close();
  if (!ok) {
    f.remove(tmp.c_str());
    err = "the card is full or failed while writing";
    return false;
  }
  if (f.exists(path.c_str())) f.remove(path.c_str());
  if (!f.rename(tmp.c_str(), path.c_str())) {
    err = "the card refused to rename the file";
    return false;
  }
  return true;
}

inline bool load(const std::string& name, mc::brain::Set& set, std::string& err) {
  std::string text;
  if (!readFile(pathOf(name), text)) {
    err = ready() ? "no such set on the card" : card::notMountedWhy();
    return false;
  }
  return mc::brain::readSet(text, set, err);
}

// A new set's name: the clock's date and minute ("2026-12-15 0612"), or "set N" without one; never
// one the card holds.
inline std::string newName() {
  m5::rtc_datetime_t dt;
  std::string base;
  if (rtc::now(dt)) {
    char b[24];
    std::snprintf(b, sizeof(b), "%04d-%02d-%02d %02d%02d", dt.date.year, dt.date.month, dt.date.date, dt.time.hours,
                  dt.time.minutes);
    base = b;
  } else {
    base = "set";
  }
  const auto have = list();
  auto taken = [&](const std::string& n) { return std::find(have.begin(), have.end(), n) != have.end(); };
  if (base != "set" && !taken(base)) return base;
  for (int i = 2; i < 1000; ++i) {
    const std::string n = base + " " + std::to_string(i);
    if (!taken(n)) return n;
  }
  return base + " x";
}

}  // namespace sets
}  // namespace fifth
