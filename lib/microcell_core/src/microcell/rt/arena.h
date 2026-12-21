#pragma once
#include <cstddef>
#include <cstdint>
#include <cstring>

#if __has_include(<memory_resource>)
#include <memory_resource>
#define MC_RT_HAS_PMR 1
#endif

// A realtime engine's arena, pure: one block of memory (internal RAM, reserved at boot before anything fragments it)
// served in size classes, each with its own free list, carved from the block as a class first needs it. An
// allocation and a free are a few instructions, never a search (but a split, once the block is used up), never a lock of the general heap's (the device's
// glue takes a short one of its own: memory.h), and the block never fragments: a freed block waits for the next
// allocation of its class. Past the largest class, or with the block used up and nothing free in the class or a
// larger one, an allocation is refused (null) and the caller goes to the heap (counted: `refused`).
//
// Why (measured on vox-cell, docs/realtime.md): the cells interpreter allocates 45 to 60 times a note event at about
// 8 us a call on the S3's heap, a third of a press; and its notes, from the same internal heap as the hot wave
// tables, left that heap about half fragmented.
//
// Two ways in: a device's malloc for one task (memory.h: memory::install, so an engine's containers come here
// without knowing), or explicitly as a std::pmr::memory_resource (ArenaResource).
// Part of microcell's realtime backbone (rt/): meter, governor, memory, arena, parts, console, probe, report.
namespace mc::rt {

class Arena {
public:
  // the classes' sizes (bytes a block can hold): a multiple of 8 each, 8-aligned
  static constexpr uint16_t SIZES[] = {16, 24, 32, 48, 64, 96, 128, 192, 256, 384, 512, 768, 1024, 1536, 2048};
  static constexpr int CLASSES = sizeof(SIZES) / sizeof(SIZES[0]);
  static constexpr size_t LARGEST = 2048, HEADER = 8;

  struct Stats {
    size_t capacity = 0, carved = 0;  // the block's bytes, and those carved into classes so far
    size_t live = 0, liveHigh = 0;    // bytes held now (as their classes), the most ever held
    uint32_t allocs = 0, frees = 0, refused = 0, strays = 0;  // strays: frees of what wasn't a live block of its own
    uint32_t inClass[CLASSES] = {};   // blocks of each class held now
    uint32_t splits = 0;              // larger free blocks split for a class (its own empty, the block used up)
    size_t lost = 0;                  // bytes too few for a block, left over from splits
  };

  Arena() = default;
  Arena(void* memory, size_t bytes) { begin(memory, bytes); }

  // The block (8-aligned: its start rounded up)
  void begin(void* memory, size_t bytes) {
    const uintptr_t a = reinterpret_cast<uintptr_t>(memory), aligned = (a + 7) & ~static_cast<uintptr_t>(7);
    base_ = reinterpret_cast<uint8_t*>(aligned);
    end_ = bytes > aligned - a ? base_ + ((bytes - (aligned - a)) & ~static_cast<size_t>(7)) : base_;
    top_ = base_;
    for (auto& f : free_) f = nullptr;
    stats_ = Stats{};
    stats_.capacity = static_cast<size_t>(end_ - base_);
  }

  // n bytes (8-aligned), or null: past LARGEST, or no room
  void* allocate(size_t n) {
    const int c = classOf(n);
    if (c < 0) return refuse();
    uint8_t* block = nullptr;
    if (free_[c]) block = pop(c);
    else if (top_ + HEADER + SIZES[c] <= end_) block = carve(c);
    else {
      // used up: the smallest larger free block, split: its front this class, the rest freed as the largest
      // classes that fit (a few bytes at most lost), so what notes let go serves whatever comes next
      int k = c + 1;
      while (k < CLASSES && !free_[k]) ++k;
      if (k >= CLASSES) return refuse();
      block = pop(k);
      split(block + HEADER + SIZES[c], SIZES[k] - SIZES[c]);
      ++stats_.splits;
    }
    Header* h = reinterpret_cast<Header*>(block);
    h->cls = static_cast<uint16_t>(c), h->magic = LIVE;
    ++stats_.allocs;
    ++stats_.inClass[c];
    stats_.live += SIZES[c];
    if (stats_.live > stats_.liveHigh) stats_.liveHigh = stats_.live;
    return block + HEADER;
  }

