#include <unity.h>

#include <algorithm>
#include <cstring>
#include <vector>

#include <microcell/screen/compositor.h>
#include <microcell/screen/dream.h>
#include <microcell/screen/elements.h>

using mc::screen::Compositor;
using mc::screen::Shape;

void setUp() {}
void tearDown() {}

// A sprite that remembers what was drawn: a whole screen behind its tiles, and the tiles pushed
struct Sprite {
  static constexpr int W = 40;
  uint16_t px[W * W] = {};
  void fillScreen(uint16_t c) {
    for (auto& p : px) p = c;
  }
  void fillRect(int x, int y, int w, int h, uint16_t c) {
    for (int j = y; j < y + h; ++j)
      for (int i = x; i < x + w; ++i)
        if (i >= 0 && j >= 0 && i < W && j < W) px[j * W + i] = c;
  }
  void fillCircle(int x, int y, int r, uint16_t c) { fillRect(x - r, y - r, 2 * r + 1, 2 * r + 1, c); }
  void drawCircle(int x, int y, int r, uint16_t c) { fillRect(x - r, y - r, 2 * r + 1, 1, c); }
  void fillSmoothCircle(int x, int y, int r, uint16_t c) { fillCircle(x, y, r, c); }
  void fillArc(int x, int y, int r0, int, float, float, uint16_t c) { fillRect(x - r0, y, 2 * r0, 1, c); }
  void fillTriangle(int x0, int y0, int x1, int y1, int x2, int y2, uint16_t c) {
    fillRect(std::min({x0, x1, x2}), std::min({y0, y1, y2}), 1, 1, c);
    (void)x1, (void)y1, (void)x2, (void)y2;
  }
};
struct Painter {
  std::vector<int> pushed;  // tile origins, x * 1000 + y
  int cells = 0, texts = 0, customs = 0;
  uint16_t groundColour = 7;
  void ground(Sprite& g, int, int, int) { g.fillScreen(groundColour); }
  void cell(Sprite& g, int, uint32_t look, int x, int y) { g.fillRect(x, y, 4, 4, static_cast<uint16_t>(look)), ++cells; }
  void text(Sprite&, const Shape&, int, int) { ++texts; }
  void custom(Sprite&, const Shape&, int, int) { ++customs; }
  void push(Sprite&, int ox, int oy) { pushed.push_back(ox * 1000 + oy); }
};

using Screen = Compositor<160, 120, 40, 20, 8>;  // 4 x 3 tiles, 8 x 6 cells

void test_the_first_frame_draws_every_tile_then_none() {
  static Screen s;
  Sprite g;
  Painter p;
  s.frame(g, p);
  TEST_ASSERT_EQUAL_INT(12, s.drawn());
  p.pushed.clear();
  s.frame(g, p);
  TEST_ASSERT_EQUAL_INT(0, s.drawn());
}

void test_a_cell_draws_its_tile_alone() {
  static Screen s;
  Sprite g;
  Painter p;
  s.frame(g, p);
  s.want[1 * Screen::COLS + 3] = 0x1234;  // cell (3, 1): tile (1, 0)
  p.pushed.clear();
  s.frame(g, p);
  TEST_ASSERT_EQUAL_INT(1, s.drawn());
  TEST_ASSERT_EQUAL_INT(40 * 1000 + 0, p.pushed[0]);
  TEST_ASSERT_EQUAL_INT(1, p.cells);
  s.frame(g, p);  // unchanged: nothing
  TEST_ASSERT_EQUAL_INT(0, s.drawn());
  s.want[1 * Screen::COLS + 3] = 0;  // gone: its tile again, the cell not painted
  s.frame(g, p);
  TEST_ASSERT_EQUAL_INT(1, s.drawn());
  TEST_ASSERT_EQUAL_INT(1, p.cells);
}

