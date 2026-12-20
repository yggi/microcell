#pragma once
#include <cmath>
#include <cstdint>

// A dream: what an instrument's empty screen shows while nobody plays (vox-cell's idle screen and boot, where it
// began), never the instrument's own cells, so nothing on it looks as if it should sound. An endless zoom into a
// field of coloured tiles, each filled with a pattern of its own (checks, stripes, nested squares, diagonals,
// scattered dots, gradients, crosses) of tiles smaller still: as one tile grows to fill the screen, its pattern's
// tiles dissolve out of its colour one by one (a ripple from its middle and a scatter, each swinging round the
// colour wheel on the way), the whole palette turning slowly, and the zoom goes on into one of them, level after
// level. A touch slows it to a stop at the depth it reached; idle again, it goes on from there. Pure: the host
// calls update() each frame and paint() for each part of the screen it redraws, into anything with
// fillRect(x, y, w, h, rgb565).
namespace mc::screen::dream {

static constexpr int G = 6;          // tiles a side, at every level
static constexpr int KINDS = 7;      // the patterns
static constexpr float LEVEL_MS = 16000.0f;  // a level's zoom at full speed
static constexpr float SPIN_MS = 120000.0f;  // the colours' slow turn round the wheel, at full speed

// A tile: who it is (its children follow from it), its colour and its pattern
struct Node {
  uint32_t id = 0x51ED27u;
  float hue = 200, sat = 0.7f, val = 0.8f;  // hue in degrees
  uint8_t kind = 0;
};

inline uint32_t mix32(uint32_t h) {
  h ^= h >> 16, h *= 0x7FEB352Du;
  h ^= h >> 15, h *= 0x846CA68Bu;
  return h ^ (h >> 16);
}

// What tone a pattern gives the child at (i, j): 0 its own colour, 1 a neighbour hue, 2 a dark one, 3 light
inline int tone(const Node& n, int i, int j) {
  const int m = G / 2;
  switch (n.kind) {
    case 0: return (i + j) % 2 ? 1 : 0;                                    // checks
    case 1: return (n.id >> 3 & 1 ? i : j) % 2 ? 2 : 0;                    // stripes
    case 2: {                                                              // nested squares
      const int di = i < m ? m - 1 - i : i - m, dj = j < m ? m - 1 - j : j - m;
      return (di > dj ? di : dj) % 2 ? 1 : 3;
    }
    case 3: return (i + j) % 3 == 0 ? 2 : (i + j) % 3 == 1 ? 0 : 1;        // diagonals
    case 4: return mix32(n.id ^ static_cast<uint32_t>(i * G + j + 7)) % 5 == 0 ? 3 : 2;  // scattered dots
    case 5: return (i + j) * 4 / (2 * G - 1);                              // a gradient, 0 to 3
    default: return i == m - 1 || i == m || j == m - 1 || j == m ? 1 : 0;  // a cross
  }
}

inline Node child(const Node& n, int i, int j) {
  Node c;
  c.id = mix32(n.id ^ (static_cast<uint32_t>(i * G + j + 1) * 0x9E3779B9u));
  const int t = tone(n, i, j);
  const float wander = static_cast<float>(c.id >> 8 & 63) - 31.5f;  // each a little its own
  static constexpr float SHIFT[4] = {0, 0, -25, 15};
  float neighbour = 60.0f + static_cast<float>(n.id >> 12 & 127);  // the parent's second hue, 60 to 187 degrees on
  c.hue = n.hue + (t == 1 ? neighbour : SHIFT[t]) + 0.4f * wander;
  c.hue -= 360.0f * std::floor(c.hue / 360.0f);
  // (muted: the dream is a background)
  static constexpr float VAL[4] = {0.56f, 0.48f, 0.24f, 0.66f};
  static constexpr float SAT[4] = {0.42f, 0.5f, 0.34f, 0.26f};
  c.val = VAL[t], c.sat = SAT[t];
  c.kind = static_cast<uint8_t>(c.id % KINDS);
  return c;
}

// The child the zoom goes into: one of the inner ones, so the screen stays covered
inline int focusOf(const Node& n) {
  const uint32_t h = mix32(n.id ^ 0xF0C05u);
  return static_cast<int>(1 + h % (G - 2)) * G + static_cast<int>(1 + (h >> 8) % (G - 2));  // i * G + j
}

inline uint32_t rgb(const Node& n, float shift = 0) {
  float deg = n.hue + shift;
  deg -= 360.0f * std::floor(deg / 360.0f);
  const float h = deg / 60.0f, c = n.val * n.sat, x = c * (1.0f - std::fabs(std::fmod(h, 2.0f) - 1.0f)), m = n.val - c;
  float r = 0, g = 0, b = 0;
  switch (static_cast<int>(h) % 6) {
    case 0: r = c, g = x; break;
    case 1: r = x, g = c; break;
    case 2: g = c, b = x; break;
    case 3: g = x, b = c; break;
    case 4: r = x, b = c; break;
    default: r = c, b = x; break;
  }
  const auto ch = [&](float v) { return static_cast<uint32_t>((v + m) * 255.0f + 0.5f); };
  return ch(r) << 16 | ch(g) << 8 | ch(b);
}
// a toward b by k (0 to 1), as 0xRRGGBB
inline uint32_t blend(uint32_t a, uint32_t b, float k) {
  const auto ch = [&](int s) {
    const float x = static_cast<float>(a >> s & 0xFF), y = static_cast<float>(b >> s & 0xFF);
    return static_cast<uint32_t>(x + (y - x) * k + 0.5f) << s;
  };
  return ch(16) | ch(8) | ch(0);
}
inline uint16_t to565(uint32_t c) {
  return static_cast<uint16_t>((c >> 8 & 0xF800) | (c >> 5 & 0x07E0) | (c >> 3 & 0x001F));
}

class Dream {
public:
  Node at;            // the tile the screen is inside now: at `f` 0 it fills the screen
  float f = 0;        // the way into its focused child, 0 to 1
  uint32_t depth = 0;  // levels gone in
  float speed = 0;    // 0 still, 1 at full speed
  float spin = 0;     // degrees the colours have turned

