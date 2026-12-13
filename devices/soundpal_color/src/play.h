#pragma once
// SoundPal Color's play model: what the hands mean. The pads play five notes of a pentatonic scale
// (or five drums), the joystick bends and moves Motion, the encoder picks the patch; held, the
// encoder turns the joystick into octave and transpose and its turn into the root. Everything it
// plays goes on the route bus (route/bus.h): the routes decide where it goes (MIDI out, the
// synth, the light). What it asks of the device (a patch, a store, the pads' engine) comes out as
// actions. Pure: the native tests drive it with made-up hands.
#include <cmath>
#include <cstdint>

#include <microcell/route/bus.h>
#include <microcell/sig/gesture.h>
#include <microcell/sig/quantize.h>
#include <microcell/sig/touch.h>

namespace soundpal {

namespace route = mc::route;
namespace sig = mc::sig;

static constexpr uint8_t PADS = 5;

// The inputs in the order controls.h declares them (a route names its source by index).
enum InputIndex : uint8_t {
  IN_PAD1 = 0, IN_PAD5 = 4, IN_JOY_X, IN_JOY_Y, IN_JOY_CLICK, IN_ENC_TURN, IN_ENC_PUSH, INPUT_COUNT
};

enum PadMode : uint8_t { PADS_MELODY = 0, PADS_RHYTHM };

// Five-note scales, so five pads cover an octave and nothing played together clashes.
static constexpr uint8_t SCALE_COUNT = 5;
static const uint16_t SCALE_MASKS[SCALE_COUNT] = {
  0x295,  // major pentatonic: 0 2 4 7 9
  0x4A9,  // minor pentatonic: 0 3 5 7 10
  0x4A5,  // suspended (Egyptian): 0 2 5 7 10
  0x18D,  // Hirajoshi: 0 2 3 7 8
  0x1A3,  // In: 0 1 5 7 8
};
static const char* const SCALE_LABELS[SCALE_COUNT] = {"Major pentatonic", "Minor pentatonic", "Suspended", "Hirajoshi", "In"};
static const char* const SCALE_CODES[SCALE_COUNT] = {"MA", "MI", "SU", "HI", "IN"};  // on the matrix
static const char* const NOTE_NAMES[12] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};

// Rhythm pads: kick, snare, clap, closed hat, open hat (General MIDI, as chip_rhythm folds them).
static const uint8_t DRUM_NOTES[PADS] = {36, 38, 39, 42, 46};

static constexpr int BASE_NOTE = 60;  // pad 1 at octave 0, root C

// What the hands set that the controls also hold (play.* in controls.h). Written by the play
// model and by the control host; each field is one byte, so a reader on another core sees one or
// the other value, never a torn one.
struct Settings {
  volatile uint8_t pads = PADS_MELODY;
  volatile uint8_t root = 0;        // 0..11
  volatile uint8_t scale = 0;       // 0..SCALE_COUNT-1
  volatile int8_t octave = 0;       // -3..3
  volatile int8_t transpose = 0;    // -12..12
  volatile uint8_t latch = 0;
};

enum ActionType : uint8_t {
  A_NONE = 0,
  A_PATCH,      // value: steps to move the current engine's patch (the pads' engine)
  A_PADS,       // value: the pad mode asked for; the device releases held notes, then switches
  A_ROOT,       // value: the new root (already set); for the display and saving
  A_SCALE,      // value: the new scale (already set)
  A_OCTAVE,     // value: the new octave (already set)
  A_TRANSPOSE,  // value: the new transpose (already set)
  A_LATCH,      // value: latch on (1) or off (0) (already set)
  A_STORE,      // store a snapshot (the device picks the slot)
};

struct Action {
  ActionType type = A_NONE;
  int16_t value = 0;
};

class Play {
public:
  // Thresholds for the held-encoder joystick: a push past `flick` moves one step, and the stick
  // must come back inside `rearm` before the next.
  float flick = 0.6f, rearm = 0.3f;
  float minVelocity = 0.08f;  // a feather touch still sounds (velocity 0 would be a note off)

  Play(route::Bus& b, Settings& s) : bus(b), set(s) {}

  // The note pad `i` plays now.
  uint8_t noteOf(uint8_t i) const {
    if (i >= PADS) return 0;
    if (set.pads == PADS_RHYTHM) return DRUM_NOTES[i];
    const int root = BASE_NOTE + set.root + 12 * set.octave + set.transpose;
    return sig::clampNote(sig::degreeNote(i, root, SCALE_MASKS[set.scale < SCALE_COUNT ? set.scale : 0]));
  }

