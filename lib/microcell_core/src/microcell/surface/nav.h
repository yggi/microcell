#pragma once
#include <cstddef>
#include <cstdint>

namespace mc {
namespace surface {

// Where a surface stands in its banks: a device declares its banks in a table, each row naming its
// mode (any enum with a `mode` member), and Nav keeps the mode, the bank chosen in each mode, and
// the mode before the last jump (for a mode toggled on and off, as companion's Global). Banks not every
// device has stand last in the table, and show() leaves them out. Pure.
template <typename Def, size_t N, uint8_t Modes>
class Nav {
public:
  using ModeT = decltype(Def::mode);

  explicit constexpr Nav(const Def (&rows)[N]) : banks(rows) {}

  ModeT mode() const { return cur; }
  ModeT previousMode() const { return prev; }
  // The current bank's row and its index in the table.
  const Def& def() const { return banks[current()]; }
  size_t current() const { return at(cur, index[m(cur)]); }
  // The current bank's place within its mode.
  uint8_t indexInMode() const { return index[m(cur)]; }
  uint8_t count() const { return count(cur); }

  void enter(ModeT mode) {
    if (mode != cur) prev = cur;
    cur = mode;
  }
  // Only the table's first `n` rows are there. Before the first enter() or select().
  void show(size_t n) { rows = n < N ? n : N; }
  // Picks the mode's `idx`-th bank (clamped to its last one).
  void select(uint8_t idx) {
    uint8_t n = count(cur);
    index[m(cur)] = static_cast<uint8_t>(idx < n ? idx : n - 1);
  }

  uint8_t count(ModeT mode) const {
    uint8_t n = 0;
    for (size_t i = 0; i < rows; ++i) n += banks[i].mode == mode ? 1 : 0;
    return n;
  }
  // The table index of mode's `idx`-th bank (clamped to the last one).
  size_t at(ModeT mode, uint8_t idx) const {
    size_t found = 0;
    uint8_t n = 0;
    for (size_t i = 0; i < rows; ++i) {
      if (banks[i].mode != mode) continue;
      found = i;
      if (n++ == idx) return i;
    }
    return found;
  }

private:
  static constexpr uint8_t m(ModeT mode) { return static_cast<uint8_t>(mode); }
  const Def (&banks)[N];
  size_t rows = N;
  ModeT cur{};
  ModeT prev{};
  uint8_t index[Modes] = {};
};

}  // namespace surface
}  // namespace mc
