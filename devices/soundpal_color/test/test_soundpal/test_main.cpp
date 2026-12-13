// SoundPal Color's pure parts on the computer: the tables, the play model, the routes from a pad
// to the synth, the display overlay and the battery.
#include <unity.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <string>
#include <vector>

#include <microcell/route/router.h>

#include "../../src/battery.h"
#include "../../src/controls.h"
#include "../../src/instrument.h"
#include "../../src/ui.h"

using namespace soundpal;
namespace route = mc::route;

void setUp() {}
void tearDown() {}

static const mc::ControlTable table(SOUNDPAL);

// ---------------------------------------------------------------- the tables

void test_table_is_sound_and_declares_inputs_and_routes() {
  TEST_ASSERT_EQUAL_INT(-1, table.firstProblem());
  std::string m;
  table.appendManifest(m);
  TEST_ASSERT_TRUE(m.find("\"device\":\"soundpal_color\"") != std::string::npos);
  TEST_ASSERT_TRUE(m.find("\"inputs\":") != std::string::npos);
  TEST_ASSERT_TRUE(m.find("\"routes\":") != std::string::npos);
  TEST_ASSERT_TRUE(m.find("\"pad.5\"") != std::string::npos);
  TEST_ASSERT_EQUAL_UINT32(m.size(), table.manifestLength());
}

// The chip's controls answer to the same numbers as on ChipCell, with the core's ranges.
void test_chip_controls_match_the_core() {
  for (uint8_t i = 0; i < MP_COUNT; ++i) {
    const int c = table.indexOfNrpn(MELODY_PARAMS + i);
    TEST_ASSERT_TRUE(c >= 0);
    TEST_ASSERT_EQUAL_FLOAT(MELODY_RANGES[i].def, table.at(c).def);
  }
  for (uint8_t i = 0; i < RP_COUNT; ++i) TEST_ASSERT_TRUE(table.indexOfNrpn(RHYTHM_PARAMS + i) >= 0);
  TEST_ASSERT_TRUE(table.indexOf("chip_melody.tone") >= 0);
  TEST_ASSERT_EQUAL_UINT16(N_OUTPUT, table.at(table.indexOf("out.mode")).nrpn);
}

void test_default_routes_are_valid() {
  route::RouteTable rt(INPUTS, INPUT_DECL_COUNT, ROUTES, ROUTE_COUNT);
  TEST_ASSERT_EQUAL_UINT8(ROUTE_COUNT, rt.size());
  for (uint8_t i = 0; i < ROUTE_COUNT; ++i) TEST_ASSERT_TRUE(rt.valid(ROUTES[i]));
}

// ---------------------------------------------------------------- the play model

struct Rig {
  Settings set;
  route::Bus bus{INPUTS, INPUT_DECL_COUNT};
  Play play{bus, set};
  std::vector<Action> drain() {
    std::vector<Action> v;
    Action a;
    while (play.next(a)) v.push_back(a);
    return v;
  }
};

void test_pads_play_the_pentatonic_scale() {
  Rig r;
  const uint8_t major[PADS] = {60, 62, 64, 67, 69};
  for (uint8_t i = 0; i < PADS; ++i) TEST_ASSERT_EQUAL_UINT8(major[i], r.play.noteOf(i));
  r.set.scale = 1;  // minor pentatonic
  r.set.root = 9;   // A
  r.set.octave = -1;
  const uint8_t aMinor[PADS] = {57, 60, 62, 64, 67};
  for (uint8_t i = 0; i < PADS; ++i) TEST_ASSERT_EQUAL_UINT8(aMinor[i], r.play.noteOf(i));
  r.set.pads = PADS_RHYTHM;
  TEST_ASSERT_EQUAL_UINT8(36, r.play.noteOf(0));
  TEST_ASSERT_EQUAL_UINT8(46, r.play.noteOf(4));
}

