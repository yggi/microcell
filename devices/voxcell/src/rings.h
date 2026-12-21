#pragma once
#include <cmath>
#include <cstdint>
#include <cstdlib>

#include "instrument.h"

// vox-cell's settings, behind its corners (the touch scheme's corner rings): a finger held 1 s in a
// corner opens that corner's ring, circles round it: buttons, and knobs that turn. Top left: the voice
// (its five macros and how far the field moves them, as knobs; the moods as small buttons beyond them);
// top right: the scale (buttons on the outer arc), the drums (five knobs inside them) and the melody's level;
// bottom left: the sound (volume, light and speed as knobs, the hardware test, MIDI on H1, about: a page with the project's
// link); bottom right: the scenes (lift on a slot to load it, rest on it 1.5 s to keep the field there).
// The overlay speaks in circles: a button is a disc, a knob a disc with its value as an arc round it.
//
// A knob is grabbed by a finger that rests on it ENGAGE_MS (one crossing it on the way elsewhere leaves it
// be), or at once by a finger landing on it, and turns with the finger's angle round its middle (KNOB_SWEEP
// degrees end to end) until that finger lifts, wherever it goes. Lifting on a button picks it. After a lift
// the ring stays out LINGER_MS: a finger landing on one of its items again goes on with it (a knob grabbed at
// once), one landing elsewhere closes it (and is the ring's, not the field's). A finger in a corner is kept
// from the field until it is clearly not opening a ring: lifted soon (it reaches the field as the tap it was)
// or moved out of the corner.
// Pure: the device draws what `open()` and `items()` say and acts on what `update()` returns.
namespace voxcell::rings {

enum class Corner : uint8_t { None, Voice, Scale, Sound, Scenes };
enum class Sound : uint8_t { Volume, Light, Speed, Test, Midi, About };
static constexpr int SOUND_KNOBS = 3;  // the sound ring's first three items
// The voice corner's knobs (its first six items: the macros as the engine has them, then life), the five
// moods after them
enum class Macro : uint8_t { Bloom, Air, Glow, Weight, Grit, Life };
static constexpr int MACROS = 5, VOICE_KNOBS = 6, MOODS = 5;
// The scale corner: five scales, then the drums' knobs, then the melody's level (beside the drums')
enum class Drum : uint8_t { Level, Tone, Decay, Snap, Evolve };
static constexpr int SCALES = 5, DRUM_KNOBS = 5, MELODY_KNOB = SCALES + DRUM_KNOBS;

// An item: a circle round x, y, r its size; a knob when `knob`
struct Item {
  const char* label;
  int16_t x, y;
  int16_t r = 36;
  bool knob = false;
};

// What the fingers did in a ring
struct Pick {
  Corner corner = Corner::None;
  int index = -1;     // a button lifted on
  bool keep = false;  // a scene slot rested on long enough: keep the field there (not load it)
  int knob = -1;      // a knob a finger turns now (every update while it does), and how far since the last
  float delta = 0;    // update, of its whole range
};

static constexpr int MAX_ITEMS = 12;

template <int SCREEN = 480> class Rings {
public:
  static constexpr int ZONE = 64;             // pixels from a corner a finger must land in
  static constexpr uint32_t OPEN_MS = 1000;   // held this long, the ring opens
  static constexpr uint32_t KEEP_MS = 1500;   // resting on a scene slot this long keeps the field there
  static constexpr int HIT = 8;               // pixels beyond an item's circle that still reach it
  static constexpr uint32_t ENGAGE_MS = 150;  // a finger resting on a knob this long grabs it
  static constexpr uint32_t LINGER_MS = 1200; // the ring stays out this long after a lift
  static constexpr float KNOB_SWEEP = 300;    // degrees a knob turns from its least to its most
  static constexpr int KNOB_DEAD = 12;        // a finger this near a knob's middle doesn't turn it

  // The fingers, before the field sees them: what the field gets in `out` (its count returned), and
  // what the ring's finger did in `pick`.
  int update(const instrument::Finger* f, int n, uint32_t now, instrument::Finger* out, Pick& pick) {
    pick = Pick{};
    if (corner_ != Corner::None) {  // a ring is out: every finger is the ring's
      if (!holding) {               // lingering after a lift
        if (n == 0) {
          if (now - lingerAt >= LINGER_MS) close(false);
          return 0;
        }
        const int i = itemAt(f[0].x, f[0].y);
        if (i < 0) {  // a touch away from it: the ring goes in, the touch kept from the field until it lifts
          close(true);
          swallowing = true, swallowId = f[0].id;
          return 0;
        }
        holding = true, held = f[0], hot = i, restSince = now, changed = true, keepProgress = 0, kept = false;
        if (items_[i].knob) grab(i, f[0]), pick.knob = i;
        return 0;
      }
      const instrument::Finger* mine = find(f, n, held.id);
      if (!mine) {  // lifted: a button picked; the ring lingers
        if (hot >= 0 && !items_[hot].knob) pick.corner = corner_, pick.keep = kept, pick.index = kept ? keptIndex : hot;
        holding = false, grabbed = -1, hot = -1, lingerAt = now, changed = true, keepProgress = 0;
        return 0;
      }
      if (grabbed >= 0) {  // a knob turns with the finger round its middle
        const Item& it = items_[grabbed];
        const float dx = static_cast<float>(mine->x - it.x), dy = static_cast<float>(mine->y - it.y);
        pick.knob = grabbed;
        if (dx * dx + dy * dy < KNOB_DEAD * KNOB_DEAD) {
          turning = false;
          return 0;
        }
        const float a = std::atan2(dy, dx) * 57.2957795f;  // clockwise on the screen
        if (turning) {
          float d = a - angle;
          while (d > 180) d -= 360;
          while (d < -180) d += 360;
          pick.delta = d / KNOB_SWEEP;
        }
        angle = a, turning = true;
        return 0;
      }
      const int was = hot;
      hot = itemAt(mine->x, mine->y);
      if (hot != was) restSince = now, changed = true, keepProgress = 0;
      if (hot >= 0 && items_[hot].knob && now - restSince >= ENGAGE_MS) grab(hot, *mine), pick.knob = hot;
      if (corner_ == Corner::Scenes && hot >= 0 && !kept) {
        keepProgress = static_cast<float>(now - restSince) / KEEP_MS;
        if (keepProgress >= 1) kept = true, keptIndex = hot, changed = true, keepProgress = 1;
      }
      return 0;
    }
    if (swallowing) {
      if (find(f, n, swallowId)) return copyBut(f, n, out, swallowId, false);
      swallowing = false;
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
        holding = true;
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
  int hotItem() const { return grabbed >= 0 ? grabbed : hot; }
  bool lingering() const { return corner_ != Corner::None && !holding; }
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
    hot = -1, grabbed = -1, kept = false, keptIndex = -1, keepProgress = 0, changed = true, turning = false;
    static const char* const VOICE[] = {"bloom", "air", "glow", "weight", "grit", "life", "garden", "tide", "moss", "rain", "coral"};
    static const char* const SCALE[] = {"pent min", "pent maj", "dorian", "lydian", "whole", "drums", "tone", "decay", "snap", "evolve", "melody"};
    static const char* const SOUND[] = {"vol", "light", "speed", "test", "midi", "about"};
    static const char* const SCENE[] = {"1", "2", "3", "4", "5", "6", "7", "8"};
    const char* const* labels = c == Corner::Voice ? VOICE : c == Corner::Scale ? SCALE : c == Corner::Sound ? SOUND : SCENE;
    count_ = c == Corner::Scenes ? 8 : c == Corner::Voice ? VOICE_KNOBS + MOODS : c == Corner::Scale ? SCALES + DRUM_KNOBS + 1 : 6;
    int cx, cy;
    cornerPoint(cx, cy);
    const float sx = cx ? -1.0f : 1.0f, sy = cy ? -1.0f : 1.0f;  // into the screen
    // an item `r` pixels out from the corner, `a` degrees off its horizontal edge
    const auto at = [&](int i, float r, float a, int16_t size, bool knob) {
      a /= 57.2957795f;
      items_[i] = {labels[i], static_cast<int16_t>(cx + sx * r * std::cos(a)), static_cast<int16_t>(cy + sy * r * std::sin(a)), size, knob};
    };
    switch (c) {
      case Corner::Voice:  // three knobs near, three further, the moods small beyond
        for (int i = 0; i < VOICE_KNOBS; ++i) at(i, i < 3 ? 150.0f : 272.0f, 15.0f + 30.0f * (i % 3), i < 3 ? 30 : 32, true);
        for (int i = 0; i < MOODS; ++i) at(VOICE_KNOBS + i, 388.0f, 12.0f + 66.0f * i / (MOODS - 1), 22, false);
        return;
      case Corner::Scale:  // the scales on the outer arc, the drums' knobs and the melody's inside, three and three
        for (int i = 0; i < SCALES; ++i) at(i, 388.0f, 12.0f + 66.0f * i / (SCALES - 1), 28, false);
        for (int i = 0; i <= DRUM_KNOBS; ++i) at(SCALES + i, i < 3 ? 150.0f : 272.0f, 15.0f + 30.0f * (i % 3), i < 3 ? 30 : 32, true);
        return;
      case Corner::Sound:  // three knobs round the corner, the buttons beyond
        for (int i = 0; i < SOUND_KNOBS; ++i) at(i, 172.0f, 15.0f + 30.0f * i, 34, true);
        at(SOUND_KNOBS, 312.0f, 30.0f, 36, false);
        at(SOUND_KNOBS + 1, 312.0f, 62.0f, 36, false);
        at(SOUND_KNOBS + 2, 412.0f, 46.0f, 30, false);
        return;
      default:  // the scenes: four at 190, four at 320, from 12 to 78 degrees
        for (int i = 0; i < count_; ++i) at(i, i < 4 ? 190.0f : 320.0f, 12.0f + 22.0f * (i % 4), 36, false);
        return;
    }
  }
  void grab(int i, const instrument::Finger& f) {
    grabbed = i, changed = true;
    const float dx = static_cast<float>(f.x - items_[i].x), dy = static_cast<float>(f.y - items_[i].y);
    turning = dx * dx + dy * dy >= KNOB_DEAD * KNOB_DEAD;
    angle = std::atan2(dy, dx) * 57.2957795f;
  }

  // the ring goes in; a finger still down is the ring's until it lifts
  void close(bool down) {
    corner_ = Corner::None;
    count_ = 0;
    holding = false, grabbed = -1, hot = -1;
    changed = true;
    wasDown = down;
  }

  int itemAt(int x, int y) const {
    int best = -1, bestD = 1 << 30;
    for (int i = 0; i < count_; ++i) {
      const int reach = items_[i].r + HIT, dx = x - items_[i].x, dy = y - items_[i].y, d = dx * dx + dy * dy;
      if (d <= reach * reach && d < bestD) best = i, bestD = d;
    }
    return best;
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
  int grabbed = -1;  // the knob the finger turns
  bool pending = false, wasDown = false, kept = false, changed = false, holding = false, turning = false, swallowing = false;
  uint8_t swallowId = 0;
  instrument::Finger held{};
  uint32_t pendingAt = 0, restSince = 0, lingerAt = 0;
  float keepProgress = 0, angle = 0;
};

}  // namespace voxcell::rings
