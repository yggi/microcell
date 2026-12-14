#pragma once
#include <cstdint>

// Pure gesture & feedback primitives shared by every pad layout (natively unit-tested).
namespace ux {

// ---------------------------------------------------------------------------
// Tap = latch, Hold = momentary.
// The action engages on press (zero latency). On release, a press shorter than HOLD_MS stays
// latched (tap = toggle); a longer press reverts (hold = temporary). Each of the 16 pads is
// tracked independently, so several pads can be held/tapped at once.
// ---------------------------------------------------------------------------
class TapHold {
public:
  static constexpr uint32_t HOLD_MS = 300;

  // Remember the press and which action it engaged (caller-defined tag, e.g. Mute vs Solo).
  void press(uint8_t pad, uint32_t nowMs, uint8_t action) {
    if (pad >= 16) return;
    downMs[pad] = nowMs;
    actions[pad] = action;
    downMask |= static_cast<uint16_t>(1U << pad);
  }

  bool isDown(uint8_t pad) const { return pad < 16 && (downMask & (1U << pad)) != 0; }
  uint16_t heldMask() const { return downMask; }

  // Returns true when the engaged action must be reverted (the pad was held, not tapped).
  // `action` receives the tag that was engaged at press time.
  bool release(uint8_t pad, uint32_t nowMs, uint8_t& action) {
    if (!isDown(pad)) return false;
    downMask = static_cast<uint16_t>(downMask & ~(1U << pad));
    action = actions[pad];
    return (nowMs - downMs[pad]) >= HOLD_MS;
  }

  void reset() { downMask = 0; }

private:
  uint32_t downMs[16] = {};
  uint8_t  actions[16] = {};
  uint16_t downMask = 0;
};

// Linear decay of the last note-on velocity: 0..127 activity level for pad brightness/flash.
inline uint8_t activityLevel(uint8_t lastVel, uint32_t ageMs, uint32_t decayMs = 220) {
  if (lastVel == 0 || ageMs >= decayMs) return 0;
  return static_cast<uint8_t>((static_cast<uint32_t>(lastVel) * (decayMs - ageMs)) / decayMs);
}

// ---------------------------------------------------------------------------
// 7-bit pad colors (Launchkey RGB SysEx range 0..127)
// ---------------------------------------------------------------------------
struct Rgb {
  uint8_t r = 0, g = 0, b = 0;
  bool operator==(const Rgb& o) const { return r == o.r && g == o.g && b == o.b; }
};

constexpr Rgb OFF    {0x00, 0x00, 0x00};
constexpr Rgb WHITE  {0x7F, 0x7F, 0x7F};
constexpr Rgb RED    {0x70, 0x00, 0x00};
constexpr Rgb YELLOW {0x7F, 0x65, 0x00};
constexpr Rgb AMBER  {0x70, 0x40, 0x00};
constexpr Rgb TEAL   {0x00, 0x38, 0x44};
constexpr Rgb FAINT  {0x05, 0x05, 0x08};

// Scale a color by level/127 (level 0 = off).
inline Rgb scaled(Rgb c, uint8_t level) {
  return {static_cast<uint8_t>((c.r * level) / 127), static_cast<uint8_t>((c.g * level) / 127),
          static_cast<uint8_t>((c.b * level) / 127)};
}

// Blend `a` towards `b` by t/127.
inline Rgb mix(Rgb a, Rgb b, uint8_t t) {
  auto ch = [t](uint8_t x, uint8_t y) {
    return static_cast<uint8_t>(x + ((static_cast<int>(y) - static_cast<int>(x)) * t) / 127);
  };
  return {ch(a.r, b.r), ch(a.g, b.g), ch(a.b, b.b)};
}

// Idle → selected → activity-flash ramp used for every "channel" pad:
// dim base when idle, full base when selected, flashing towards white on note activity.
inline Rgb channelPad(Rgb base, bool selected, uint8_t activity) {
  Rgb c = selected ? base : scaled(base, 40);
  return mix(c, WHITE, static_cast<uint8_t>(activity / 2));
}

// Instrument-group colors: GM family for SAM melodic voices, fixed colors for drums & external.
inline Rgb instrumentColor(bool drums, bool external, uint8_t program) {
  if (drums) return {0x7F, 0x30, 0x00};    // Drums: amber-orange
  if (external) return {0x00, 0x60, 0x58}; // External gear: teal
  static constexpr Rgb FAMILY[16] = {
    {0x00, 0x30, 0x7F}, // Piano        blue
    {0x30, 0x50, 0x7F}, // Chrom Perc   ice
    {0x7F, 0x20, 0x10}, // Organ        brick
    {0x6A, 0x50, 0x00}, // Guitar       gold
    {0x7F, 0x00, 0x20}, // Bass         red
    {0x60, 0x18, 0x60}, // Strings      plum
    {0x50, 0x00, 0x7F}, // Ensemble     violet
    {0x7F, 0x60, 0x00}, // Brass        yellow
    {0x60, 0x7F, 0x00}, // Reed         lime
    {0x00, 0x7F, 0x30}, // Pipe         green
    {0x00, 0x7F, 0x7F}, // Synth Lead   cyan
    {0x20, 0x40, 0x7F}, // Synth Pad    sky
    {0x7F, 0x00, 0x7F}, // Synth FX     magenta
    {0x40, 0x60, 0x20}, // Ethnic       olive
    {0x7F, 0x40, 0x20}, // Percussive   peach
    {0x40, 0x40, 0x50}, // SFX          slate
  };
  return FAMILY[(program >> 3) & 0x0F];
}

// Drum lanes are shaded by kind so lanes and steps stay recognisable. Index = drum pad index
// (mc::gm::DRUM_PAD_NOTES order: top row 0..7 aux percussion, bottom row 8..15 core kit).
enum class DrumKind : uint8_t { Kick, Snare, Tom, HiHat, Cymbal, Perc };

constexpr DrumKind DRUM_PAD_KIND[16] = {
  DrumKind::Tom,    DrumKind::Tom,   DrumKind::Cymbal, DrumKind::Perc,  // Hi-Mid Tom, High Tom, Ride, Tambourine
  DrumKind::Perc,   DrumKind::Perc,  DrumKind::Perc,   DrumKind::Perc,  // Cowbell, Hi Bongo, Low Conga, Claves
  DrumKind::Kick,   DrumKind::Snare, DrumKind::Snare,  DrumKind::Snare, // Kick, Snare, Clap, Rimshot
  DrumKind::HiHat,  DrumKind::HiHat, DrumKind::Tom,    DrumKind::Cymbal // Closed HH, Open HH, Low Tom, Crash
};

inline Rgb drumLaneColor(uint8_t drumPadIdx) {
  switch (DRUM_PAD_KIND[drumPadIdx & 0x0F]) {
    case DrumKind::Kick:   return {0x7F, 0x08, 0x00}; // red
    case DrumKind::Snare:  return {0x7F, 0x50, 0x00}; // yellow-orange
    case DrumKind::Tom:    return {0x7F, 0x20, 0x30}; // rose
    case DrumKind::HiHat:  return {0x00, 0x60, 0x7F}; // cyan
    case DrumKind::Cymbal: return {0x40, 0x30, 0x7F}; // lavender
    case DrumKind::Perc:   return {0x30, 0x7F, 0x00}; // lime
  }
  return {0x7F, 0x30, 0x00};
}

// "Exists but empty": a lane/step slot with nothing in it, dim but visible.
inline Rgb dimmed(Rgb c) { return scaled(c, 14); }

} // namespace ux
