// Bakes cell-phone's painted scenes for the firmware: each is painted (tools/lab_art.h), cut into
// tiles with the repeats folded (scene.h), and written as a header of tiles and cells for flash.
// The handset copies a scene's tiles into CHR-RAM when its screen opens and lays its cells.
//
//   g++ -std=c++17 -O2 -I ../../lib/microcell_core/src -I src tools/bake_scenes.cpp -o /tmp/bake_scenes
//   /tmp/bake_scenes > src/face/lab_scene.h
#include <cstdio>

#include "face/tiles.h"
#include "lab_art.h"

using namespace mc::ppu;
namespace S = cellphone::scene;
namespace T = cellphone::tiles;

static T::Chr chr;

int main() {
  S::Canvas c(240, 208);
  S::paintLab(c);
  static Ppu p;
  S::Pool pool;
  pool.add(T::POOL2, T::POOL2_N);
  const int n = S::bake(c, chr, pool, p, Ppu::BACK, 0, 0);
  if (n > T::POOL2_N) return 1;
  printf("#pragma once\n// The lab's cellar and its machine, baked by tools/bake_scenes.cpp from tools/lab_art.h: do not\n");
  printf("// edit. TILES go into CHR-RAM from tiles::POOL2 on; CELLS (30 x 26) lie at screen row 2.\n");
  printf("#include <cstdint>\n\nnamespace cellphone::lab_scene {\n\n");
  printf("static constexpr int TILES = %d, W = 30, H = 26, ROW = 2;\n", n);
  printf("static const uint16_t TILE_WORDS[TILES * 8] = {\n");
  for (int i = 0; i < n; ++i) {
    const uint16_t* t = chr.tile(uint16_t(T::POOL2 + i));
    printf("   ");
    for (int y = 0; y < 8; ++y) printf(" 0x%04X,", t[y]);
    printf("\n");
  }
  printf("};\nstatic const uint16_t CELLS[W * H] = {\n");
  for (int y = 0; y < 26; ++y) {
    printf("   ");
    for (int x = 0; x < 30; ++x) printf(" 0x%04X,", p.at(Ppu::BACK, x, y));
    printf("\n");
  }
  printf("};\n\n}  // namespace cellphone::lab_scene\n");
  return 0;
}
