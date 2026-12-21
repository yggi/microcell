#pragma once
#include <cstddef>
#include <cstdint>

// Where a realtime engine's hot data goes (wave tables, delay lines: what every frame reads), the library's own
// instead of each device's. The policy, pure: fast memory (the ESP32's internal RAM) while `keep` bytes of it would
// stay free, else slow (PSRAM, which an RGB panel's DMA keeps busy). A host builds its tables with `keep` at its
// most (all of them slow), then moves those its notes read most into fast memory (cells' Voice::warm, the middle
// of its notes' range first) with `keep` at what it can spare: by heat, not by the order they were built in.
// A board's cells library takes it as its MC_CELLS_HOT_MALLOC (a device defines the two functions it names, each
// calling hot() and letGo()).
// Part of microcell's realtime backbone (rt/): meter, governor, memory, arena, place, parts, console, probe, report.
namespace mc::rt::place {

struct Stats {
  size_t fast = 0, slow = 0;  // bytes placed in each (less those let go)
  uint32_t failed = 0;        // neither had room
};

// Fast memory for `bytes`, given how much of it is free and what must stay free
inline bool wantsFast(size_t bytes, size_t freeFast, size_t keep) { return keep < SIZE_MAX && freeFast > bytes + keep; }

}  // namespace mc::rt::place

#ifdef ESP_PLATFORM
#include <esp_heap_caps.h>
#include <esp_memory_utils.h>

namespace mc::rt::place {

inline size_t keep = 32 * 1024;  // internal RAM left free (SIZE_MAX: everything to PSRAM)
inline Stats stats;

inline bool isFast(const void* p) { return p && esp_ptr_internal(p); }

inline void* hot(size_t bytes) {
  if (wantsFast(bytes, heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT), keep))
    if (void* p = heap_caps_malloc(bytes, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT)) return stats.fast += heap_caps_get_allocated_size(p), p;
  void* p = heap_caps_malloc(bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (p) stats.slow += heap_caps_get_allocated_size(p);
  else ++stats.failed;
  return p;
}
inline void letGo(void* p) {
  if (!p) return;
  const size_t n = heap_caps_get_allocated_size(p);
  (isFast(p) ? stats.fast : stats.slow) -= n;
  heap_caps_free(p);
}

}  // namespace mc::rt::place
#endif  // ESP_PLATFORM
