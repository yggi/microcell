#pragma once
#include <cstddef>

namespace mc::mix {

// Mute and solo as a mixer has them, over any strips with `muted` and `solo`: once any strip is
// soloed only soloed strips sound, else a strip sounds unless muted. Pure. Shared by the
// sequencer's tracks and an external mixer's strips (gear/livetrak_l6max.h).
template <typename Strip, size_t N>
bool anySolo(const Strip (&strips)[N]) {
  for (size_t i = 0; i < N; ++i)
    if (strips[i].solo) return true;
  return false;
}

template <typename Strip, size_t N>
bool effectiveMuted(const Strip (&strips)[N], size_t i) {
  const Strip& s = strips[i % N];
  return anySolo(strips) ? !s.solo : s.muted;
}

}  // namespace mc::mix
