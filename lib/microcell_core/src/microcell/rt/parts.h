#pragma once
#include <cstdio>
#include <cstring>
#include <functional>

#include "console.h"

// A device's optional parts, pure: each by name (screen, touch, wifi; an engine's pads, reverb, drums), on or off,
// so each one's cost is measured by itself: with every part off ("baseline") what is left is the chip and the
// sound's core, then one part on at a time. The device reads a part's flag where it runs it (cheap from any task)
// or gives a setter that does more (a radio stopped, a clock lowered). Not kept: a restart has them all on again.
// The console's commands (attach): "parts", "off NAME..|all", "on NAME..|all", "only NAME..", "baseline".
// Part of microcell's realtime backbone (rt/): meter, governor, parts, console, probe, report.
namespace mc::rt {

class Parts {
public:
  static constexpr int MAX = 24;
  using Set = std::function<void(bool on)>;

  // A part, on at first; its index (-1 past MAX). `set` (optional) runs as it turns on or off.
  int add(const char* name, const char* what, Set set = nullptr) {
    if (count_ >= MAX) return -1;
    part_[count_] = {name, what, true, std::move(set)};
    return count_++;
  }
  bool on(int i) const { return i >= 0 && i < count_ && part_[i].on; }
  int find(const char* name) const {
    for (int i = 0; i < count_; ++i)
      if (std::strcmp(part_[i].name, name) == 0) return i;
    return -1;
  }
  bool set(int i, bool on) {
    if (i < 0 || i >= count_) return false;
    if (part_[i].on != on) {
      part_[i].on = on;
      if (part_[i].set) part_[i].set(on);
    }
    return true;
  }
  bool set(const char* name, bool on) { return set(find(name), on); }
  void all(bool on) {
    for (int i = 0; i < count_; ++i) set(i, on);
  }
  int count() const { return count_; }
  const char* name(int i) const { return i >= 0 && i < count_ ? part_[i].name : ""; }
  const char* what(int i) const { return i >= 0 && i < count_ ? part_[i].what : ""; }

  // "screen touch -reverb": the parts on now, a line
  void describe(char* out, size_t size) const {
    size_t n = 0;
    out[0] = '\0';
    for (int i = 0; i < count_ && n + 1 < size; ++i)
      n += static_cast<size_t>(std::snprintf(out + n, size - n, "%s%s%s", i ? " " : "", part_[i].on ? "" : "-", part_[i].name));
  }

  void attach(Console& c) {
    c.add("parts", "", "the optional parts, each on or off", [this, &c](const Console::Args&) {
      for (int i = 0; i < count_; ++i) c.printf("part %-8s %s: %s", part_[i].name, part_[i].on ? "on " : "off", part_[i].what);
    });
    c.add("on", "NAME..|all", "turns parts on", [this, &c](const Console::Args& a) { many(c, a, true); });
    c.add("off", "NAME..|all", "turns parts off", [this, &c](const Console::Args& a) { many(c, a, false); });
    c.add("only", "NAME..", "these parts on, every other one off", [this, &c](const Console::Args& a) {
      all(false);
      many(c, a, true);
    });
    c.add("baseline", "", "every optional part off: the chip and the sound's core alone", [this, &c](const Console::Args&) {
      all(false);
      said(c);
    });
  }

private:
  struct Part {
    const char* name = "";
    const char* what = "";
    bool on = true;
    Set set;
  };
  void many(Console& c, const Console::Args& a, bool on) {
    for (int w = 1; w < a.count; ++w) {
      if (std::strcmp(a[w], "all") == 0) all(on);
      else if (!set(a[w], on)) c.printf("has no part \"%s\" (parts lists them)", a[w]);
    }
    said(c);
  }
  void said(Console& c) const {
    char l[160];
    describe(l, sizeof(l));
    c.printf("parts: %s", l);
  }
  Part part_[MAX];
  int count_ = 0;
};

}  // namespace mc::rt
