#pragma once
// fifth's screen: its size as fifth turns it and the palettes both modes draw with, on the family's
// colour wheel (microcell/ui/theme.h): a dark ground, bright things on it, colour where a thing belongs.
#include <M5Unified.h>
#include <cstdint>
#include <microcell/ui/finger.h>
#include <microcell/ui/theme.h>

namespace fifth {

inline uint16_t col(uint32_t rgb) { return lgfx::color565((rgb >> 16) & 0xFF, (rgb >> 8) & 0xFF, rgb & 0xFF); }
// The face's colours beyond its look (layouts/face.json), on the family's wheel (microcell/ui/theme.h):
// greys by height, and a colour where a thing belongs (its angle), as specific as the thing is.
namespace tones {
namespace th = mc::ui::theme;
inline const uint32_t WARN = th::warn();                                   // cannot be undone, muted
inline const uint32_t QUIET = th::quiet();                                 // words that explain
inline const uint32_t SOFT = mc::color::grey(0.66f);                       // a label on a helper
inline const uint32_t DIM = mc::color::grey(0.36f);                        // something off
inline const uint32_t LINE = th::line();
inline const uint32_t WELL = th::well();                                   // under a helper, an overlay
inline const uint32_t KEY = th::key();
inline const uint32_t RAISED = mc::color::grey(0.2f);                      // a row chosen in a list
inline const uint32_t EMPTY = mc::color::grey(0.06f);                      // a place with nothing in it
inline const uint32_t BRIGHT = mc::color::grey(0.97f);                     // the playhead, what is held
inline const uint32_t WHITE_KEY = mc::color::grey(0.86f), BLACK_KEY = mc::color::grey(0.1f);
inline const uint32_t KEY_LABEL = mc::color::grey(0.3f);
inline const uint32_t LOCK = th::category(90);                             // a step's locks: amber
inline const uint32_t SOLO = th::category(120);                            // solo: yellow
inline const uint32_t GO = th::category(150);                              // play: green
inline const uint32_t LOOP = th::category(270);                            // Cells, Euclid, the controller: violet
inline const uint32_t TRANSPOSE = th::category(300);
inline uint32_t route(uint8_t r) { return th::category(th::ROUTE_ANGLES[r < 5 ? r : 0]); }
inline uint32_t port(uint8_t p) { return th::category(th::PORT_ANGLES[p < 5 ? p : 0]); }
// the performance effects, round the ring in their pads' order
inline uint32_t effect(int i) { return th::category(mc::color::angleOf(static_cast<float>(i), 8) + 270); }
}  // namespace tones

// fifth's own screens (Sets, Patterns, Settings, the header), as the screen's colours
namespace pal {
namespace th = mc::ui::theme;
inline const uint16_t BG = col(th::ground()), SURFACE = col(th::well()), BORDER = col(mc::color::grey(0.18f)), TEXT = col(th::ink()),
                      MUTED = col(th::quiet()), GREEN = col(tones::GO), RED = col(tones::WARN), AMBER = col(tones::LOCK),
                      CYAN = col(th::category(210)), DIM = col(th::line());
}  // namespace pal

// landscape: the panel is portrait, turned by main.cpp
inline constexpr int W = 1280, H = 720;
// 5" across (docs.m5stack.com/en/core/Tab5): 11.56 pixels a millimetre; a finger needs FINGER of them each way
inline constexpr float DIAGONAL_IN = 5.0f;
inline const int FINGER = static_cast<int>(mc::ui::FINGER_MM * mc::ui::pxPerMm(W, H, DIAGONAL_IN));

}  // namespace fifth
