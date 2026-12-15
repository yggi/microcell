#pragma once
// The lab's painting: the mad machine in its cellar, as the concept art drew it. Shared by the
// concept art (render_screens.cpp) and the baker (bake_scenes.cpp), which cuts it into tiles for
// the firmware (src/face/lab_scene.h). Desktop only. Its palettes: 1 the wall, 2 iron, 3 copper,
// 4 the liquids, 5 belt and flywheel (cycled), 6 the drum wheels; its size 240 x 208 (screen
// rows 2..27). The drum wheels' window (72..168, 56..152) is left blank for the surface.
#include <cmath>

#include "scene.h"

namespace cellphone::scene {

inline void paintLab(Canvas& c) {
  // the wall: stone blocks
  c.palette(0, 0, 30, 21, 1);
  for (int y = 0; y < 168; y += 12)
    for (int x = -(y / 12 % 2) * 12; x < 240; x += 24) {
      c.rect(x + 1, y + 1, 22, 10, 0);
      c.rect(x + 1, y + 1, 22, 1, 3);
      c.rect(x, y, 24, 1, 1), c.rect(x, y, 1, 12, 1);
      c.dither(x + 2, y + 8, 20, 3, 0, 2);
    }
  // a shelf of flasks in the liquids' colours
  c.palette(8, 1, 15, 3, 4);
  c.rect(64, 8, 120, 16, 0);
  for (int i = 0; i < 7; ++i) {
    const int x = 70 + i * 16;
    c.rect(x + 3, 8, 4, 4, 0), c.rect(x + 2, 7, 6, 1, 3);
    c.disc(x + 5, 16, 5, uint8_t(1 + i % 3));
    c.set(x + 3, 14, 3);
  }
  c.rect(64, 22, 120, 2, 0);
  // the coils: copper windings on iron bases, a sphere on top
  for (int side = 0; side < 2; ++side) {
    const int x = side ? 208 : 8;
    c.palette(side ? 26 : 1, 0, 3, 4, 2);
    c.disc(x + 12, 16, 11, 2), c.disc(x + 9, 13, 4, 3), c.ring(x + 12, 16, 11, 11, 1);
    c.palette(side ? 26 : 1, 4, 3, 13, 3);
    for (int y = 32; y < 136; y += 3) c.rect(x + 4, y, 16, 2, 2), c.rect(x + 4, y + 2, 16, 1, 1), c.rect(x + 5, y, 3, 1, 3);
    c.palette(side ? 25 : 0, 17, 5, 4, 2);
    c.rect(x - 4, 136, 32, 32, 2), c.outline(x - 4, 136, 32, 32, 1), c.rect(x - 2, 138, 28, 2, 3);
    for (int k = 0; k < 4; ++k) c.set(x + k * 8, 160, 3);
  }
  // the tanks: three tubes of liquid, bubbling
  c.palette(5, 13, 3, 8, 4);
  for (int i = 0; i < 3; ++i) {
    const int x = 42 + i * 7;
    c.rect(x, 108, 6, 58, 0);
    c.rect(x + 1, 116 + i * 6, 4, 50 - i * 6, uint8_t(1 + i));
  }
  // the boiler: an iron body with the drum wheels in front, rivets, a vent and the piston on top
  c.palette(7, 5, 16, 16, 2);
  c.rect(56, 40, 128, 128, 2), c.outline(56, 40, 128, 128, 1), c.rect(58, 42, 124, 2, 3);
  for (int x = 60; x < 182; x += 10) c.set(x, 46, 3), c.set(x, 163, 3);
  c.palette(17, 0, 2, 5, 2);
  c.rect(140, 0, 16, 40, 2), c.outline(140, 0, 16, 40, 1), c.rect(142, 0, 2, 40, 3);
  c.palette(11, 3, 3, 2, 2);
  c.rect(88, 24, 24, 16, 2), c.outline(88, 24, 24, 16, 1);
  // copper pipes from the coils into the boiler
  c.palette(3, 11, 4, 1, 3), c.palette(23, 11, 3, 1, 3);
  c.rect(28, 90, 28, 4, 2), c.rect(28, 90, 28, 1, 3), c.rect(184, 90, 24, 4, 2), c.rect(184, 90, 24, 1, 3);
  // the flywheel and its belt (colours 1-2-3 by angle and along the belt: cycling turns them)
  c.palette(23, 13, 3, 6, 5);
  for (int y = -12; y <= 12; ++y)
    for (int x = -12; x <= 12; ++x) {
      const int d = x * x + y * y;
      if (d > 144) continue;
      const double a = std::atan2(double(y), double(x)) + M_PI;
      const uint8_t sector = uint8_t(1 + int(a / (2 * M_PI) * 9) % 3);
      c.set(196 + x, 140 + y, d >= 121 ? 2 : (d <= 9 ? 3 : sector));
    }
  for (int t = 0; t < 40; ++t) c.rect(184 + t / 4, 110 + t, 3, 1, uint8_t(1 + (t / 3) % 3));
  // the floor: a Memphis checker with a pink edge
  c.palette(0, 21, 30, 5, 0);
  for (int y = 168; y < 208; ++y)
    for (int x = 0; x < 240; ++x) c.set(x, y, y < 170 ? 2 : (((x / 8 + (y - 170) / 8) & 1) ? 3 : 0));
  // the wheels' window
  c.palette(9, 7, 12, 12, 6);
  c.rect(72, 56, 96, 96, 0);
}

}  // namespace cellphone::scene