  // A scan of pad `i`: its touch events (sig::TouchEvent), velocity and pressure.
  void pad(uint8_t i, uint8_t events, float velocity, float pressure) {
    if (i >= PADS) return;
    const uint8_t src = IN_PAD1 + i;
    if (events & sig::TOUCH_ON) {
      if (set.latch && latched[i]) {  // a latched pad touched again lets go
        latched[i] = false;
        bus.gateOff(src);
        touching[i] = true;
        silentTouch[i] = true;
        return;
      }
      bus.gateOn(src, velocity < minVelocity ? minVelocity : velocity, noteOf(i));
      if (set.latch) latched[i] = true;
      touching[i] = true;
      silentTouch[i] = false;
    }
    if (touching[i] && !silentTouch[i] && bus.at(src).gate) bus.set(src, pressure);
    if (events & sig::TOUCH_OFF) {
      touching[i] = false;
      silentTouch[i] = false;
      if (!latched[i]) bus.gateOff(src);
    }
  }

  // The encoder first in a scan (its push changes what the joystick means), then the joystick.
  void encoder(int steps, uint8_t gestures, bool down) {
    if (gestures & sig::G_PRESS) { used = false; bus.gateOn(IN_ENC_PUSH, 1.0f, 0); }
    held = down;
    if (steps) {
      if (held) {
        used = true;
        int r = (static_cast<int>(set.root) + steps) % 12;
        set.root = static_cast<uint8_t>(r < 0 ? r + 12 : r);
        push(A_ROOT, set.root);
      } else {
        bus.step(IN_ENC_TURN, steps);
        push(A_PATCH, static_cast<int16_t>(steps));
      }
    }
    if (gestures & sig::G_RELEASE) bus.gateOff(IN_ENC_PUSH);
    if (used) return;
    if (gestures & sig::G_TAP) push(A_PADS, set.pads == PADS_MELODY ? PADS_RHYTHM : PADS_MELODY);
    if (gestures & sig::G_DOUBLE) push(A_STORE, 0);
    if (gestures & sig::G_LONG) setLatch(!set.latch);
  }

  void joystick(float x, float y) {
    if (!held) {
      armX = armY = true;
      bus.set(IN_JOY_X, x);
      bus.set(IN_JOY_Y, y);
      return;
    }
    // Held encoder: the stick steps octave (Y) and transpose (X); bend and Motion rest.
    bus.set(IN_JOY_X, 0.0f);
    bus.set(IN_JOY_Y, 0.0f);
    if (armY && std::fabs(y) > flick) {
      armY = false;
      used = true;
      int o = set.octave + (y > 0 ? 1 : -1);
      if (o >= -3 && o <= 3) set.octave = static_cast<int8_t>(o);
      push(A_OCTAVE, set.octave);
    } else if (std::fabs(y) < rearm) {
      armY = true;
    }
    if (armX && std::fabs(x) > flick) {
      armX = false;
      used = true;
      int t = set.transpose + (x > 0 ? 1 : -1);
      if (t >= -12 && t <= 12) set.transpose = static_cast<int8_t>(t);
      push(A_TRANSPOSE, set.transpose);
    } else if (std::fabs(x) < rearm) {
      armX = true;
    }
  }

  // The joystick's click: a gate on the bus; a tap steps the scale.
  void joyClick(uint8_t gestures) {
    if (gestures & sig::G_PRESS) bus.gateOn(IN_JOY_CLICK, 1.0f, 0);
    if (gestures & sig::G_RELEASE) bus.gateOff(IN_JOY_CLICK);
    if (gestures & sig::G_TAP) {
      set.scale = static_cast<uint8_t>((set.scale + 1) % SCALE_COUNT);
      push(A_SCALE, set.scale);
    }
  }

  void setLatch(bool on) {
    set.latch = on ? 1 : 0;
    if (!on) {
      for (uint8_t i = 0; i < PADS; ++i) {
        if (latched[i] && !touching[i]) bus.gateOff(IN_PAD1 + i);
        latched[i] = false;
      }
    }
    push(A_LATCH, set.latch);
  }

  bool encoderHeld() const { return held; }

  // The device takes the actions after each scan.
  bool next(Action& a) {
    if (head == tail) return false;
    a = queue[tail];
    tail = static_cast<uint8_t>((tail + 1) % QUEUE);
    return true;
  }

private:
  static constexpr uint8_t QUEUE = 16;

  void push(ActionType t, int16_t v) {
    const uint8_t n = static_cast<uint8_t>((head + 1) % QUEUE);
    if (n == tail) return;  // full: the oldest stay, a display update is lost at worst
    queue[head].type = t;
    queue[head].value = v;
    head = n;
  }

  route::Bus& bus;
  Settings& set;
  bool latched[PADS] = {}, touching[PADS] = {}, silentTouch[PADS] = {};
  bool held = false, used = false, armX = true, armY = true;
  Action queue[QUEUE];
  uint8_t head = 0, tail = 0;
};

}  // namespace soundpal
