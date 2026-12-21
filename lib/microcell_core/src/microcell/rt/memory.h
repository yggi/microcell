#pragma once
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstdio>

#include "console.h"

// A device's memory, for its telemetry: each heap (internal RAM, PSRAM) its free bytes, the least it has had free
// since the start, its largest free block (what one allocation can get: free less largest is fragmentation), its
// blocks; the allocations each core made and let go (counted by wrapping malloc and its kin at link time:
// MC_RT_COUNT_ALLOCATIONS below), so what a realtime task allocates shows (it shouldn't, a block at a time: malloc
// takes a lock core 0 may hold) and what it keeps (bytes allocated less bytes let go) grows or holds; each task's
// stack left at its lowest.
// Pure (Memory, its lines); the ESP32's reading of it under ESP_PLATFORM.
// Part of microcell's realtime backbone (rt/): meter, governor, memory, parts, console, probe, report.
namespace mc::rt {

struct Heap {
  uint32_t freeB = 0, allocatedB = 0, largestB = 0, minFreeB = 0, blocks = 0;
  // the free bytes no single allocation can have, of the free bytes, in percent
  int fragmentation() const { return freeB ? static_cast<int>(100 - 100.0 * largestB / freeB + 0.5) : 0; }
};

struct Allocs {
  uint32_t allocs = 0, frees = 0, failed = 0, bytesIn = 0, bytesOut = 0;
  uint32_t heapUs = 0;  // time in the heap's calls (malloc, free...), microseconds
  int32_t kept() const { return static_cast<int32_t>(bytesIn - bytesOut); }  // allocated less let go (wraps: a difference)
  Allocs operator-(const Allocs& o) const {
    return {allocs - o.allocs, frees - o.frees, failed - o.failed, bytesIn - o.bytesIn, bytesOut - o.bytesOut, heapUs - o.heapUs};
  }
};

struct Memory {
  static constexpr int TASKS = 8;
  uint64_t atUs = 0;
  Heap internal, psram;
  bool counted = false;  // the allocations are counted (MC_RT_COUNT_ALLOCATIONS)
  Allocs core[2];
  int tasks = 0;
  struct Task {
    const char* name = "";
    uint32_t stackFree = 0;  // bytes, at its lowest
  } task[TASKS];
};

// The memory as lines; with `since` (an earlier reading), what changed since
inline void printMemory(Console& c, const Memory& m, const Memory* since = nullptr) {
  const auto heap = [&](const char* name, const Heap& h, const Heap* was) {
    char d[48] = "";
    if (was) std::snprintf(d, sizeof(d), " (%+ld B since)", static_cast<long>(h.freeB) - static_cast<long>(was->freeB));
    c.printf("memory %s: %lu B free%s, at least %lu B since the start, largest block %lu B (%d%% fragmented), %lu B in %lu blocks",
             name, static_cast<unsigned long>(h.freeB), d, static_cast<unsigned long>(h.minFreeB), static_cast<unsigned long>(h.largestB),
             h.fragmentation(), static_cast<unsigned long>(h.allocatedB), static_cast<unsigned long>(h.blocks));
  };
  heap("internal", m.internal, since ? &since->internal : nullptr);
  heap("psram", m.psram, since ? &since->psram : nullptr);
  if (m.counted)
    for (int k = 0; k < 2; ++k) {
      const Allocs a = since ? m.core[k] - since->core[k] : m.core[k];
      const double s = since && m.atUs > since->atUs ? static_cast<double>(m.atUs - since->atUs) / 1e6 : 0;
      c.printf("memory core %d: %lu allocations, %lu let go, %+ld B kept, %lu failed%s", k, static_cast<unsigned long>(a.allocs),
               static_cast<unsigned long>(a.frees), static_cast<long>(a.kept()), static_cast<unsigned long>(a.failed),
               since ? "" : " (since the start)");
      if (s > 0) c.printf("memory core %d: %.1f allocations a second over %.1f s, %lu us in the heap's calls (%.2f%% of the core)", k, a.allocs / s, s,
                          static_cast<unsigned long>(a.heapUs), a.heapUs / (s * 1e4));
    }
  else c.printf("memory: allocations not counted (MC_RT_COUNT_ALLOCATIONS and -Wl,--wrap=malloc...)");
  for (int t = 0; t < m.tasks; ++t)
    c.printf("memory task %s: %lu B of stack left at its lowest", m.task[t].name, static_cast<unsigned long>(m.task[t].stackFree));
}

}  // namespace mc::rt

