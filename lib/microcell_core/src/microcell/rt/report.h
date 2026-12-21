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