// Given a cell's sprite, a few changed cells under a still overlay are drawn alone, each with what lies over it
void test_a_changed_cell_alone_is_drawn_alone() {
  static Screen s;
  Sprite g, cg;
  Painter p;
  Shape& label = s.add(Shape::Text, 0xFFFF);
  label.x = 70, label.y = 30, label.r = 6;  // over cell (3, 1) and its neighbour (it stays)
  s.frame(g, cg, p);
  p.pushed.clear(), p.texts = 0;
  s.want[1 * Screen::COLS + 3] = 0x1234;  // cell (3, 1): tile (1, 0)
  s.frame(g, cg, p);
  TEST_ASSERT_EQUAL_INT(0, s.drawn());
  TEST_ASSERT_EQUAL_INT(1, s.cellsDrawn());
  TEST_ASSERT_EQUAL_INT(1, static_cast<int>(p.pushed.size()));
  TEST_ASSERT_EQUAL_INT(60 * 1000 + 20, p.pushed[0]);  // at the cell, not its tile
  TEST_ASSERT_EQUAL_INT(1, p.texts);  // the label over it drawn again with it
  s.frame(g, cg, p);
  TEST_ASSERT_EQUAL_INT(0, s.cellsDrawn());
  // most of a tile's cells changed: the tile whole
  for (int i : {0, 1, Screen::COLS}) s.want[i] = 0x55;
  p.pushed.clear();
  s.frame(g, cg, p);
  TEST_ASSERT_EQUAL_INT(1, s.drawn());
  TEST_ASSERT_EQUAL_INT(0, s.cellsDrawn());
  // a shape that moved: its tiles whole, as without a cell's sprite
  label.x = 30;
  s.want[1 * Screen::COLS + 3] = 0;
  s.frame(g, cg, p);
  TEST_ASSERT_TRUE(s.drawn() >= 2);
}

void test_a_moved_shape_draws_where_it_was_and_where_it_is() {
  static Screen s;
  Sprite g;
  Painter p;
  Shape& a = s.add(Shape::Disc, 0xFFFF);
  a.x = 20, a.y = 20, a.r = 8;  // tile (0, 0)
  s.frame(g, p);
  s.clearShapes();
  Shape& b = s.add(Shape::Disc, 0xFFFF);
  b.x = 140, b.y = 100, b.r = 8;  // tile (3, 2)
  p.pushed.clear();
  s.frame(g, p);
  TEST_ASSERT_EQUAL_INT(2, s.drawn());
  s.clearShapes();  // and gone: where it was
  s.frame(g, p);
  TEST_ASSERT_EQUAL_INT(1, s.drawn());
}

void test_a_long_band_draws_only_the_tiles_it_crosses() {
  static Screen s;
  Sprite g;
  Painter p;
  s.frame(g, p);
  Shape& b = s.add(Shape::Band, 0xFFFF);
  b.x = 0, b.y = 0, b.x2 = 159, b.y2 = 119, b.w = 3;  // a diagonal across 4 x 3 tiles
  s.frame(g, p);
  TEST_ASSERT_TRUE(s.drawn() < 12);
  TEST_ASSERT_TRUE(s.drawn() >= 4);
}

// A thin ring or arc draws only the tiles its line crosses, not every tile of its box: a big ring centred on the
// middle leaves the middle tiles alone, a quarter arc the far half too
void test_a_ring_and_an_arc_draw_only_the_tiles_they_cross() {
  using Big = Compositor<480, 480, 40, 20, 8>;  // 12 x 12 tiles
  static Big s;
  Sprite g;
  Painter p;
  s.frame(g, p);
  Shape& ring = s.add(Shape::Ring, 0xFFFF);
  ring.x = 240, ring.y = 240, ring.r = 200;
  s.frame(g, p);
  const int whole = s.drawn();
  TEST_ASSERT_TRUE(whole > 30 && whole < 80);  // of 144
  s.clearShapes();
  s.frame(g, p);
  Shape& arc = s.add(Shape::Arc, 0xFFFF);
  arc.x = 240, arc.y = 240, arc.r = 200, arc.w = 3, arc.x2 = 0, arc.y2 = 90;  // right round to the bottom
  s.frame(g, p);
  TEST_ASSERT_TRUE(s.drawn() > 5 && s.drawn() < whole / 2 + 4);
  int x0, y0, x1, y1;
  arc.bounds(x0, y0, x1, y1);
  TEST_ASSERT_TRUE(x0 >= 235 && y0 >= 235 && x1 <= 445 && y1 <= 445);
}

void test_shapes_past_the_list_are_never_drawn() {
  static Screen s;
  Sprite g;
  Painter p;
  for (int k = 0; k < 12; ++k) {
    Shape& t = s.add(Shape::Text, 0xFFFF);
    t.x = 80, t.y = 60, t.r = 10, t.text = "x";
  }
  TEST_ASSERT_EQUAL_INT(8, s.shapeCount());
  s.frame(g, p);
  TEST_ASSERT_TRUE(p.texts > 0 && p.texts <= 8 * 4);
}

