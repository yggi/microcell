#pragma once
#include <cstdio>

#include "console.h"
#include "governor.h"
#include "meter.h"

// A meter's report and a governor's state as console lines, pure, the same on every device:
//   voxcell sound: 750 blocks of 1333 us (562/s), mean 1031 us 77.3%, worst 2124 us while drawing; 3 over, 0 underruns
//   voxcell sound   pads      120 us  9.0%  worst  240 us
//   voxcell governor: ok, load 77%, nothing shed; 0 underruns, 0 shed, 0 given back
// Part of microcell's realtime backbone (rt/): meter, governor, parts, console, probe, report.
namespace mc::rt {

// A block section by section (its biggest four of the block's own, then its time in none of them), as a line:
//   voxcell sound stall 9543 us while drawing, 2 s ago: press 2900, voice 520, reverb 90, pads 40; 5800 in none; 3 allocations
inline void printBlock(Console& c, const Report& frame, const Block& b, const char* what, uint64_t nowUs = 0) {
  int top[4] = {-1, -1, -1, -1};
  for (size_t s = 0; s < frame.sections; ++s) {
    if (frame.within[s] >= 0 || !b.section[s]) continue;
    for (int k = 0; k < 4; ++k)
      if (top[k] < 0 || b.section[s] > b.section[top[k]]) {
        for (int j = 3; j > k; --j) top[j] = top[j - 1];
        top[k] = static_cast<int>(s);
        break;
      }
  }
  char l[160];
  size_t n = 0;
  l[0] = '\0';
  for (int k = 0; k < 4 && top[k] >= 0 && n + 1 < sizeof(l); ++k)
    n += static_cast<size_t>(std::snprintf(l + n, sizeof(l) - n, "%s%s %lu", k ? ", " : "", frame.names[top[k]],
                                           static_cast<unsigned long>(b.section[top[k]])));
  char ago[24] = "";
  if (nowUs > b.at) std::snprintf(ago, sizeof(ago), ", %.1f s ago", static_cast<double>(nowUs - b.at) / 1e6);
  char counted[40] = "";
  if (frame.counter) std::snprintf(counted, sizeof(counted), "; %lu %s", static_cast<unsigned long>(b.counted), frame.counter);
  c.printf("%s %s %lu us while %s%s: %s; %lu in none%s", frame.name, what, static_cast<unsigned long>(b.us), b.doing ? b.doing : "?", ago, l,
           static_cast<unsigned long>(frame.unaccounted(b)), counted);
}

// A meter's last stalls (blocks over its stall time), oldest first
template <class M> void printStalls(Console& c, const M& m) {
  Block b[M::STALLS];
  const int n = m.stalls(b, M::STALLS);
  const Report frame = m.frame();
  c.printf("%s: %lu stalls (blocks of %lu us or more) since the start%s", m.name(), static_cast<unsigned long>(m.stallCount()),
           static_cast<unsigned long>(m.stallUs()), n ? "; the last:" : "");
  const uint64_t now = m.now();
  for (int i = 0; i < n; ++i) printBlock(c, frame, b[i], "stall", now);
}

inline void printReport(Console& c, const Report& r, bool sections = true) {
  if (!r.answered) {
    c.printf("%s: no answer from its task (stalled, or not started)", r.name);
    return;
  }
  const float of = r.budgetUs ? 100.0f / static_cast<float>(r.budgetUs) : 0.0f;
  c.printf("%s: %lu blocks of %lu us (%.0f/s), mean %lu us %.1f%%, worst %lu us%s%s; %lu over, %lu underruns", r.name,
           static_cast<unsigned long>(r.blocks), static_cast<unsigned long>(r.budgetUs), static_cast<double>(r.rate()),
           static_cast<unsigned long>(r.meanUs()), static_cast<double>(of * static_cast<float>(r.meanUs())),
           static_cast<unsigned long>(r.block.worstUs), r.worstWhile ? " while " : "", r.worstWhile ? r.worstWhile : "",
           static_cast<unsigned long>(r.over), static_cast<unsigned long>(r.underruns));
  if (r.stalls) c.printf("%s: %lu stalls", r.name, static_cast<unsigned long>(r.stalls));
  if (r.blocks && r.worst.us) printBlock(c, r, r.worst, "worst");
  if (!sections) return;
  for (size_t s = 0; s < r.sections; ++s) {
    if (!r.section[s].count) continue;
    c.printf("%s   %-12s %5lu us %5.1f%%  worst %5lu us", r.name, r.names[s], static_cast<unsigned long>(r.meanUs(s)),
             static_cast<double>(of * static_cast<float>(r.meanUs(s))), static_cast<unsigned long>(r.section[s].worstUs));
  }
}

inline void printGovernor(Console& c, const Governor& g) {
  char shed[96];
  size_t n = 0;
  shed[0] = '\0';
  for (int s = 0; s < g.count() && n + 1 < sizeof(shed); ++s)
    if (const int k = g.shedOf(s))
      n += static_cast<size_t>(std::snprintf(shed + n, sizeof(shed) - n, "%s%s x%d", n ? ", " : "", g.stepName(s), k));
  c.printf("governor: %s%s, load %.0f%%, %s%s; %lu underruns, %lu shed, %lu given back%s%s", healthWord(g.health()),
           g.automatic ? "" : " (held)", static_cast<double>(g.load() * 100), n ? "shed " : "nothing shed", shed,
           static_cast<unsigned long>(g.underruns()), static_cast<unsigned long>(g.sheds()), static_cast<unsigned long>(g.restores()),
           g.lastChange()[0] ? "; last: " : "", g.lastChange());
}

}  // namespace mc::rt
