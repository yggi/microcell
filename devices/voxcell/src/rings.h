#pragma once
#include <cmath>
#include <cstdint>
#include <cstdlib>

#include "instrument.h"

// vox-cell's settings, behind its corners (the touch scheme's corner rings): a finger held 1 s in a
// corner opens that corner's ring, an arc of items around it; lifting on an item picks it, lifting
// elsewhere picks nothing. Top left: the voice (its five macros and how far the field moves them, as
// rays from the corner, the moods as small buttons inside them); top right: the scale; bottom left: the sound (volume
// light and speed as rays from the corner (sunrays), the hardware test, MIDI on H1); bottom right:
// the scenes (lift on a slot to load it, rest on it 1.5 s to keep the field there). A fader follows
// the finger once it has rested
// on it ENGAGE_MS, so a finger crossing it on the way elsewhere leaves it be. A finger in a corner is kept from the field until it is clearly not
// opening a ring: lifted soon (it reaches the field as the tap it was) or moved out of the corner.
// Pure: the device draws what `open()` and `items()` say and acts on what `update()` returns.
namespace voxcell::rings {

enum class Corner : uint8_t { None, Voice, Scale, Sound, Scenes };
enum class Sound : uint8_t { Volume, Light, Speed, Test, Midi };
static constexpr int FADERS = 3;  // the sound ring's first three items
// The voice corner's rays (its first six items: the macros as the engine has them, then life), the five
// moods after them
enum class Macro : uint8_t { Bloom, Air, Glow, Weight, Grit, Life };
static constexpr int MACROS = 5, VOICE_RAYS = 6, MOODS = 5;

static constexpr int RAY_FROM = 150;  // the sound rays' feet, far enough out that they never touch
// A button (a circle round x, y, r its size), or a fader (w > 0): a ray from the corner x, y at `a`
// degrees up off the bottom edge (below 0: down off the top), from `from` to h pixels out, w wide; 0 at
// its inner end, 1 at its outer
struct Item {
  const char* label;
  int16_t x, y;
  int16_t w = 0, h = 0, a = 0, from = RAY_FROM, r = 36;
  bool fader() const { return w > 0; }
};

// What a lift did
struct Pick {
  Corner corner = Corner::None;
  int index = -1;
  bool keep = false;  // a scene slot rested on long enough: keep the field there (not load it)
  int fader = -1;     // a fader the finger holds now (every update while it does), its value 0 to 1
  float value = 0;
};

static constexpr int MAX_ITEMS = 12;

template <int SCREEN = 480> class Rings {
public:
  static constexpr int ZONE = 64;            // pixels from a corner a finger must land in
  static constexpr uint32_t OPEN_MS = 1000;  // held this long, the ring opens
  static constexpr uint32_t KEEP_MS = 1500;  // resting on a scene slot this long keeps the field there
  static constexpr int HIT = 44;             // an item's reach, pixels from its centre
  static constexpr uint32_t ENGAGE_MS = 150; // a finger resting on a fader this long moves it
  static constexpr int FADER_SLOP = 12;      // pixels beside a fader that still hold it

  // The fingers, before the field sees them: what the field gets in `out` (its count returned), and
  // what a lift picked in `pick`.
  int update(const instrument::Finger* f, int n, uint32_t now, instrument::Finger* out, Pick& pick) {
    pick = Pick{};
    if (corner_ != Corner::None) {  // a ring is open: every finger is the ring's
      const instrument::Finger* mine = find(f, n, held.id);
      if (!mine) {
        pick.corner = corner_, pick.keep = kept, pick.index = kept ? keptIndex : hot;
        close();
        return 0;
      }
      const int was = hot;
      hot = itemAt(mine->x, mine->y);
      if (hot != was) restSince = now, changed = true, keepProgress = 0, engaged = false;
      if (hot >= 0 && items_[hot].fader() && (engaged || now - restSince >= ENGAGE_MS)) {
        engaged = true;
        const float v = rayValue(items_[hot], mine->x, mine->y);
        pick.fader = hot, pick.value = v < 0 ? 0 : v > 1 ? 1 : v;
      }
      if (corner_ == Corner::Scenes && hot >= 0 && !kept) {
        keepProgress = static_cast<float>(now - restSince) / KEEP_MS;
        if (keepProgress >= 1) kept = true, keptIndex = hot, changed = true, keepProgress = 1;
      }
      return 0;
    }
    if (pending) {
      const instrument::Finger* mine = find(f, n, held.id);
      if (!mine) {  // lifted before the ring opened: the field gets it now, and next time sees it gone (a tap)
        pending = false;
        return copyBut(f, n, out, held.id, true);
      }
      if (n > 1 || cornerOf(mine->x, mine->y) != pendingCorner) {  // not a ring: the field's from here
        pending = false;
        return copy(f, n, out);
      }
      if (now - pendingAt >= OPEN_MS) {
        open(pendingCorner);
        pending = false;
        restSince = now;
        return 0;
      }
      return copyBut(f, n, out, held.id, false);
    }
    // a lone finger landing in a corner
    if (n == 1 && !wasDown) {
      const Corner c = cornerOf(f[0].x, f[0].y);
      if (c != Corner::None) {
        pending = true, pendingCorner = c, pendingAt = now, held = f[0];
        wasDown = true;
        return 0;
      }
    }
    wasDown = n > 0;
    return copy(f, n, out);
  }

  Corner open() const { return corner_; }
  // A finger resting in a corner before its ring opens: which, and how far (0 to 1) toward OPEN_MS
  Corner opening() const { return pending ? pendingCorner : Corner::None; }
  float openingProgress(uint32_t now) const {
    if (!pending) return 0;
    const float p = static_cast<float>(now - pendingAt) / OPEN_MS;
    return p < 0 ? 0 : p > 1 ? 1 : p;
  }
  int count() const { return count_; }
  const Item* items() const { return items_; }
  int hotItem() const { return hot; }
  float keeping() const { return keepProgress; }  // 0 to 1: how far a rest on a scene slot is
  // true once after the ring opened, closed or its hot item moved: draw it whole (keeping() is drawn as it grows)
  bool takeChanged() {
    const bool c = changed;
    changed = false;
    return c;
  }
  // where the ring's corner is
  void cornerPoint(int& x, int& y) const {
    x = corner_ == Corner::Scale || corner_ == Corner::Scenes ? SCREEN : 0;
    y = corner_ == Corner::Sound || corner_ == Corner::Scenes ? SCREEN : 0;
  }

private:
  static Corner cornerOf(int x, int y) {
    const bool l = x < ZONE, r = x >= SCREEN - ZONE, t = y < ZONE, b = y >= SCREEN - ZONE;
    if (t && l) return Corner::Voice;
    if (t && r) return Corner::Scale;
    if (b && l) return Corner::Sound;
    if (b && r) return Corner::Scenes;
    return Corner::None;
  }

  void open(Corner c) {
    corner_ = c;
    hot = -1, kept = false, keptIndex = -1, keepProgress = 0, changed = true, engaged = false;
    static const char* const VOICE[] = {"bloom", "air", "glow", "weight", "grit", "life", "garden", "tide", "moss", "rain", "coral"};
    static const char* const SCALE[] = {"pent min", "pent maj", "dorian", "lydian", "whole"};
    static const char* const SOUND[] = {"vol", "light", "speed", "test", "midi"};
    static const char* const SCENE[] = {"1", "2", "3", "4", "5", "6", "7", "8"};
    const char* const* labels = c == Corner::Voice ? VOICE : c == Corner::Scale ? SCALE : c == Corner::Sound ? SOUND : SCENE;
    count_ = c == Corner::Scenes ? 8 : c == Corner::Voice ? VOICE_RAYS + MOODS : 5;
    int cx, cy;
    cornerPoint(cx, cy);
    if (c == Corner::Voice) {
      // six rays down from the top-left corner, fanned from 8 to 82 degrees off the top edge, their feet
      // far enough out that they never touch; the moods small on an arc inside their feet
      for (int i = 0; i < VOICE_RAYS; ++i) {
        const int16_t a = static_cast<int16_t>(-8 - 74 * i / (VOICE_RAYS - 1));
        items_[i] = {labels[i], static_cast<int16_t>(cx), static_cast<int16_t>(cy), VOICE_W, RAY_TO, a, VOICE_FROM};
      }
      for (int i = 0; i < MOODS; ++i) {
        const float a = (14.0f + 62.0f * static_cast<float>(i) / (MOODS - 1)) / 57.2957795f;
        Item b{labels[VOICE_RAYS + i], static_cast<int16_t>(cx + MOOD_R * std::cos(a)), static_cast<int16_t>(cy + MOOD_R * std::sin(a))};
        b.r = 20;
        items_[VOICE_RAYS + i] = b;
      }
      return;
    }
    if (c == Corner::Sound) {
      // three rays from the corner, the buttons up the side
      static constexpr int16_t ANGLES[FADERS] = {10, 33, 56};
      for (int i = 0; i < FADERS; ++i) items_[i] = {labels[i], static_cast<int16_t>(cx), static_cast<int16_t>(cy), FADER_W, RAY_TO, ANGLES[i]};
      static constexpr float BUTTON_A = 76 / 57.2957795f, BUTTON_R[2] = {200, 340};
      for (int i = 0; i < 2; ++i)
        items_[FADERS + i] = {labels[FADERS + i], static_cast<int16_t>(cx + BUTTON_R[i] * std::cos(BUTTON_A)),
                              static_cast<int16_t>(cy - BUTTON_R[i] * std::sin(BUTTON_A))};
      return;
    }
    const float sx = cx ? -1.0f : 1.0f, sy = cy ? -1.0f : 1.0f;  // into the screen
    // on a quarter arc, from 12 to 78 degrees off the edge: five on one at 260 px, eight on two
    // (four at 190, four at 320), so no two items touch
    const bool two = count_ > 5;
    const int inner = (count_ + 1) / 2;
    for (int i = 0; i < count_; ++i) {
      const int ring = two && i >= inner ? 1 : 0, k = ring ? i - inner : i, of = two ? (ring ? count_ - inner : inner) : count_;
      const float r = two ? (ring ? 320.0f : 190.0f) : 260.0f;
      const float a = (12.0f + 66.0f * static_cast<float>(k) / (of - 1)) / 57.2957795f;
      items_[i] = {labels[i], static_cast<int16_t>(cx + sx * r * std::cos(a)), static_cast<int16_t>(cy + sy * r * std::sin(a))};
    }
  }
  static constexpr int16_t FADER_W = 44, RAY_TO = 400;
  static constexpr int16_t VOICE_W = 32, VOICE_FROM = 200, MOOD_R = 112;

  void close() {
    corner_ = Corner::None;
    count_ = 0;
    changed = true;
    wasDown = true;  // the finger is up; nothing lands again until a new touch
  }

  int itemAt(int x, int y) const {
    for (int i = 0; i < count_; ++i) {
      const Item& it = items_[i];
      if (!it.fader()) continue;
      float along, across;
      onRay(it, x, y, along, across);
      if (std::fabs(across) <= it.w / 2 + FADER_SLOP && along > it.from - FADER_SLOP && along < it.h + FADER_SLOP) return i;
    }
    int best = -1, bestD = HIT * HIT;
    for (int i = 0; i < count_; ++i) {
      if (items_[i].fader()) continue;
      const int reach = items_[i].r + 8, dx = x - items_[i].x, dy = y - items_[i].y, d = dx * dx + dy * dy;
      if (d > reach * reach) continue;
      if (d < bestD) best = i, bestD = d;
    }
    return best;
  }

public:
  // (x, y) in a ray's terms: pixels out along it from the corner, and off it to the side
  static void onRay(const Item& it, int x, int y, float& along, float& across) {
    const float a = it.a / 57.2957795f, ux = std::cos(a), uy = std::sin(a);
    const float dx = static_cast<float>(x - it.x), dy = static_cast<float>(it.y - y);
    along = dx * ux + dy * uy, across = -dx * uy + dy * ux;
  }
  // Where (x, y) lies along a fader: 0 at its inner end, 1 at its outer (beyond: past them)
  static float rayValue(const Item& it, int x, int y) {
    float along, across;
    onRay(it, x, y, along, across);
    return (along - it.from) / (it.h - it.from);
  }

private:
  static const instrument::Finger* find(const instrument::Finger* f, int n, uint8_t id) {
    for (int i = 0; i < n; ++i)
      if (f[i].id == id) return &f[i];
    return nullptr;
  }
  int copy(const instrument::Finger* f, int n, instrument::Finger* out) {
    for (int i = 0; i < n; ++i) out[i] = f[i];
    wasDown = n > 0;
    return n;
  }
  // every finger but `id`; with `withHeld`, the held one first (a corner tap's down, late)
  int copyBut(const instrument::Finger* f, int n, instrument::Finger* out, uint8_t id, bool withHeld) {
    int k = 0;
    if (withHeld) out[k++] = held;
    for (int i = 0; i < n; ++i)
      if (f[i].id != id) out[k++] = f[i];
    return k;
  }

  Corner corner_ = Corner::None, pendingCorner = Corner::None;
  Item items_[MAX_ITEMS] = {};
  int count_ = 0, hot = -1, keptIndex = -1;
  bool pending = false, wasDown = false, kept = false, changed = false, engaged = false;
  instrument::Finger held{};
  uint32_t pendingAt = 0, restSince = 0;
  float keepProgress = 0;
};

}  // namespace voxcell::rings
