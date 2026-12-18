#include <unity.h>

#include <cstring>

#include <microcell/ppu/kit.h>
#include <microcell/ppu/ppu.h>

using namespace mc::ppu;

namespace {
uint16_t bank0[BANK_TILES * TILE_WORDS];
uint16_t pushed[SCREEN_W * SCREEN_H], full[SCREEN_W * SCREEN_H];
Ppu ppu;

int flushInto(Ppu& p) {
  return p.flush([](int x, int y, int w, int h, const uint16_t* px) {
    for (int j = 0; j < h; ++j) memcpy(pushed + (y + j) * SCREEN_W + x, px + j * w, size_t(w) * 2);
  });
}
// What flush() pushed so far must equal a render of the whole screen.
void assertPushedIsFull(Ppu& p) {
  for (int y = 0; y < SCREEN_H; ++y) p.renderLine(y, 0, SCREEN_W, full + y * SCREEN_W);
  TEST_ASSERT_EQUAL_MEMORY(full, pushed, sizeof full);
}
uint16_t px(int x, int y) { return pushed[y * SCREEN_W + x]; }

void start() {
  memset(bank0, 0, sizeof bank0);
  inkFont(bank0 + 0x20 * TILE_WORDS, 3, 1);
  for (int y = 0; y < TILE; ++y) bank0[1 * TILE_WORDS + y] = 0xFFFF;  // tile 1: solid colour 3
  for (int y = 0; y < TILE; ++y) bank0[2 * TILE_WORDS + y] = 0x5555;  // tile 2: solid colour 1
  ppu.reset();
  ppu.setBank(0, bank0);
  ppu.setBgPalette(0, BLACK, 0x01, 0x11, WHITE);
  ppu.setBgPalette(1, BLACK, 0x06, 0x16, 0x26);
  ppu.setSpritePalette(0, 0, 0x0A, 0x1A, 0x2A);
  flushInto(ppu);
}
}  // namespace

void setUp() { start(); }
void tearDown() {}

void test_first_flush_pushes_every_cell() {
  ppu.markAll();
  TEST_ASSERT_EQUAL(COLS * ROWS, flushInto(ppu));
  TEST_ASSERT_EQUAL(0, flushInto(ppu));
}

void test_a_write_pushes_its_cell_only() {
  ppu.put(Ppu::BACK, 3, 4, cell(1, 0));
  TEST_ASSERT_EQUAL(1, flushInto(ppu));
  TEST_ASSERT_EQUAL_HEX16(rgb565(MASTER_RGB[WHITE]), px(3 * 8, 4 * 8));
  assertPushedIsFull(ppu);
}

void test_drawing_over_itself_costs_nothing() {
  ppu.put(Ppu::BACK, 3, 4, cell(1, 0));
  flushInto(ppu);
  ppu.put(Ppu::BACK, 3, 4, cell(2, 0));  // a frame, then text over it: the same in the end
  ppu.put(Ppu::BACK, 3, 4, cell(1, 0));
  TEST_ASSERT_EQUAL(0, flushInto(ppu));
}

void test_a_palette_change_pushes_the_cells_using_it() {
  ppu.put(Ppu::BACK, 0, 0, cell(1, 1));
  ppu.put(Ppu::BACK, 5, 5, cell(1, 1));
  flushInto(ppu);
  ppu.setBgPalette(1, BLACK, 0x06, 0x16, 0x36);
  TEST_ASSERT_EQUAL(2, flushInto(ppu));
  TEST_ASSERT_EQUAL_HEX16(rgb565(MASTER_RGB[0x36]), px(0, 0));
  assertPushedIsFull(ppu);
}

void test_fade_steps_the_master_palette() {
  TEST_ASSERT_EQUAL_HEX8(0x16, faded(0x26, -1));
  TEST_ASSERT_EQUAL_HEX8(BLACK, faded(0x06, -1));
  TEST_ASSERT_EQUAL_HEX8(WHITE, faded(0x36, 1));
  TEST_ASSERT_EQUAL_HEX8(BLACK, faded(BLACK, 3));
  ppu.put(Ppu::BACK, 0, 0, cell(1, 1));
  ppu.setFade(-1);
  flushInto(ppu);
  TEST_ASSERT_EQUAL_HEX16(rgb565(MASTER_RGB[0x16]), px(0, 0));
  ppu.setFade(0);
  ppu.setHueDrift(8);  // a whole hue round the wheel
  flushInto(ppu);
  TEST_ASSERT_EQUAL_HEX16(rgb565(MASTER_RGB[0x27]), px(0, 0));
  ppu.setHueDrift(96 - 8 * 6);  // the other way round, six hues on: hue 12
  flushInto(ppu);
  TEST_ASSERT_EQUAL_HEX16(rgb565(MASTER_RGB[0x2C]), px(0, 0));
  ppu.setHueDrift(0);
}

