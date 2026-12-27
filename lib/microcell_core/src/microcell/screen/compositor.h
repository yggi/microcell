#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>

// A screen drawn in square tiles, three layers deep, each tile composed whole in a sprite and pushed in one go: the
// ground (a background the device paints, e.g. a dream), a grid of cells (each a 32-bit look the device paints from)
// and an overlay of shapes. Each frame every layer says what it wants; a tile is drawn again only where a cell's look
// or a shape differs from what the tile shows (a shape that moved dirties the tiles it left and the ones it
// reaches), so nothing a layer drew is left behind and nothing is seen half drawn. Given a second, cell-sized sprite,
// a tile whose overlay stayed as it was and only a few of whose cells changed draws just those cells (each composed
// whole the same way, its ground, its look, the shapes over it): on a panel that is written slowly (vox-cell's frame
// in PSRAM) the pixels pushed are what a frame costs. Lifted from vox-cell's play.h (devices/voxcell) @ 8c9606e,
// where it began.
//
// Pure: drawing goes through the sprite type `G` (LovyanGFX's LGFX_Sprite has every call it makes: fillScreen,
// fillRect, drawCircle, fillCircle, fillSmoothCircle, fillArc, fillTriangle) and a `Painter` the device supplies:
//   void ground(G&, int ox, int oy, int size)                  the background of the tile (or cell) at (ox, oy)
//   void cell(G&, int i, uint32_t look, int x, int y)          cell i's look, at (x, y) in the sprite
//   void text(G&, const Shape&, int x, int y)                  a Text shape, its font the device's (Shape::index)
//   void custom(G&, const Shape&, int x, int y)                a Custom shape (an icon, a thumbnail: Shape::index)
//   void push(G&, int ox, int oy)                              the tile (or cell) composed, to the panel
namespace mc::screen {

struct Shape {
  // Ring: two circles r; Disc: a smooth disc r; Band: a straight stroke x,y to x2,y2, w wide (as two triangles);
  // Arc: from x2 to y2 degrees, w thick, outer radius r; Text: r its half width; Custom: the painter's, r its reach
  enum Kind : uint8_t { Ring, Disc, Band, Arc, Text, Custom };
  uint8_t kind = Ring, index = 0, w = 0, tag = 0;  // index: a text's font, a custom's kind; tag: the device's
  int16_t x = 0, y = 0, x2 = 0, y2 = 0, r = 0;
  uint16_t colour = 0;
  const char* text = nullptr;
  bool operator==(const Shape& o) const {
    return kind == o.kind && index == o.index && w == o.w && tag == o.tag && x == o.x && y == o.y && x2 == o.x2 && y2 == o.y2 &&
           r == o.r && colour == o.colour && text == o.text;
  }
  bool operator!=(const Shape& o) const { return !(*this == o); }
  void bounds(int& x0, int& y0, int& x1, int& y1) const {
    switch (kind) {
      case Band: {
        const int m = w / 2 + 2;
        x0 = std::min(x, x2) - m, x1 = std::max(x, x2) + m, y0 = std::min(y, y2) - m, y1 = std::max(y, y2) + m;
        return;
      }
      case Text: x0 = x - r - 2, x1 = x + r + 2, y0 = y - 20, y1 = y + 20; return;
      case Arc: {  // its ends at both radii, and the circle's extremes it passes
        float lx = 1e9f, ly = 1e9f, hx = -1e9f, hy = -1e9f;
        const auto at = [&](float deg, float rad) {
          const float a = deg / 57.2957795f, px = x + rad * std::cos(a), py = y + rad * std::sin(a);
          lx = std::min(lx, px), hx = std::max(hx, px), ly = std::min(ly, py), hy = std::max(hy, py);
        };
        const float a0 = x2, a1 = y2 < x2 ? y2 + 360.0f : y2;
        for (float rad : {static_cast<float>(r), static_cast<float>(r - w)}) at(a0, rad), at(a1, rad);
        for (float q = std::ceil(a0 / 90.0f) * 90.0f; q <= a1; q += 90.0f) at(q, r);
        x0 = static_cast<int>(lx) - 2, x1 = static_cast<int>(hx) + 2, y0 = static_cast<int>(ly) - 2, y1 = static_cast<int>(hy) + 2;
        return;
      }
      default: x0 = x - r - 2, x1 = x + r + 2, y0 = y - r - 2, y1 = y + r + 2; return;
    }
  }
  // Whether it reaches the square of `size` at (ox, oy): its bounds, and for a band its own stroke (a long band
  // from a corner crosses only a few of the tiles its bounds span)
  bool meets(int ox, int oy, int size) const {
    int x0, y0, x1, y1;
    bounds(x0, y0, x1, y1);
    if (x1 < ox || y1 < oy || x0 >= ox + size || y0 >= oy + size) return false;
    if (kind == Ring || kind == Arc) {  // a thin round line: only the squares its band of radii crosses
      const float nx = std::max(static_cast<float>(ox), std::min(static_cast<float>(x), static_cast<float>(ox + size))) - x;
      const float ny = std::max(static_cast<float>(oy), std::min(static_cast<float>(y), static_cast<float>(oy + size))) - y;
      const float fx = std::max(std::fabs(static_cast<float>(ox - x)), std::fabs(static_cast<float>(ox + size - x)));
      const float fy = std::max(std::fabs(static_cast<float>(oy - y)), std::fabs(static_cast<float>(oy + size - y)));
      const float inner = static_cast<float>(kind == Ring ? r - 2 : r - w) - 1.5f, outer = r + 1.5f;
      return nx * nx + ny * ny <= outer * outer && fx * fx + fy * fy >= inner * inner;
    }
    if (kind != Band) return true;
    const float h = size * 0.5f, px = ox + h - x, py = oy + h - y, dx = x2 - x, dy = y2 - y;
    const float len = dx * dx + dy * dy;
    float u = len > 0 ? (px * dx + py * dy) / len : 0;
    u = u < 0 ? 0 : u > 1 ? 1 : u;
    const float ex = px - u * dx, ey = py - u * dy, reach = h * 1.4143f + w * 0.5f + 2;
    return ex * ex + ey * ey <= reach * reach;
  }
};

// A straight band `w` wide from (x0, y0) to (x1, y1), as two triangles (LovyanGFX's drawWideLine smooths its edges
// pixel by pixel over its whole box: a fan of long bands from a corner was the slowest thing on vox-cell's screen)
template <class G> void band(G& g, int x0, int y0, int x1, int y1, int w, uint16_t col) {
  const float dx = static_cast<float>(x1 - x0), dy = static_cast<float>(y1 - y0), len = std::sqrt(dx * dx + dy * dy);
  if (len < 0.5f) return g.fillCircle(x0, y0, w / 2, col);
  const float h = w * 0.5f, nx = -dy / len * h, ny = dx / len * h;
  const int ax = static_cast<int>(std::lround(x0 + nx)), ay = static_cast<int>(std::lround(y0 + ny));
  const int bx = static_cast<int>(std::lround(x0 - nx)), by = static_cast<int>(std::lround(y0 - ny));
  const int cx = static_cast<int>(std::lround(x1 - nx)), cy = static_cast<int>(std::lround(y1 - ny));
  const int ex = static_cast<int>(std::lround(x1 + nx)), ey = static_cast<int>(std::lround(y1 + ny));
  g.fillTriangle(ax, ay, bx, by, cx, cy, col);
  g.fillTriangle(ax, ay, cx, cy, ex, ey, col);
}

// A W x H screen of TILE-pixel tiles over a grid of CELL-pixel cells (CELL divides TILE), with SHAPES overlay shapes
template <int W, int H, int TILE, int CELL, int SHAPES> class Compositor {
public:
  static_assert(W % TILE == 0 && H % TILE == 0 && TILE % CELL == 0, "tiles whole, cells whole in a tile");
  static constexpr int TX = W / TILE, TY = H / TILE, COLS = W / CELL, ROWS = H / CELL, CELLS = COLS * ROWS, CPT = TILE / CELL;

  uint32_t want[CELLS] = {};  // each cell's look this frame, as the device writes it (0: none)

  // A shape for this frame's overlay, in order (later over earlier); past SHAPES, a spare that is never drawn
  Shape& add(Shape::Kind k, uint16_t colour) {
    if (count >= SHAPES) return spare = Shape{}, spare;
    Shape& s = shapes[count++];
    s = Shape{};
    s.kind = k, s.colour = colour;
    return s;
  }
  void clearShapes() { count = 0; }
  int shapeCount() const { return count; }
  const Shape& shape(int k) const { return shapes[k]; }

  // Every tile drawn at the next frame (a palette changed, the ground moved)
  void invalidate() { all = true; }
  void markRect(int x0, int y0, int x1, int y1) {
    if (x1 < 0 || y1 < 0) return;
    const int t0 = std::max(0, x0 / TILE), t1 = std::min(TX - 1, x1 / TILE);
    const int u0 = std::max(0, y0 / TILE), u1 = std::min(TY - 1, y1 / TILE);
    for (int v = u0; v <= u1; ++v)
      for (int t = t0; t <= t1; ++t) dirty[v * TX + t] = true;
  }
  // The last frame's tiles drawn whole, and cells drawn alone
  int drawn() const { return lastDrawn; }
  int cellsDrawn() const { return lastCells; }
  // A tile with more cells changed than this is drawn whole (one push instead of several)
  static constexpr int CELLS_ALONE = CPT * CPT / 2;

  // The frame: the tiles where a layer differs from what they show, drawn
  template <class G, class P> void frame(G& g, P& painter) { frame(g, static_cast<G*>(nullptr), painter); }
  // the same, a tile where only cells changed (CELLS_ALONE of them at most) drawn cell by cell in `cg` (CELL x CELL)
  template <class G, class P> void frame(G& g, G& cg, P& painter) { frame(g, &cg, painter); }

private:
  template <class G, class P> void frame(G& g, G* cg, P& painter) {
    std::memset(dirty, all || !once ? 1 : 0, sizeof(dirty));
    all = false;
    const int most = std::max(count, shownCount);
    for (int k = 0; k < most; ++k) {
      if (k < count && k < shownCount && shapes[k] == was[k]) continue;
      if (k < count) markShape(shapes[k]);
      if (k < shownCount) markShape(was[k]);
    }
    int changed[TX * TY] = {};
    for (int i = 0; i < CELLS; ++i)
      if (want[i] != shown[i]) ++changed[(i / COLS / CPT) * TX + (i % COLS) / CPT];
    lastDrawn = lastCells = 0;
    for (int v = 0; v < TY; ++v)
      for (int t = 0; t < TX; ++t) {
        const int k = v * TX + t;
        if (dirty[k] || (changed[k] && (!cg || changed[k] > CELLS_ALONE))) {
          compose(g, painter, t, v), ++lastDrawn;
          continue;
        }
        if (!changed[k]) continue;
        for (int r = 0; r < CPT; ++r)
          for (int c = 0; c < CPT; ++c) {
            const int i = (v * CPT + r) * COLS + t * CPT + c;
            if (want[i] != shown[i]) composeCell(*cg, painter, i), ++lastCells;
          }
      }
    for (int k = 0; k < count; ++k) was[k] = shapes[k];
    shownCount = count, once = true;
  }

public:

private:
  void markShape(const Shape& s) {
    int x0, y0, x1, y1;
    s.bounds(x0, y0, x1, y1);
    if (x1 < 0 || y1 < 0) return;
    const int t0 = std::max(0, x0 / TILE), t1 = std::min(TX - 1, x1 / TILE);
    const int u0 = std::max(0, y0 / TILE), u1 = std::min(TY - 1, y1 / TILE);
    for (int v = u0; v <= u1; ++v)
      for (int t = t0; t <= t1; ++t)
        if (!dirty[v * TX + t] && s.meets(t * TILE, v * TILE, TILE)) dirty[v * TX + t] = true;
  }

  // Cell i alone, composed whole as a tile is: its ground, its look, the shapes over it
  template <class G, class P> void composeCell(G& g, P& painter, int i) {
    const int ox = (i % COLS) * CELL, oy = (i / COLS) * CELL;
    painter.ground(g, ox, oy, CELL);
    if (want[i]) painter.cell(g, i, want[i], 0, 0);
    shown[i] = want[i];
    overlay(g, painter, ox, oy, CELL);
    painter.push(g, ox, oy);
  }
  template <class G, class P> void overlay(G& g, P& painter, int ox, int oy, int size) {
    for (int k = 0; k < count; ++k) {
      const Shape& s = shapes[k];
      if (!s.meets(ox, oy, size)) continue;
      const int x = s.x - ox, y = s.y - oy;
      switch (s.kind) {
        case Shape::Ring: g.drawCircle(x, y, s.r, s.colour), g.drawCircle(x, y, s.r - 1, s.colour); break;
        case Shape::Disc: g.fillSmoothCircle(x, y, s.r, s.colour); break;
        case Shape::Band: band(g, x, y, s.x2 - ox, s.y2 - oy, s.w, s.colour); break;
        case Shape::Arc: g.fillArc(x, y, s.r, s.r - s.w, s.x2, s.y2, s.colour); break;
        case Shape::Text: painter.text(g, s, x, y); break;
        case Shape::Custom: painter.custom(g, s, x, y); break;
      }
    }
  }
  template <class G, class P> void compose(G& g, P& painter, int t, int v) {
    const int ox = t * TILE, oy = v * TILE;
    painter.ground(g, ox, oy, TILE);
    for (int r = 0; r < CPT; ++r)
      for (int c = 0; c < CPT; ++c) {
        const int i = (v * CPT + r) * COLS + t * CPT + c;
        if (want[i]) painter.cell(g, i, want[i], c * CELL, r * CELL);
        shown[i] = want[i];
      }
    overlay(g, painter, ox, oy, TILE);
    painter.push(g, ox, oy);
  }

  Shape shapes[SHAPES], was[SHAPES], spare;
  int count = 0, shownCount = 0, lastDrawn = 0, lastCells = 0;
  uint32_t shown[CELLS] = {};
  bool dirty[TX * TY] = {};
  bool all = true, once = false;
};

}  // namespace mc::screen
