#pragma once
// fifth's screen: its size as fifth turns it and the palette both modes draw with.
#include <M5Unified.h>
#include <cstdint>

namespace fifth {

inline uint16_t col(uint32_t rgb) { return lgfx::color565((rgb >> 16) & 0xFF, (rgb >> 8) & 0xFF, rgb & 0xFF); }
namespace pal {
inline const uint16_t BG = col(0x080810), SURFACE = col(0x101418), BORDER = col(0x282C30), TEXT = col(0xEEEEEE),
                      MUTED = col(0x8A93A0), GREEN = col(0x2EC27E), RED = col(0xE5484D), AMBER = col(0xF5A524),
                      CYAN = col(0x00C8F0), DIM = col(0x3A3F48);
}  // namespace pal

// landscape: the panel is portrait, turned by main.cpp
inline constexpr int W = 1280, H = 720;

}  // namespace fifth
