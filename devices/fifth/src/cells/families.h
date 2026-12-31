// The built-in cells instruments (instruments.h, programs 0 to 31 of the Cells route's bank) in the families the Sound
// page picks them by, in their order there; the card's slots (64 to 127) are a family of their own after these. Pure.
#pragma once
#include <cstdint>

namespace fifth::cells {

struct Family {
  const char* name;
  uint8_t first, count;
};
inline constexpr Family FAMILIES[] = {
  {"Keys", 0, 4}, {"Bass", 4, 5}, {"Lead", 9, 4}, {"Pad", 13, 4}, {"Stab", 17, 3}, {"Pluck", 20, 5}, {"FX", 25, 3}, {"Kits", 28, 4},
};
inline constexpr int FAMILY_COUNT = sizeof(FAMILIES) / sizeof(FAMILIES[0]);
inline constexpr int CARD_FIRST = 64, CARD_SLOTS = 64;  // (slots.h's SLOT_FIRST to PROGRAM_LAST)

// The family a program is in: FAMILY_COUNT for a slot on the card, -1 for none
inline int familyOf(int program) {
  if (program >= CARD_FIRST) return program < CARD_FIRST + CARD_SLOTS ? FAMILY_COUNT : -1;
  for (int f = 0; f < FAMILY_COUNT; ++f)
    if (program >= FAMILIES[f].first && program < FAMILIES[f].first + FAMILIES[f].count) return f;
  return -1;
}

}  // namespace fifth::cells