  // A block of this arena's back to its class (false: not one of its live blocks, nothing done)
  bool deallocate(void* p) {
    if (!owns(p)) return false;
    uint8_t* block = static_cast<uint8_t*>(p) - HEADER;
    Header* h = reinterpret_cast<Header*>(block);
    if (h->magic != LIVE || h->cls >= CLASSES) return ++stats_.strays, false;
    const int c = h->cls;
    h->magic = FREE;
    *reinterpret_cast<uint8_t**>(block + HEADER) = free_[c];
    free_[c] = block;
    ++stats_.frees;
    --stats_.inClass[c];
    stats_.live -= SIZES[c];
    return true;
  }

  // p within the block (where a free must come back to)
  bool owns(const void* p) const {
    const uint8_t* b = static_cast<const uint8_t*>(p);
    return b >= base_ + HEADER && b < end_;
  }
  // The bytes p's block can hold (0: not one of its live blocks)
  size_t sizeOf(const void* p) const {
    if (!owns(p)) return 0;
    const Header* h = reinterpret_cast<const Header*>(static_cast<const uint8_t*>(p) - HEADER);
    return h->magic == LIVE && h->cls < CLASSES ? SIZES[h->cls] : 0;
  }
  const Stats& stats() const { return stats_; }
  bool ready() const { return end_ > base_; }

  // The class a request of n bytes takes (-1: past LARGEST)
  static int classOf(size_t n) {
    if (n > LARGEST) return -1;
    for (int c = 0; c < CLASSES; ++c)
      if (n <= SIZES[c]) return c;
    return -1;
  }

private:
  struct Header {
    uint16_t cls, magic;
    uint32_t spare;  // (8 bytes: the block after it 8-aligned)
  };
  static constexpr uint16_t LIVE = 0xA11C, FREE = 0xF7EE;

  void* refuse() {
    ++stats_.refused;
    return nullptr;
  }
  uint8_t* pop(int c) {
    uint8_t* b = free_[c];
    free_[c] = *reinterpret_cast<uint8_t**>(b + HEADER);
    return b;
  }
  // `bytes` at `at` freed as blocks, the largest classes first; what is too few for one, lost
  void split(uint8_t* at, size_t bytes) {
    for (int r = CLASSES - 1; r >= 0 && bytes >= HEADER + SIZES[0]; --r) {
      while (bytes >= HEADER + SIZES[r]) {
        Header* h = reinterpret_cast<Header*>(at);
        h->cls = static_cast<uint16_t>(r), h->magic = FREE;
        *reinterpret_cast<uint8_t**>(at + HEADER) = free_[r];
        free_[r] = at;
        at += HEADER + SIZES[r], bytes -= HEADER + SIZES[r];
      }
    }
    stats_.lost += bytes;
  }
  uint8_t* carve(int c) {
    uint8_t* b = top_;
    top_ += HEADER + SIZES[c];
    stats_.carved = static_cast<size_t>(top_ - base_);
    return b;
  }

  uint8_t *base_ = nullptr, *end_ = nullptr, *top_ = nullptr;
  uint8_t* free_[CLASSES] = {};
  Stats stats_;
};

#ifdef MC_RT_HAS_PMR
// The arena as a std::pmr::memory_resource, for code that takes one (a pmr container, an engine handed its memory);
// what it refuses, past LARGEST or out of room, comes from `upstream` (the heap by default)
class ArenaResource : public std::pmr::memory_resource {
public:
  explicit ArenaResource(Arena& a, std::pmr::memory_resource* upstream = std::pmr::new_delete_resource()) : a_(a), up_(upstream) {}

private:
  void* do_allocate(size_t bytes, size_t align) override {
    if (align <= 8)
      if (void* p = a_.allocate(bytes)) return p;
    return up_->allocate(bytes, align);
  }
  void do_deallocate(void* p, size_t bytes, size_t align) override {
    if (a_.owns(p)) a_.deallocate(p);  // (a stray of the arena's counted there, never the upstream's to free)
    else up_->deallocate(p, bytes, align);
  }
  bool do_is_equal(const std::pmr::memory_resource& o) const noexcept override { return this == &o; }

  Arena& a_;
  std::pmr::memory_resource* up_;
};
#endif

}  // namespace mc::rt