void test_a_moved_sprite_pushes_where_it_was_and_is() {
  ppu.setBank(0, bank0);
  Sprite& s = ppu.sprite(0);
  s.x = 16, s.y = 16, s.tile = 1, s.pal = 0, s.flags = 0;
  TEST_ASSERT_EQUAL(1, flushInto(ppu));
  TEST_ASSERT_EQUAL_HEX16(rgb565(MASTER_RGB[0x2A]), px(16, 16));
  s.x = 20;  // now across two cells
  TEST_ASSERT_EQUAL(2, flushInto(ppu));
  assertPushedIsFull(ppu);
}

void test_sprite_behind_shows_only_over_colour_0() {
  ppu.put(Ppu::BACK, 2, 2, cell(1, 0));  // opaque
  Sprite& s = ppu.sprite(0);
  s.x = 16, s.y = 16, s.tile = 1, s.flags = S_BEHIND;
  Sprite& t = ppu.sprite(1);
  t.x = 40, t.y = 16, t.tile = 1, t.flags = S_BEHIND;  // over the blank map
  flushInto(ppu);
  TEST_ASSERT_EQUAL_HEX16(rgb565(MASTER_RGB[WHITE]), px(16, 16));
  TEST_ASSERT_EQUAL_HEX16(rgb565(MASTER_RGB[0x2A]), px(40, 16));
}

void test_bands_scroll_separately() {
  ppu.put(Ppu::BACK, 40, 0, cell(1, 0));  // a cell on the second page
  Band b[2] = {{0, 0, 0}, {2, 320, 0}};
  ppu.setBands(Ppu::BACK, b, 2);
  flushInto(ppu);
  // band 1 shows map x 320.. at screen x 0, rows 2 on: map cell 40 is at x 0, but its row 0 is in band 0
  ppu.put(Ppu::BACK, 40, 3, cell(1, 0));
  TEST_ASSERT_EQUAL(1, flushInto(ppu));
  TEST_ASSERT_EQUAL_HEX16(rgb565(MASTER_RGB[WHITE]), px(0, 24));
  TEST_ASSERT_EQUAL_HEX16(rgb565(MASTER_RGB[BLACK]), px(0, 0));
  assertPushedIsFull(ppu);
}

void test_the_front_layer_covers_the_back_except_tile_0() {
  ppu.fill(Ppu::BACK, 0, 0, MAP, MAP, cell(1, 0));
  ppu.put(Ppu::FORE, 1, 1, cell(2, 0));
  flushInto(ppu);
  TEST_ASSERT_EQUAL_HEX16(rgb565(MASTER_RGB[0x01]), px(8, 8));
  TEST_ASSERT_EQUAL_HEX16(rgb565(MASTER_RGB[WHITE]), px(0, 0));
  ppu.scroll(Ppu::FORE, -8, 0);  // the front layer moves right by a cell
  flushInto(ppu);
  TEST_ASSERT_EQUAL_HEX16(rgb565(MASTER_RGB[0x01]), px(16, 8));
  TEST_ASSERT_EQUAL_HEX16(rgb565(MASTER_RGB[WHITE]), px(8, 8));
  assertPushedIsFull(ppu);
}

void test_touch_tile_redraws_a_ram_tile() {
  ppu.put(Ppu::BACK, 7, 7, cell(2, 0));
  flushInto(ppu);
  plot(&bank0[2 * TILE_WORDS], 0, 0, 3);
  ppu.touchTile(2);
  TEST_ASSERT_EQUAL(1, flushInto(ppu));
  TEST_ASSERT_EQUAL_HEX16(rgb565(MASTER_RGB[WHITE]), px(56, 56));
}

void test_text_lands_at_ascii_tiles() {
  TEST_ASSERT_EQUAL(5, text(ppu, Ppu::BACK, 2, 0, "ABC", 0, 0x20));
  TEST_ASSERT_EQUAL(cell('A', 0), ppu.at(Ppu::BACK, 2, 0));
}

