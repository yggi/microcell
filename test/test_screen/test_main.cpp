#include <unity.h>

#include <cstring>
#include <vector>

#include <microcell/screen/compositor.h>
#include <microcell/screen/dream.h>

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

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_the_first_frame_draws_every_tile_then_none);
  RUN_TEST(test_a_cell_draws_its_tile_alone);
  RUN_TEST(test_a_moved_shape_draws_where_it_was_and_where_it_is);
  RUN_TEST(test_a_long_band_draws_only_the_tiles_it_crosses);
  RUN_TEST(test_shapes_past_the_list_are_never_drawn);
  RUN_TEST(test_the_dream_is_its_seed_and_has_no_jump);
  return UNITY_END();
}
