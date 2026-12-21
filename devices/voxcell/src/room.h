#pragma once
#include <cmath>
#include <cstdint>

// vox-cell's room: what a drum hears of the field round it. The living cells are walls (tiles), the empty field
// open air. From where a drum is struck RAYS rays go out across the field (not round it: its edges are open), each
// to the first living cell or out; neighbouring rays that stop at about the same distance are one wall. From that
// the strike's echoes, as image sources: a wall alone sends one echo back (a delay, from its side), two walls
// facing each other with the drum between them bounce it to and fro (a ping-pong, side to side, each bounce
// further and quieter), and open air rings long and dark (an arena: late, wide, diffuse echoes, more of them the
// more of the field is open). Open air also lets the drum itself ring longer; walls close round it damp it.
// Sound travels CELL_M metres a cell at 343 m/s, so a wall across the field answers 0.4 s later.
// Pure, float, no heap: the instrument fills each strike's echoes from it, the screen draws its waves by it.
namespace voxcell::room {

static constexpr int RAYS = 16;
static constexpr int MAX_ECHOES = 8, MAX_WALLS = 4;
static constexpr float CELL_M = 3.0f, SOUND_MS = 343.0f / 1000.0f;  // metres a cell; metres a millisecond
static constexpr float REFLECT = 0.6f;                              // what a wall gives back
static constexpr float NEAR = 8.0f;                                 // cells over which an echo falls by half

// An echo: after `delayMs`, at `gain` of the strike, from `pan` (-1 left to 1 right)
struct Echo {
  uint16_t delayMs = 0;
  float gain = 0, pan = 0;
};
// A wall: the rays' mean angle (degrees, clockwise from the right, as the screen's y runs down), how many rays
// it stops, and how far (cells)
struct Wall {
  float angle = 0, dist = 0;
  int rays = 0;
};
struct Room {
  float dist[RAYS] = {};  // cells to the wall each ray meets; < 0: open
  float open = 1;         // the share of rays that leave the field
  Wall wall[MAX_WALLS];
  int walls = 0;
  Echo echo[MAX_ECHOES];
  int echoes = 0;
  // the drum's own decay stretched by the room: open air longer, walls close round it shorter
  float decay = 1;
};

inline float rayAngle(int a) { return 360.0f * static_cast<float>(a) / RAYS; }

// The room at (x, y) in cells (its middle at + 0.5) on a field `cols` x `rows`, `solid(cx, cy)` whether a cell is a
// wall; the struck cell itself never is
template <class Solid> Room hear(float x, float y, int cols, int rows, Solid solid) {
  Room r;
  const int sx = static_cast<int>(x), sy = static_cast<int>(y);
  int open = 0;
  for (int a = 0; a < RAYS; ++a) {
    const float th = rayAngle(a) / 57.2957795f, dx = std::cos(th), dy = std::sin(th);
    r.dist[a] = -1;
    for (float d = 0.25f; d < cols + rows; d += 0.25f) {
      const int cx = static_cast<int>(std::floor(x + dx * d)), cy = static_cast<int>(std::floor(y + dy * d));
      if (cx < 0 || cy < 0 || cx >= cols || cy >= rows) break;
      if ((cx != sx || cy != sy) && solid(cx, cy)) {
        r.dist[a] = d;
        break;
      }
    }
    open += r.dist[a] < 0;
  }
  r.open = static_cast<float>(open) / RAYS;
  // walls: runs of neighbouring rays stopped within two cells of each other (round the circle)
  int start = 0;
  while (start < RAYS && r.dist[start] >= 0 && r.dist[(start + RAYS - 1) % RAYS] >= 0 &&
         std::fabs(r.dist[start] - r.dist[(start + RAYS - 1) % RAYS]) < 2.0f)
    ++start;
  if (start == RAYS) start = 0;  // closed all round within reach of each other: one ring of walls, from ray 0
  Wall found[RAYS];
  int count = 0;
  for (int k = 0; k < RAYS; ++k) {
    const int a = (start + k) % RAYS;
    if (r.dist[a] < 0) continue;
    const int prev = (a + RAYS - 1) % RAYS;
    const bool joins = k > 0 && r.dist[prev] >= 0 && std::fabs(r.dist[a] - r.dist[prev]) < 2.0f && count > 0;
    if (!joins) found[count++] = Wall{};
    Wall& w = found[count - 1];
    const float ang = rayAngle(a) + (rayAngle(a) < rayAngle(start) ? 360.0f : 0.0f);
    w.angle = (w.angle * static_cast<float>(w.rays) + ang) / static_cast<float>(w.rays + 1);
    w.dist = w.rays ? std::fmin(w.dist, r.dist[a]) : r.dist[a];
    ++w.rays;
  }
  // the nearest and widest first: by what each gives back
  const auto strength = [](const Wall& w) { return std::sqrt(static_cast<float>(w.rays) / RAYS) / (1.0f + w.dist / NEAR); };
  for (int i = 0; i < count; ++i)
    for (int j = i + 1; j < count; ++j)
      if (strength(found[j]) > strength(found[i])) {
        const Wall t = found[i];
        found[i] = found[j], found[j] = t;
      }
  r.walls = count < MAX_WALLS ? count : MAX_WALLS;
  for (int i = 0; i < r.walls; ++i) r.wall[i] = found[i], r.wall[i].angle = std::fmod(found[i].angle, 360.0f);

  const auto add = [&](float metres, float gain, float pan) {
    if (r.echoes >= MAX_ECHOES || gain < 0.02f) return;
    const float ms = metres / SOUND_MS;
    r.echo[r.echoes++] = {static_cast<uint16_t>(ms > 2000 ? 2000 : ms), gain, pan < -1 ? -1 : pan > 1 ? 1 : pan};
  };
  const auto panOf = [](float angle) { return 0.8f * std::cos(angle / 57.2957795f); };
  // two walls facing each other (more than 135 degrees apart, each two rays or more): the drum bounces between
  int pa = -1, pb = -1;
  for (int i = 0; i < r.walls && pa < 0; ++i)
    for (int j = i + 1; j < r.walls; ++j) {
      float apart = std::fabs(r.wall[i].angle - r.wall[j].angle);
      if (apart > 180) apart = 360 - apart;
      if (apart > 135 && r.wall[i].rays >= 2 && r.wall[j].rays >= 2) {
        pa = i, pb = j;
        break;
      }
    }
  if (pa >= 0) {
    // the images along their line: reflected in a, then b, then a ...; and in b, then a ...; nearest first
    const Wall &A = r.wall[pa], &B = r.wall[pb];
    const float a = A.dist, b = B.dist;
    const float cover = std::sqrt(static_cast<float>(A.rays + B.rays) / (2 * RAYS));
    float xa = 0, xb = 0;  // positions along the line, a's side negative
    for (int n = 1; n <= 3; ++n) {
      xa = (n % 2 ? -2 * a : 2 * b) - xa;  // a first
      xb = (n % 2 ? 2 * b : -2 * a) - xb;  // b first
      for (float x : {xa, xb}) {
        const float far = std::fabs(x);
        const float gain = cover * std::pow(REFLECT, static_cast<float>(n)) / (1.0f + far / (2 * NEAR));
        add(far * CELL_M, gain, x < 0 ? panOf(A.angle) : panOf(B.angle));
      }
    }
  }
  // every other wall: one echo back from its side
  for (int i = 0; i < r.walls; ++i) {
    if (i == pa || i == pb) continue;
    const Wall& w = r.wall[i];
    add(2 * w.dist * CELL_M, REFLECT * std::sqrt(static_cast<float>(w.rays) / RAYS) / (1.0f + w.dist / NEAR), panOf(w.angle));
  }
  // open air: an arena's late, wide, diffuse tail
  if (r.open > 0.25f) {
    static constexpr float LATE_MS[4] = {190, 330, 500, 720};
    for (int k = 0; k < 4; ++k)
      add(LATE_MS[k] * SOUND_MS, 0.34f * r.open * std::pow(0.72f, static_cast<float>(k)), k % 2 ? 0.7f : -0.7f);
  }
  // nearest walls damp the drum, open air lets it ring
  float nearest = 1e9f;
  for (int i = 0; i < r.walls; ++i) nearest = std::fmin(nearest, r.wall[i].dist);
  const float close = r.walls ? 1.0f / (1.0f + nearest / 3.0f) : 0.0f;
  r.decay = (0.8f + 0.5f * r.open) * (1.0f - 0.3f * close * (1.0f - r.open));
  return r;
}

}  // namespace voxcell::room
