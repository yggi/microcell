#pragma once
#include <cstdint>
#include <cstring>

// The coloured Game of Life behind vox-cell: a newborn cell takes the colour most of its three
// parents have, so colonies keep their colour and mix where they meet; a dying cell fades in its
// colour; the rule is Conway's unless `birth` and `survive` say otherwise. Pure. Its rule lifted from yggi/cell-overview engine/shared/life.js @ 24ddde2 (cellLife's
// step and its fade); the drawing is the device's. The hardware test runs it to measure frames.
namespace voxcell {

template <int COLS, int ROWS> class Life {
public:
  static constexpr int CELLS = COLS * ROWS;
  static constexpr uint8_t COLOURS = 12;

  // A soup: about `percent` of the cells alive, in random colours.
  void seed(uint32_t& rng, uint8_t percent) {
    for (int i = 0; i < CELLS; ++i) {
      state[i] = (next(rng) % 100) < percent ? static_cast<uint8_t>(1 + next(rng) % COLOURS) : 0;
      glow[i] = state[i] ? 255 : 0;
      hue[i] = state[i] ? state[i] - 1 : 0;
    }
  }

  // One generation; returns how many cells are alive. `births` gets the newborn cells' indices.
  int step() {
    int alive = 0;
    births = 0;
    for (int y = 0; y < ROWS; ++y) {
      const int ym = ((y + ROWS - 1) % ROWS) * COLS, y0 = y * COLS, yp = ((y + 1) % ROWS) * COLS;
      for (int x = 0; x < COLS; ++x) {
        const int xm = (x + COLS - 1) % COLS, xp = (x + 1) % COLS;
        const int nb[8] = {ym + xm, ym + x, ym + xp, y0 + xm, y0 + xp, yp + xm, yp + x, yp + xp};
        int n = 0;
        for (int j : nb) n += state[j] ? 1 : 0;
        const int i = y0 + x;
        const uint8_t s = state[i];
        if (s) {
          after[i] = (survive >> n) & 1 ? s : 0;
        } else if ((birth >> n) & 1) {
          uint8_t counts[COLOURS] = {};
          uint8_t best = 0, bestC = 0;
          for (int j : nb)
            if (state[j]) {
              const uint8_t c = state[j] - 1;
              if (++counts[c] > best) best = counts[c], bestC = c;
            }
          after[i] = 1 + bestC;
          if (births < MAX_BIRTHS) born[births++] = static_cast<uint16_t>(i);
        } else {
          after[i] = 0;
        }
        alive += after[i] ? 1 : 0;
      }
    }
    std::memcpy(state, after, sizeof(state));
    return alive;
  }

  // Each cell's glow eased toward alive (255) or dead (0), `rate` of 256 a frame; true where it
  // changed enough to draw again (`changed[i]`), and how many did.
  int fade(uint8_t rate) {
    int n = 0;
    for (int i = 0; i < CELLS; ++i) {
      const int target = state[i] ? 255 : 0;
      int g = glow[i];
      if (state[i]) hue[i] = state[i] - 1;
      const int d = ((target - g) * rate) / 256;
      const int moved = d ? d : (target > g ? 1 : target < g ? -1 : 0);
      g += moved;
      changed[i] = moved != 0;
      n += changed[i] ? 1 : 0;
      glow[i] = static_cast<uint8_t>(g);
    }
    return n;
  }

  // A finger's trail: a few live cells around (cx, cy) in one colour.
  void paint(int cx, int cy, uint8_t colour, uint32_t& rng) {
    for (int k = 0; k < 4; ++k) {
      const int gx = ((cx + static_cast<int>(next(rng) % 3) - 1) % COLS + COLS) % COLS;
      const int gy = ((cy + static_cast<int>(next(rng) % 3) - 1) % ROWS + ROWS) % ROWS;
      state[gy * COLS + gx] = static_cast<uint8_t>(1 + colour % COLOURS);
    }
  }

  // The rule as masks of neighbour counts: Conway's B3/S23 unless set (vox-cell's moods set others)
  uint16_t birth = 1u << 3, survive = 1u << 2 | 1u << 3;

  static constexpr int MAX_BIRTHS = 256;
  uint8_t state[CELLS] = {};
  uint8_t glow[CELLS] = {};
  uint8_t hue[CELLS] = {};
  bool changed[CELLS] = {};
  uint16_t born[MAX_BIRTHS] = {};
  int births = 0;

  static uint32_t next(uint32_t& s) {  // xorshift32
    s ^= s << 13;
    s ^= s >> 17;
    s ^= s << 5;
    return s;
  }

private:
  uint8_t after[CELLS] = {};
};

// cell-overview's palette (engine/web/assets/web.js @ 24ddde2), RGB888
static constexpr uint32_t LIFE_PALETTE[12] = {0x75B54B, 0x13AEA3, 0x999FCD, 0xB78FBF, 0xEB5D9D, 0xEB6F83,
                                              0xF28931, 0xFAB93E, 0x7EAE83, 0x3B5831, 0xB69D93, 0x584744};

}  // namespace voxcell