#ifdef ESP_PLATFORM
#include <esp_cpu.h>
#include <esp_heap_caps.h>
#include <esp_rom_sys.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

namespace mc::rt::memory {

struct Counters {
  std::atomic<uint32_t> allocs{0}, frees{0}, failed{0}, bytesIn{0}, bytesOut{0};
  std::atomic<uint32_t> ticks{0};  // CPU cycles in the heap's calls, in 64s (wraps after about 19 minutes at 240 MHz)
};
inline Counters counters[2];
inline bool counting = false;  // set by MC_RT_COUNT_ALLOCATIONS's first call

// Core 1's allocations and frees so far: a meter's counter (Meter::setCounter), each block's own
inline uint32_t core1Events() {
  return counters[1].allocs.load(std::memory_order_relaxed) + counters[1].frees.load(std::memory_order_relaxed);
}

inline Heap heapOf(uint32_t caps) {
  multi_heap_info_t i;
  heap_caps_get_info(&i, caps);
  Heap h;
  h.freeB = static_cast<uint32_t>(i.total_free_bytes), h.allocatedB = static_cast<uint32_t>(i.total_allocated_bytes);
  h.largestB = static_cast<uint32_t>(i.largest_free_block), h.minFreeB = static_cast<uint32_t>(i.minimum_free_bytes);
  h.blocks = static_cast<uint32_t>(i.allocated_blocks);
  return h;
}

// Now: the heaps, the counts, and the stacks of `n` tasks (null handles skipped)
inline Memory read(const TaskHandle_t* tasks = nullptr, int n = 0) {
  Memory m;
  m.atUs = static_cast<uint64_t>(esp_timer_get_time());
  m.internal = heapOf(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
  m.psram = heapOf(MALLOC_CAP_SPIRAM);
  m.counted = counting;
  for (int k = 0; k < 2; ++k) {
    Counters& c = counters[k];
    m.core[k] = {c.allocs.load(), c.frees.load(), c.failed.load(), c.bytesIn.load(), c.bytesOut.load(),
                 static_cast<uint32_t>(static_cast<uint64_t>(c.ticks.load()) * 64 / esp_rom_get_cpu_ticks_per_us())};
  }
  for (int t = 0; t < n && m.tasks < Memory::TASKS; ++t) {
    if (!tasks[t]) continue;
    // (in bytes on the ESP32's FreeRTOS, whose stack is counted in bytes)
    m.task[m.tasks++] = {pcTaskGetName(tasks[t]), static_cast<uint32_t>(uxTaskGetStackHighWaterMark(tasks[t]))};
  }
  return m;
}

// (each wrapped call timed by the CPU's cycle counter: what the heap costs a realtime task, its lock waits included)
inline uint32_t cycles() { return esp_cpu_get_cycle_count(); }
inline void spent(uint32_t from) {
  counters[xPortGetCoreID() & 1].ticks.fetch_add((cycles() - from) >> 6, std::memory_order_relaxed);
}

inline void counted(void* p, size_t asked) {
  Counters& c = counters[xPortGetCoreID() & 1];
  counting = true;
  if (!p) {
    if (asked) c.failed.fetch_add(1, std::memory_order_relaxed);
    return;
  }
  c.allocs.fetch_add(1, std::memory_order_relaxed);
  c.bytesIn.fetch_add(static_cast<uint32_t>(heap_caps_get_allocated_size(p)), std::memory_order_relaxed);
}
inline void letGo(void* p) {
  if (!p) return;
  Counters& c = counters[xPortGetCoreID() & 1];
  c.frees.fetch_add(1, std::memory_order_relaxed);
  c.bytesOut.fetch_add(static_cast<uint32_t>(heap_caps_get_allocated_size(p)), std::memory_order_relaxed);
}

}  // namespace mc::rt::memory

// In one source file of a device that links with -Wl,--wrap=malloc,--wrap=free,--wrap=calloc,--wrap=realloc,
// --wrap=_malloc_r,--wrap=_free_r,--wrap=_calloc_r,--wrap=_realloc_r: every allocation through them counted, by
// core (heap_caps_malloc's own callers aren't: a board's placements, the drivers').
#define MC_RT_COUNT_ALLOCATIONS()                                                          \
  extern "C" {                                                                             \
  void* __real_malloc(size_t);                                                             \
  void __real_free(void*);                                                                 \
  void* __real_calloc(size_t, size_t);                                                     \
  void* __real_realloc(void*, size_t);                                                     \
  void* __real__malloc_r(struct _reent*, size_t);                                          \
  void __real__free_r(struct _reent*, void*);                                              \
  void* __real__calloc_r(struct _reent*, size_t, size_t);                                  \
  void* __real__realloc_r(struct _reent*, void*, size_t);                                  \
  void* __wrap_malloc(size_t n) { const uint32_t t_ = mc::rt::memory::cycles();\
    void* p = __real_malloc(n);                                                            \
    mc::rt::memory::counted(p, n), mc::rt::memory::spent(t_);\
    return p;                                                                              \
  }                                                                                        \
  void __wrap_free(void* p) { const uint32_t t_ = mc::rt::memory::cycles();\
    mc::rt::memory::letGo(p);                                                              \
    __real_free(p), mc::rt::memory::spent(t_);                                                                       \
  }                                                                                        \
  void* __wrap_calloc(size_t n, size_t k) { const uint32_t t_ = mc::rt::memory::cycles();\
    void* p = __real_calloc(n, k);                                                         \
    mc::rt::memory::counted(p, n * k), mc::rt::memory::spent(t_);\
    return p;                                                                              \
  }                                                                                        \
  void* __wrap_realloc(void* old, size_t n) { const uint32_t t_ = mc::rt::memory::cycles();\
    mc::rt::memory::letGo(old);                                                            \
    void* p = __real_realloc(old, n);                                                      \
    mc::rt::memory::counted(p, n), mc::rt::memory::spent(t_);\
    return p;                                                                              \
  }                                                                                        \
  void* __wrap__malloc_r(struct _reent* r, size_t n) { const uint32_t t_ = mc::rt::memory::cycles();\
    void* p = __real__malloc_r(r, n);                                                      \
    mc::rt::memory::counted(p, n), mc::rt::memory::spent(t_);\
    return p;                                                                              \
  }                                                                                        \
  void __wrap__free_r(struct _reent* r, void* p) { const uint32_t t_ = mc::rt::memory::cycles();\
    mc::rt::memory::letGo(p);                                                              \
    __real__free_r(r, p), mc::rt::memory::spent(t_);\
  }                                                                                        \
  void* __wrap__calloc_r(struct _reent* r, size_t n, size_t k) { const uint32_t t_ = mc::rt::memory::cycles();\
    void* p = __real__calloc_r(r, n, k);                                                   \
    mc::rt::memory::counted(p, n * k), mc::rt::memory::spent(t_);\
    return p;                                                                              \
  }                                                                                        \
  void* __wrap__realloc_r(struct _reent* r, void* old, size_t n) { const uint32_t t_ = mc::rt::memory::cycles();\
    mc::rt::memory::letGo(old);                                                            \
    void* p = __real__realloc_r(r, old, n);                                                \
    mc::rt::memory::counted(p, n), mc::rt::memory::spent(t_);\
    return p;                                                                              \
  }                                                                                        \
  }
#endif  // ESP_PLATFORM