  void seed(uint32_t s) {
    at = Node{};
    at.id = mix32(s | 1u), at.hue = static_cast<float>(mix32(s) % 360u), at.kind = static_cast<uint8_t>(at.id % KINDS);
    at.sat = 0.42f, at.val = 0.56f;
    f = 0, depth = 0;
  }
  // dt ms on; `run`: zooming, else slowing to a stop (over about 1.2 s)
  void update(float dtMs, bool run) {
    const float want = run ? 1.0f : 0.0f;
    speed += (want - speed) * (1.0f - std::exp(-dtMs / (run ? 1500.0f : 400.0f)));
    if (!run && speed < 0.002f) speed = 0;
    f += speed * dtMs / LEVEL_MS;
    spin += speed * dtMs * 360.0f / SPIN_MS;
    spin -= 360.0f * std::floor(spin / 360.0f);
    while (f >= 1.0f) {
      const int k = focusOf(at);
      at = child(at, k / G, k % G);
      f -= 1.0f, ++depth;
    }
  }

  // The part of a `screen`-wide view from (ox, oy), w x h, into g, `light` of the way from `ground` (0xRRGGBB)
  template <class Gfx> void paint(Gfx& g, int ox, int oy, int w, int h, int screen, float light, uint32_t ground) const {
    const int k = focusOf(at);
    const float S = static_cast<float>(screen) * std::pow(static_cast<float>(G), f);  // the tile's side on screen
    const float qx = static_cast<float>(k % G) / (G - 1), qy = static_cast<float>(k / G) / (G - 1);  // the still point
    const float bx = screen * qx - S * qx, by = screen * qy - S * qy;  // the tile's corner on screen
    const float cs = S / G, gs = cs / G;
    // the grandchildren's emergence: each dissolves in at a moment of its own, a ripple out from its tile's middle
    // and a scatter, its colour swinging round the wheel on the way
    const float u = f * 1.25f > 1.0f ? 1.0f : f * 1.25f;
    const auto span = [](float base, float size, int from, int to, int& a, int& b) {
      a = static_cast<int>(std::floor((static_cast<float>(from) - base) / size));
      b = static_cast<int>(std::floor((static_cast<float>(to) - base) / size));
      a = a < 0 ? 0 : a, b = b > G - 1 ? G - 1 : b;
    };
    const auto box = [&](float x0, float y0, float size, int inset, uint16_t col) {
      int x = static_cast<int>(std::lround(x0)) + inset, y = static_cast<int>(std::lround(y0)) + inset;
      int x1 = static_cast<int>(std::lround(x0 + size)) - inset, y1 = static_cast<int>(std::lround(y0 + size)) - inset;
      x = x < ox ? ox : x, y = y < oy ? oy : y, x1 = x1 > ox + w ? ox + w : x1, y1 = y1 > oy + h ? oy + h : y1;
      if (x1 > x && y1 > y) g.fillRect(x - ox, y - oy, x1 - x, y1 - y, col);
    };
    int i0, i1, j0, j1;
    span(bx, cs, ox, ox + w - 1, j0, j1);
    span(by, cs, oy, oy + h - 1, i0, i1);
    for (int i = i0; i <= i1; ++i)
      for (int j = j0; j <= j1; ++j) {
        const Node c = child(at, i, j);
        const uint32_t cc = rgb(c, spin);
        const float cx = bx + j * cs, cy = by + i * cs;
        box(cx, cy, cs, 0, to565(blend(ground, cc, light)));
        if (u <= 0.001f) continue;
        int a0, a1, b0, b1;
        span(cx, gs, ox, ox + w - 1, b0, b1);
        span(cy, gs, oy, oy + h - 1, a0, a1);
        for (int a = a0; a <= a1; ++a)
          for (int b = b0; b <= b1; ++b) {
            const Node gk = child(c, a, b);
            const float da = a - (G - 1) * 0.5f, db = b - (G - 1) * 0.5f;
            const float from = 0.4f * static_cast<float>(gk.id >> 20 & 1023) / 1023.0f + 0.3f * std::sqrt(da * da + db * db) / 3.6f;
            float k = (u - from) / 0.3f;
            k = k < 0 ? 0 : k > 1 ? 1 : k * k * (3.0f - 2.0f * k);
            if (k <= 0.001f) continue;  // still its parent's colour
            const float swing = 110.0f * std::sin(3.14159265f * k);
            const uint32_t gc = blend(cc, rgb(gk, spin + swing), k);
            const int inset = static_cast<int>(k * (1.0f - k) * gs * 0.5f);  // a gap while it dissolves in
            box(cx + b * gs, cy + a * gs, gs, inset, to565(blend(ground, gc, light)));
          }
      }
  }
};

}  // namespace mc::screen::dream