void test_a_touch_gates_with_velocity_then_pressure() {
  Rig r;
  r.play.pad(2, mc::sig::TOUCH_ON, 0.0f, 0.3f);
  const route::Signal& s = r.bus.at(IN_PAD1 + 2);
  TEST_ASSERT_TRUE(s.gate);
  TEST_ASSERT_EQUAL_UINT8(64, s.note);
  TEST_ASSERT_TRUE(s.velocity > 0.0f);  // a feather touch still sounds
  r.play.pad(2, 0, 0.0f, 0.7f);
  TEST_ASSERT_EQUAL_FLOAT(0.7f, s.value);
  r.play.pad(2, mc::sig::TOUCH_OFF, 0.0f, 0.0f);
  TEST_ASSERT_FALSE(s.gate);
}

void test_latch_holds_until_touched_again_or_switched_off() {
  Rig r;
  r.play.setLatch(true);
  r.play.pad(0, mc::sig::TOUCH_ON, 0.5f, 0.5f);
  r.play.pad(0, mc::sig::TOUCH_OFF, 0, 0);
  TEST_ASSERT_TRUE(r.bus.at(0).gate);
  r.play.pad(0, mc::sig::TOUCH_ON, 0.5f, 0.5f);  // touched again: lets go
  TEST_ASSERT_FALSE(r.bus.at(0).gate);
  r.play.pad(0, mc::sig::TOUCH_OFF, 0, 0);
  r.play.pad(1, mc::sig::TOUCH_ON, 0.5f, 0.5f);
  r.play.pad(1, mc::sig::TOUCH_OFF, 0, 0);
  TEST_ASSERT_TRUE(r.bus.at(1).gate);
  r.play.setLatch(false);
  TEST_ASSERT_FALSE(r.bus.at(1).gate);
}

void test_encoder_turn_asks_for_a_patch_and_a_tap_toggles_the_pads() {
  Rig r;
  r.play.encoder(2, 0, false);
  r.play.encoder(0, mc::sig::G_PRESS, true);
  r.play.encoder(0, mc::sig::G_RELEASE | mc::sig::G_TAP, false);
  auto a = r.drain();
  TEST_ASSERT_EQUAL_size_t(2, a.size());
  TEST_ASSERT_EQUAL_UINT8(A_PATCH, a[0].type);
  TEST_ASSERT_EQUAL_INT16(2, a[0].value);
  TEST_ASSERT_EQUAL_UINT8(A_PADS, a[1].type);
  TEST_ASSERT_EQUAL_INT16(PADS_RHYTHM, a[1].value);
  TEST_ASSERT_EQUAL_INT16(2, r.bus.at(IN_ENC_TURN).steps);  // and out as a relative CC
}

void test_held_encoder_turns_root_and_stick_steps_octave_and_transpose() {
  Rig r;
  r.play.encoder(0, mc::sig::G_PRESS, true);
  r.play.encoder(-1, 0, true);
  TEST_ASSERT_EQUAL_UINT8(11, r.set.root);  // C down a semitone wraps to B
  r.play.joystick(0.0f, 0.9f);
  r.play.joystick(0.0f, 0.95f);             // still out: one step only
  r.play.joystick(0.0f, 0.1f);
  r.play.joystick(0.0f, 0.9f);
  TEST_ASSERT_EQUAL_INT8(2, r.set.octave);
  r.play.joystick(-0.8f, 0.0f);
  TEST_ASSERT_EQUAL_INT8(-1, r.set.transpose);
  TEST_ASSERT_EQUAL_FLOAT(0.0f, r.bus.at(IN_JOY_X).value);  // bend rests meanwhile
  r.play.encoder(0, mc::sig::G_RELEASE | mc::sig::G_TAP, false);  // used: the tap is not a toggle
  for (const Action& a : r.drain()) TEST_ASSERT_NOT_EQUAL(A_PADS, a.type);
  r.play.joystick(0.5f, 0.0f);
  TEST_ASSERT_EQUAL_FLOAT(0.5f, r.bus.at(IN_JOY_X).value);
}

