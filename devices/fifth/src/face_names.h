// The names layouts/face.json gives fifth's own nodes: an encoder's "bank", an action's "id". Kept
// apart from face_view.h so test_face checks the face names nothing the screen doesn't know.
#pragma once
#include <cstdint>
#include <cstring>

namespace fifth {

// The encoder banks the face shows by `"bank"`: their values as the controller's screen grid has them.
enum EncBank : uint8_t { ENC_STEPS, ENC_EUCLID, ENC_LANES, ENC_CELLS, ENC_STEP, ENC_RATE, ENC_BANKS };
constexpr const char* ENC_BANK_NAMES[ENC_BANKS] = {"steps", "euclid", "lanes", "cells", "step", "rate"};

// The tools, in mc::brain::Surface::Tool's order, then the chosen step's two.
constexpr const char* TOOL_IDS[] = {"clear_pattern", "duplicate", "rotate_left", "rotate_right", "clear_lane", "euclid_clear_lane", "cells_cue_reset"};
constexpr uint16_t TOOL_COUNT = sizeof(TOOL_IDS) / sizeof(TOOL_IDS[0]);
constexpr const char* STEP_TOOL_IDS[] = {"clear_locks", "clear_step"};

// The device's own screens an action opens by its id (not the brain's: the screen's thread opens them).
constexpr const char* SCREEN_IDS[] = {"patterns", "patches"};
constexpr uint16_t SCREEN_COUNT = sizeof(SCREEN_IDS) / sizeof(SCREEN_IDS[0]);
inline int screenOf(const char* id) {
  for (int i = 0; i < SCREEN_COUNT; ++i)
    if (std::strcmp(id, SCREEN_IDS[i]) == 0) return i;
  return -1;
}

inline int encBankOf(const char* name) {
  for (int i = 0; i < ENC_BANKS; ++i)
    if (std::strcmp(name, ENC_BANK_NAMES[i]) == 0) return i;
  return -1;
}
inline int toolOf(const char* id) {
  for (int i = 0; i < TOOL_COUNT; ++i)
    if (std::strcmp(id, TOOL_IDS[i]) == 0) return i;
  return -1;
}
inline bool isStepTool(const char* id) { return std::strcmp(id, STEP_TOOL_IDS[0]) == 0 || std::strcmp(id, STEP_TOOL_IDS[1]) == 0; }

}  // namespace fifth