void test_colour_keyed_front_shows_the_back_through_colour_0() {
  ppu.fill(Ppu::BACK, 0, 0, MAP, MAP, cell(1, 0));                   // white everywhere
  for (int y = 0; y < TILE; ++y) bank0[3 * TILE_WORDS + y] = 0x0FFF;  // tile 3: two clear pixels, six colour 3
  ppu.setBgPalette(2, BLACK, 0x06, 0x16, 0x26);
  ppu.put(Ppu::FORE, 0, 0, cell(3, 2));
  ppu.setLayer(Ppu::FORE, true, KEY_COLOUR);
  flushInto(ppu);
  TEST_ASSERT_EQUAL_HEX16(rgb565(MASTER_RGB[WHITE]), px(0, 0));
  TEST_ASSERT_EQUAL_HEX16(rgb565(MASTER_RGB[0x26]), px(2, 0));
  ppu.setLayer(Ppu::FORE, true, KEY_CELL);
  flushInto(ppu);
  TEST_ASSERT_EQUAL_HEX16(rgb565(MASTER_RGB[BLACK]), px(0, 0));
  assertPushedIsFull(ppu);
}

// A raster split: one palette, two sets of colours, the line between them a cell row; only the
// cells it changes are pushed again.
void test_a_palette_split_changes_colours_above_a_row() {
  ppu.fill(Ppu::BACK, 0, 0, COLS, ROWS, cell(1, 1));  // colour 3 everywhere, palette 1
  flushInto(ppu);
  const uint16_t own = px(4, 100);
  ppu.setBgPaletteAbove(5, 1, BLACK, 0x06, 0x16, WHITE);
  TEST_ASSERT_EQUAL(5 * COLS, flushInto(ppu));
  TEST_ASSERT_EQUAL_HEX16(rgb565(MASTER_RGB[WHITE]), px(4, 4));  // row 0: the split's colours
  TEST_ASSERT_EQUAL_HEX16(own, px(4, 100));                       // row 12: its own
  TEST_ASSERT_EQUAL_HEX16(own, px(4, 40));                        // row 5, the split's row: its own
  assertPushedIsFull(ppu);
  ppu.setBgPaletteAbove(0, 1, 0, 0, 0, 0);  // ended
  flushInto(ppu);
  TEST_ASSERT_EQUAL_HEX16(own, px(4, 4));
  assertPushedIsFull(ppu);
}

void test_cycle_rotates_colours_1_to_3() {
  ppu.setBgPalette(3, BLACK, 0x01, 0x02, 0x03);
  ppu.cycle(3);
  const uint8_t* q = ppu.bgPalette(3);
  TEST_ASSERT_EQUAL_HEX8(BLACK, q[0]);
  TEST_ASSERT_EQUAL_HEX8(0x03, q[1]);
  TEST_ASSERT_EQUAL_HEX8(0x01, q[2]);
  TEST_ASSERT_EQUAL_HEX8(0x02, q[3]);
}

void test_a_wipe_replaces_cells_in_steps() {
  ppu.fill(Ppu::BACK, 32, 0, COLS, ROWS, cell(1, 0));  // the next screen, off to the right
  int total = 0;
  for (int s = 1; s <= 4; ++s) {
    wipe(ppu, Ppu::BACK, 32, 0, 0, 0, COLS, ROWS, Wipe::Diagonal, s, 4);
    const int n = flushInto(ppu);
    TEST_ASSERT_TRUE(n < COLS * ROWS / 2);
    total += n;
  }
  TEST_ASSERT_EQUAL(COLS * ROWS, total);
  assertPushedIsFull(ppu);
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_first_flush_pushes_every_cell);
  RUN_TEST(test_a_write_pushes_its_cell_only);
  RUN_TEST(test_drawing_over_itself_costs_nothing);
  RUN_TEST(test_a_palette_change_pushes_the_cells_using_it);
  RUN_TEST(test_fade_steps_the_master_palette);
  RUN_TEST(test_a_moved_sprite_pushes_where_it_was_and_is);
  RUN_TEST(test_sprite_behind_shows_only_over_colour_0);
  RUN_TEST(test_bands_scroll_separately);
  RUN_TEST(test_the_front_layer_covers_the_back_except_tile_0);
  RUN_TEST(test_colour_keyed_front_shows_the_back_through_colour_0);
  RUN_TEST(test_a_palette_split_changes_colours_above_a_row);
  RUN_TEST(test_cycle_rotates_colours_1_to_3);
  RUN_TEST(test_a_wipe_replaces_cells_in_steps);
  RUN_TEST(test_touch_tile_redraws_a_ram_tile);
  RUN_TEST(test_text_lands_at_ascii_tiles);
  return UNITY_END();
}
