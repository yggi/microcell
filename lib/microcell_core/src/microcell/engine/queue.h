#pragma once
#include <atomic>
#include <cstddef>

namespace mc::engine {

// One writer, one reader, no locks: what a port on the brain's core hands the audio task on the other.
template <typename T, size_t N>
class Queue {
  static_assert(N >= 2 && (N & (N - 1)) == 0, "a queue's size is a power of two");

public:
  bool push(const T& v) {
    const size_t w = write_.load(std::memory_order_relaxed);
    if (w - read_.load(std::memory_order_acquire) == N) return false;
    slots_[w & (N - 1)] = v;
    write_.store(w + 1, std::memory_order_release);
    return true;
  }
  // The oldest, left in place: false when empty.
  bool peek(T* v) const {
    const size_t r = read_.load(std::memory_order_relaxed);
    if (r == write_.load(std::memory_order_acquire)) return false;
    *v = slots_[r & (N - 1)];
    return true;
  }
  bool pop(T* v) {
    if (!peek(v)) return false;
    read_.store(read_.load(std::memory_order_relaxed) + 1, std::memory_order_release);
    return true;
  }
  size_t size() const { return write_.load(std::memory_order_acquire) - read_.load(std::memory_order_acquire); }
  static constexpr size_t capacity() { return N; }

private:
  T slots_[N];
  alignas(64) std::atomic<size_t> write_{0};
  alignas(64) std::atomic<size_t> read_{0};
};

}  // namespace mc::engine