void test_push_gestures_store_and_latch() {
  Rig r;
  r.play.encoder(0, mc::sig::G_PRESS, true);
  r.play.encoder(0, mc::sig::G_RELEASE | mc::sig::G_DOUBLE, false);
  r.play.encoder(0, mc::sig::G_PRESS, true);
  r.play.encoder(0, mc::sig::G_HOLD | mc::sig::G_LONG, true);
  auto a = r.drain();
  TEST_ASSERT_EQUAL_UINT8(A_STORE, a[0].type);
  TEST_ASSERT_EQUAL_UINT8(A_LATCH, a[1].type);
  TEST_ASSERT_EQUAL_UINT8(1, r.set.latch);
}

void test_joystick_click_steps_the_scale() {
  Rig r;
  for (int i = 0; i < SCALE_COUNT; ++i) r.play.joyClick(mc::sig::G_PRESS | mc::sig::G_RELEASE | mc::sig::G_TAP);
  TEST_ASSERT_EQUAL_UINT8(0, r.set.scale);  // round the five and back
}

// ---------------------------------------------------------------- a pad, through the routes, to the synth

struct CaptureSink : route::Sink {
  std::vector<mc::MidiMsg> out;
  void setControl(uint16_t, float) override {}
  void stepControl(uint16_t, int) override {}
  void modulate(uint16_t, float) override {}
  void midi(const mc::MidiMsg& m) override { out.push_back(m); }
};

void test_a_pad_routes_to_a_note_and_pressure_and_the_stick_to_bend_and_cc1() {
  Rig r;
  route::RouteTable rt(INPUTS, INPUT_DECL_COUNT, ROUTES, ROUTE_COUNT);
  route::Router router(rt);
  CaptureSink sink;
  router.process(r.bus, sink);
  sink.out.clear();
  r.play.pad(0, mc::sig::TOUCH_ON, 1.0f, 0.2f);
  r.play.joystick(-1.0f, 1.0f);
  router.process(r.bus, sink);
  bool note = false, press = false, bend = false, cc1 = false;
  for (const auto& m : sink.out) {
    if (m.isNoteOn() && m.data1 == 60 && m.data2 == 127 && m.channel() == 1) note = true;
    if ((m.status & 0xF0) == 0xA0 && m.data1 == 60) press = true;
    if (m.isPitchBend() && m.data1 == 0 && m.data2 == 0) bend = true;
    if (m.isCc() && m.data1 == 1 && m.data2 == 127) cc1 = true;
  }
  TEST_ASSERT_TRUE(note);
  TEST_ASSERT_TRUE(press);
  TEST_ASSERT_TRUE(bend);
  TEST_ASSERT_TRUE(cc1);
}

static int peakOf(mc::chip::Chip& c, int n) {
  std::vector<int16_t> buf(n);
  c.render(buf.data(), n);
  int peak = 0;
  for (int16_t v : buf) peak = std::max(peak, std::abs(static_cast<int>(v)));
  return peak;
}

void test_local_play_sounds_and_pressure_moves_tone() {
  mc::chip::Chip chip;
  applyMelodyPreset(chip, 0);
  applyRhythmPreset(chip, 0);
  Instrument inst(chip);
  inst.melodyChannel = 3;  // local play ignores the channels
  inst.handleLocal(mc::MidiMsg::noteOn(1, 60, 100), false);
  TEST_ASSERT_TRUE(peakOf(chip, 4000) > 1500);
  mc::MidiMsg pp;
  pp.status = 0xA0;
  pp.data1 = 60;
  pp.data2 = 127;
  inst.handleLocal(pp, false);
  TEST_ASSERT_EQUAL_FLOAT(0.5f, chip.toneMacro());
  inst.handleLocal(mc::MidiMsg::noteOff(1, 60), false);
  TEST_ASSERT_EQUAL_FLOAT(0.0f, chip.toneMacro());  // back to the Tone control when let go
  mc::chip::Chip drums;
  applyRhythmPreset(drums, 0);
  Instrument kit(drums);
  kit.handleLocal(mc::MidiMsg::noteOn(1, 36, 120), true);
  TEST_ASSERT_TRUE(peakOf(drums, 4000) > 1500);
}