// The dream: deterministic from its seed, and its zoom without a jump between levels
struct Canvas {
  std::vector<uint16_t> p = std::vector<uint16_t>(240 * 240);
  void fillRect(int x, int y, int w, int h, uint16_t c) {
    for (int j = y; j < y + h; ++j)
      for (int i = x; i < x + w; ++i) p[j * 240 + i] = c;
  }
};
void test_the_dream_is_its_seed_and_has_no_jump() {
  mc::screen::dream::Dream a, b;
  a.seed(3), b.seed(3);
  Canvas ca, cb;
  a.paint(ca, 0, 0, 240, 240, 240, 1.0f, 0x000000);
  b.paint(cb, 0, 0, 240, 240, 240, 1.0f, 0x000000);
  TEST_ASSERT_TRUE(ca.p == cb.p);
  a.update(mc::screen::dream::LEVEL_MS - 1.0f, true);
  while (a.depth == 0 && a.f < 0.997f) a.update(5.0f, true);
  a.paint(ca, 0, 0, 240, 240, 240, 1.0f, 0x000000);
  while (a.depth == 0) a.update(5.0f, true);
  a.paint(cb, 0, 0, 240, 240, 240, 1.0f, 0x000000);
  int same = 0;
  for (size_t i = 0; i < ca.p.size(); ++i) same += ca.p[i] == cb.p[i];
  TEST_ASSERT_TRUE(same > 240 * 240 * 8 / 10);
}

void test_a_blend_goes_from_one_colour_to_the_other() {
  using mc::screen::blend565;
  TEST_ASSERT_EQUAL_HEX16(0x0841, blend565(0x0841, 0xFFFF, 0));
  TEST_ASSERT_EQUAL_HEX16(0xFFFF, blend565(0x0841, 0xFFFF, 1));
  TEST_ASSERT_EQUAL_HEX16(0xFFFF, blend565(0x0841, 0xFFFF, 7));  // clamped
  TEST_ASSERT_EQUAL_HEX16(0x8000, blend565(0x0000, 0xF800, 0.5f));  // red alone moves
}

// A sprite that keeps the box every call could touch: what an element reaches
struct Reach {
  int x0 = 1 << 20, y0 = 1 << 20, x1 = -(1 << 20), y1 = -(1 << 20), arcs = 0;
  void grow(int ax, int ay, int bx, int by) { x0 = std::min(x0, ax), y0 = std::min(y0, ay), x1 = std::max(x1, bx), y1 = std::max(y1, by); }
  void fillSmoothCircle(int x, int y, int r, uint16_t) { grow(x - r, y - r, x + r, y + r); }
  void fillArc(int x, int y, int r0, int r1, float, float, uint16_t) {
    const int r = std::max(r0, r1);
    grow(x - r, y - r, x + r, y + r), ++arcs;
  }
  void fillRect(int x, int y, int w, int h, uint16_t) { grow(x, y, x + w - 1, y + h - 1); }
};

void test_a_knob_stays_within_its_reach() {
  for (float v : {0.0f, 0.37f, 1.0f}) {
    Reach g;
    mc::screen::KnobLook look{1, 2, 3, 4, 5};
    mc::screen::knob(g, 100, 100, 30, v, 0.5f, look);
    TEST_ASSERT_TRUE(g.x0 >= 100 - 30 - 9 && g.x1 <= 100 + 30 + 9 && g.y0 >= 100 - 30 - 9 && g.y1 <= 100 + 30 + 9);
    TEST_ASSERT_TRUE(g.arcs >= look.segments && g.arcs <= look.segments + 1);  // one segment split at the value
  }
  Reach h;
  mc::screen::halo(h, 50, 50, 20, 8, 0xFFFF, 0);
  TEST_ASSERT_EQUAL_INT(50 - 28, h.x0);
  TEST_ASSERT_EQUAL_INT(4, h.arcs);
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_the_first_frame_draws_every_tile_then_none);
  RUN_TEST(test_a_cell_draws_its_tile_alone);
  RUN_TEST(test_a_changed_cell_alone_is_drawn_alone);
  RUN_TEST(test_a_moved_shape_draws_where_it_was_and_where_it_is);
  RUN_TEST(test_a_long_band_draws_only_the_tiles_it_crosses);
  RUN_TEST(test_a_ring_and_an_arc_draw_only_the_tiles_they_cross);
  RUN_TEST(test_shapes_past_the_list_are_never_drawn);
  RUN_TEST(test_the_dream_is_its_seed_and_has_no_jump);
  RUN_TEST(test_a_blend_goes_from_one_colour_to_the_other);
  RUN_TEST(test_a_knob_stays_within_its_reach);
  return UNITY_END();
}
