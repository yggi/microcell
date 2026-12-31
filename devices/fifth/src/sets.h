#pragma once
// fifth's smaller files on its card: patterns in /patterns/<name>.json (microcell/brain/pattern.h); patches in
// /patches/<what plays them>/<name>.json (microcell/brain/patch.h); the Touch page's
// presets in /touch/presets.json (microcell/brain/touch_presets.h); and a layout on
// the card that overrides the built-in one (/layouts/face.json), so a face can be tried without a
// flash; and the sets saved before there were songs (songs.h), /sets/<name>.json (microcell/brain/set.h), read alone.
// These are read and written on core 1, never by the brain's task; a host reaches the same files by
// path through the card's task (card_files.h).
#include <Arduino.h>
#include <FS.h>
#include <algorithm>
#include <string>
#include <vector>

#include <microcell/brain/patch.h>
#include <microcell/brain/pattern.h>
#include <microcell/brain/set.h>
#include <microcell/log.h>

#include "card.h"
#include "rtc_clock.h"

namespace fifth {
namespace sets {

static constexpr const char* DIR = "/sets";
static constexpr const char* PATTERNS = "/patterns";
static constexpr const char* PATCHES = "/patches";
static constexpr const char* PLAYING = "/sets/.playing.json";
static constexpr const char* TOUCH = "/touch/presets.json";
static constexpr const char* LAYOUT = "/layouts/face.json";

// The folder of the patches one kind of track plays.
inline std::string patchDir(mc::brain::PatchFor what) {
  return std::string(PATCHES) + "/" + mc::brain::PATCH_FOR[static_cast<uint8_t>(what)];
}

inline std::string pathOf(const std::string& name, const char* dir = DIR) { return std::string(dir) + "/" + name + ".json"; }

// The card, mounted at boot. False (with card::notMountedWhy()) when there is none to use.
inline bool begin() {
  if (!card::mount()) {
    mc::logPrintf("fifth sets: %s", card::notMountedWhy());
    return false;
  }
  fs::FS& f = *card::fs();
  if (!f.exists(DIR)) f.mkdir(DIR);
  if (!f.exists("/songs")) f.mkdir("/songs");
  if (!f.exists("/scenes")) f.mkdir("/scenes");
  if (!f.exists(PATTERNS)) f.mkdir(PATTERNS);
  if (!f.exists(PATCHES)) f.mkdir(PATCHES);
  if (!f.exists("/touch")) f.mkdir("/touch");
  for (uint8_t i = 0; i < static_cast<uint8_t>(mc::brain::PatchFor::COUNT); ++i) {
    const std::string dir = patchDir(static_cast<mc::brain::PatchFor>(i));
    if (!f.exists(dir.c_str())) f.mkdir(dir.c_str());
  }
  mc::logPrintf("fifth sets: card %s, %llu MB", card::way(), static_cast<unsigned long long>(card::sizeMb()));
  return true;
}

inline bool ready() { return card::fs() != nullptr; }

// The sets on the card (or the patterns), by name, newest name first (a new set's name starts with
// its date).
inline std::vector<std::string> list(const char* in = DIR) {
  std::vector<std::string> out;
  if (!ready()) return out;
  File dir = card::fs()->open(in);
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

inline bool exists(const std::string& name, const char* dir = DIR) { return ready() && card::fs()->exists(pathOf(name, dir).c_str()); }

// Writes the file beside its place, then puts it there: a pulled card leaves the old one whole.
inline bool writeFile(const std::string& path, const std::string& text, std::string& err) {
  if (!ready()) {
    err = card::notMountedWhy();
    return false;
  }
  fs::FS& f = *card::fs();
  const std::string tmp = path.substr(0, path.find_last_of('/')) + "/.saving.tmp";  // beside it, on the same folder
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

inline bool save(const std::string& name, const std::string& text, std::string& err, const char* dir = DIR) {
  return writeFile(pathOf(name, dir), text, err);
}

inline bool load(const std::string& name, mc::brain::Set& set, std::string& err) {
  std::string text;
  if (!readFile(pathOf(name), text)) {
    err = ready() ? "no such set on the card" : card::notMountedWhy();
    return false;
  }
  return mc::brain::readSet(text, set, err);
}

// A new song's name: the clock's date and minute ("2026-12-15 0612"), or `without` and a number without one; never
// one the card holds.
inline std::string newName(const std::vector<std::string>& have, const char* without) {
  m5::rtc_datetime_t dt;
  std::string base;
  if (rtc::now(dt)) {
    char b[24];
    std::snprintf(b, sizeof(b), "%04d-%02d-%02d %02d%02d", dt.date.year, dt.date.month, dt.date.date, dt.time.hours,
                  dt.time.minutes);
    base = b;
  } else {
    base = without;
  }
  auto taken = [&](const std::string& n) { return std::find(have.begin(), have.end(), n) != have.end(); };
  if (base != without && !taken(base)) return base;
  for (int i = 2; i < 1000; ++i) {
    const std::string n = base + " " + std::to_string(i);
    if (!taken(n)) return n;
  }
  return base + " x";
}

inline bool loadPattern(const std::string& name, mc::brain::Pattern& p, std::string& err) {
  std::string text;
  if (!readFile(pathOf(name, PATTERNS), text)) {
    err = ready() ? "no such pattern on the card" : card::notMountedWhy();
    return false;
  }
  return mc::brain::readPattern(text, p, err);
}

inline bool loadPatch(const std::string& name, mc::brain::PatchFor what, mc::brain::Patch& p, std::string& err) {
  std::string text;
  if (!readFile(pathOf(name, patchDir(what).c_str()), text)) {
    err = ready() ? "no such patch on the card" : card::notMountedWhy();
    return false;
  }
  if (!mc::brain::readPatch(text, p, err)) return false;
  if (p.what == what) return true;
  err = std::string("a patch for ") + mc::brain::PATCH_FOR[static_cast<uint8_t>(p.what)] + " in another's folder";
  return false;
}

}  // namespace sets
}  // namespace fifth