void test_midi_in_plays_by_channel() {
  mc::chip::Chip chip;
  applyMelodyPreset(chip, 0);
  Instrument inst(chip);
  TEST_ASSERT_FALSE(inst.handle(mc::MidiMsg::noteOn(5, 60, 100)));
  TEST_ASSERT_TRUE(inst.handle(mc::MidiMsg::noteOn(1, 60, 100)));
  TEST_ASSERT_TRUE(inst.handle(mc::MidiMsg::noteOn(10, 38, 100)));
  TEST_ASSERT_FALSE(inst.handle(mc::MidiMsg::cc(1, 74, 10)));  // a CC is the device's
}

// ---------------------------------------------------------------- the display and the battery

void test_overlay_draws_text_and_fades() {
  Overlay o;
  uint8_t frame[64 * 3];
  std::fill(frame, frame + sizeof(frame), 100);
  o.show("C#", 0, 255, 0, 1000);
  o.compose(frame, 8, 8, 1000);
  // 'C' top row is .XX at x 0..2, y 1 (centred: 7 columns wide, rows 1..5)
  TEST_ASSERT_EQUAL_UINT8(255, frame[(1 * 8 + 1) * 3 + 1]);
  TEST_ASSERT_EQUAL_UINT8(30, frame[(1 * 8 + 0) * 3 + 1]);  // dimmed behind
  TEST_ASSERT_TRUE(o.alpha(1800) > 0.0f && o.alpha(1800) < 1.0f);
  TEST_ASSERT_FALSE(o.active(1900));
  o.showNumber(-12, true, 0, 0, 255, 0);
  TEST_ASSERT_EQUAL_STRING("12", o.text());
  o.showNumber(3, true, 0, 0, 255, 0);
  TEST_ASSERT_EQUAL_STRING("+3", o.text());
  TEST_ASSERT_TRUE(glyphPixel('#', 0, 0) && !glyphPixel('#', 1, 0) && glyphPixel('#', 1, 1));
}

void test_battery_curve_and_low_flag() {
  Battery b;
  b.update(2100, 0);  // 4.2 V
  TEST_ASSERT_EQUAL_INT(100, b.percent());
  TEST_ASSERT_FALSE(b.isLow());
  b.update(1700, 0);
  for (int i = 0; i < 200; ++i) b.update(1700, 0.1f);  // 3.4 V, settled
  TEST_ASSERT_TRUE(b.isLow());
  for (int i = 0; i < 200; ++i) b.update(1775, 0.1f);  // 3.55 V: still low (hysteresis)
  TEST_ASSERT_TRUE(b.isLow());
  for (int i = 0; i < 200; ++i) b.update(1900, 0.1f);  // 3.8 V
  TEST_ASSERT_FALSE(b.isLow());
  TEST_ASSERT_INT_WITHIN(1, 50, b.percent());
  Battery none;
  none.update(10, 0);
  TEST_ASSERT_FALSE(none.present());
  TEST_ASSERT_FALSE(none.isLow());
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_table_is_sound_and_declares_inputs_and_routes);
  RUN_TEST(test_chip_controls_match_the_core);
  RUN_TEST(test_default_routes_are_valid);
  RUN_TEST(test_pads_play_the_pentatonic_scale);
  RUN_TEST(test_a_touch_gates_with_velocity_then_pressure);
  RUN_TEST(test_latch_holds_until_touched_again_or_switched_off);
  RUN_TEST(test_encoder_turn_asks_for_a_patch_and_a_tap_toggles_the_pads);
  RUN_TEST(test_held_encoder_turns_root_and_stick_steps_octave_and_transpose);
  RUN_TEST(test_push_gestures_store_and_latch);
  RUN_TEST(test_joystick_click_steps_the_scale);
  RUN_TEST(test_a_pad_routes_to_a_note_and_pressure_and_the_stick_to_bend_and_cc1);
  RUN_TEST(test_local_play_sounds_and_pressure_moves_tone);
  RUN_TEST(test_midi_in_plays_by_channel);
  RUN_TEST(test_overlay_draws_text_and_fades);
  RUN_TEST(test_battery_curve_and_low_flag);
  return UNITY_END();
}
