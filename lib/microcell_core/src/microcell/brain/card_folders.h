#pragma once
// The folders of a brain's card a host may reach (card_files.h says what reads each): apart from their readers, so a
// device's manifest is written by a host's compiler without the engines behind them. Pure.
#include <cstdint>

namespace mc::brain::card {

inline constexpr const char* FOLDERS[] = {"/songs", "/scenes", "/sets", "/patterns", "/patches", "/touch", "/layouts"};
inline constexpr uint8_t KIND_COUNT = sizeof(FOLDERS) / sizeof(FOLDERS[0]);

}  // namespace mc::brain::card
