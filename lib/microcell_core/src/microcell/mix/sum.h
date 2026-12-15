#pragma once
// Several sources summed into one output with headroom: each added at its gain into a 32-bit bus,
// then the bus brought back to 16 bits through a soft knee, so six chips playing at once bend
// rather than wrap. Pure.
#include <cstddef>
#include <cstdint>

namespace mc::mix {

// `src` into `bus` at `gain` (in 64ths: 64 is as it is).
inline void add(int32_t* bus, const int16_t* src, size_t n, int32_t gain) {
  for (size_t i = 0; i < n; ++i) bus[i] += int32_t(src[i]) * gain;
}

// One bus value into 16 bits: straight up to half scale (H), then a quadratic knee whose slope
// falls from 1 to 0 between H and 3H, where it reaches full scale; a hard stop beyond.
inline int16_t knee(int32_t v) {
  constexpr int32_t H = 16384;
  const int32_t a = v < 0 ? -v : v;
  int32_t o;
  if (a <= H) o = a;
  else if (a >= 3 * H) o = 32767;
  else {
    const int64_t d = a - H;  // 0..2H: o = H + d - d^2 / 4H
    o = int32_t(H + d - d * d / (4 * H));
  }
  if (o > 32767) o = 32767;
  return int16_t(v < 0 ? -o : o);
}

// The bus (sums of sample x 64ths) at `master` 64ths into 16 bits.
inline void finish(const int32_t* bus, int16_t* out, size_t n, int32_t master) {
  for (size_t i = 0; i < n; ++i) out[i] = knee(int32_t(int64_t(bus[i]) * master / (64 * 64)));
}

// The loudest sample of a block, 0..32767 (a meter).
inline uint16_t peak(const int16_t* src, size_t n) {
  int32_t m = 0;
  for (size_t i = 0; i < n; ++i) {
    const int32_t a = src[i] < 0 ? -int32_t(src[i]) : src[i];
    if (a > m) m = a;
  }
  return uint16_t(m > 32767 ? 32767 : m);
}

}  // namespace mc::mix
