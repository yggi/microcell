// The cells engine and its instruments (cells/instrument.h, cells/engine.h) on the seed instruments the bench carries:
// how keys reach an instrument's voices, what a silent one costs, and the engine's notes, knobs, limits and exchange.
#include <unity.h>

#include <atomic>
#include <cmath>
#include <cstring>
#include <memory>
#include <thread>
#include <vector>

#define MC_CELLS_FAST 1  // as a board builds it: choke and bend act only there
#include <microcell/cells/engine.h>
#include <microcell/engine/stage.h>

#include "../../devices/protocell/src/instruments.h"
#include "../../tools/cells_bench/src/instruments.h"

using mc::MidiMsg;
using mc::cells::Engine;
using mc::cells::Instrument;
namespace render = mc::cells::render;

void setUp() {}
void tearDown() {}

static constexpr size_t BLOCK = 64;

static std::unique_ptr<Instrument> make(const char* id) {
  for (const auto& i : cells_bench::ALL)
    if (std::strcmp(i.id, id) == 0) {
      auto in = std::make_unique<Instrument>();
      if (!in->begin(i.bytecode, i.size, 48000)) TEST_FAIL_MESSAGE(in->why().c_str());
      return in;
    }
  namespace own = protocell::instruments;
  for (int k = 0; k < own::COUNT; ++k)
    if (std::strcmp(own::NAMES[k], id) == 0) {
      auto in = std::make_unique<Instrument>();
      if (!in->begin(own::BYTECODE[k].data, own::BYTECODE[k].size, 48000)) TEST_FAIL_MESSAGE(in->why().c_str());
      return in;
    }
  TEST_FAIL_MESSAGE("no such instrument");
  return nullptr;
}

static float rms(Instrument& in, double seconds) {
  float b[BLOCK], sum = 0;
  const int blocks = static_cast<int>(seconds * 48000 / BLOCK);
  for (int k = 0; k < blocks; ++k) {
    in.render(b, BLOCK);
    for (float x : b) sum += x * x;
  }
  return std::sqrt(sum / static_cast<float>(blocks * static_cast<int>(BLOCK)));
}

// The engine alone, an instrument in it, rendered block by block
struct Rig {
  Engine engine;
  std::unique_ptr<Instrument> in;
  float l[BLOCK] = {}, r[BLOCK] = {};
  explicit Rig(const char* id) : in(make(id)) {
    engine.begin(48000);
    engine.offer(in.get());
    run(1);
  }
  float run(int blocks) {
    float peak = 0;
    for (int k = 0; k < blocks; ++k) {
      engine.render(l, r, BLOCK);
      for (float x : l) peak = std::fmax(peak, std::fabs(x));
    }
    return peak;
  }
};

void test_every_seed_instrument_but_the_large_kit_is_played() {
  for (const auto& i : cells_bench::ALL) {
    Instrument in;
    const bool ok = in.begin(i.bytecode, i.size, 48000);
    if (std::strcmp(i.id, "gm_kit") == 0) {
      TEST_ASSERT_FALSE(ok);
      TEST_ASSERT_EQUAL_STRING("47 voices, and at most 16 are played", in.why().c_str());
      continue;
    }
    TEST_ASSERT_TRUE_MESSAGE(ok, i.id);
    Instrument only;
    TEST_ASSERT_TRUE_MESSAGE(only.check(i.bytecode, i.size), i.id);  // reading alone says the same
    Instrument::Key key;
    TEST_ASSERT_TRUE_MESSAGE(in.press(in.kit() ? in.kitNote(0) : 60, 1, &key), i.id);
    TEST_ASSERT_TRUE_MESSAGE(rms(in, 0.2) > 0.001f, i.id);
  }
}

void test_bytes_that_are_no_bytecode_are_refused() {
  const uint8_t junk[] = {1, 2, 3, 4, 5, 6, 7, 8};
  Instrument in;
  TEST_ASSERT_FALSE(in.begin(junk, sizeof(junk), 48000));
  TEST_ASSERT_TRUE(in.why().size() > 0);
  TEST_ASSERT_FALSE(in.check(junk, sizeof(junk)));
  TEST_ASSERT_TRUE(in.why().size() > 0);
  TEST_ASSERT_EQUAL_INT(0, in.voices());
}

void test_a_kit_answers_on_its_drum_notes() {
  auto kit = make("drumkit");
  TEST_ASSERT_TRUE(kit->kit());
  // bd, sd, hh and cp write theirs; sn and tick take the next free from 36: 37 and 40
  const int notes[] = {36, 38, 42, 39, 37, 40};
  TEST_ASSERT_EQUAL_INT(6, kit->voices());
  for (int k = 0; k < 6; ++k) TEST_ASSERT_EQUAL_INT(notes[k], kit->kitNote(k));
  Instrument::Key key;
  TEST_ASSERT_FALSE(kit->press(60, 1, &key));
  TEST_ASSERT_TRUE(kit->press(42, 1, &key));
  TEST_ASSERT_EQUAL_INT(1, kit->awake());
}

void test_a_mix_presses_each_of_its_voices() {
  auto keys = make("ensemble_keys");
  TEST_ASSERT_FALSE(keys->kit());
  TEST_ASSERT_EQUAL_INT(2, keys->voices());
  Instrument::Key key;
  TEST_ASSERT_TRUE(keys->press(60, 1, &key));
  TEST_ASSERT_EQUAL_INT(2, keys->sounding());
}

// The pitch of what sounds, by its zero crossings
static float pitchOf(Instrument& in) {
  float b[BLOCK], last = 0;
  int ups = 0;
  for (int k = 0; k < 750; ++k) {
    in.render(b, BLOCK);
    for (float x : b) ups += last < 0 && x >= 0, last = x;
  }
  return static_cast<float>(ups);
}
void test_a_key_sounds_at_its_midi_note() {
  auto bass = make("sine_bass");  // (written at C2: a key's pitch is its own all the same)
  Instrument::Key key;
  bass->press(69, 1, &key);
  TEST_ASSERT_FLOAT_WITHIN(2, 440, pitchOf(*bass));
  bass->bend(2);
  TEST_ASSERT_FLOAT_WITHIN(3, 493.9f, pitchOf(*bass));
}

void test_a_silent_voice_stops_and_starts_again() {
  auto in = make("synthlead");  // (its echo and its room ring on)
  Instrument::Key key;
  in->press(60, 1, &key);
  const float first = rms(*in, 0.5);
  in->release(key);
  rms(*in, 0.6);
  TEST_ASSERT_EQUAL_INT(1, in->awake());
  rms(*in, 10);
  TEST_ASSERT_EQUAL_INT(0, in->awake());
  TEST_ASSERT_EQUAL_FLOAT(0, rms(*in, 0.1));
  in->press(60, 1, &key);
  TEST_ASSERT_FLOAT_WITHIN(first * 0.05f, first, rms(*in, 0.5));
}

// How far it steps from one sample to the next over 0.2 s: what a low-pass takes away
static float edges(Instrument& in) {
  float b[BLOCK], last = 0, sum = 0;
  for (int k = 0; k < 150; ++k) {
    in.render(b, BLOCK);
    for (float x : b) sum += (x - last) * (x - last), last = x;
  }
  return sum;
}
void test_a_knob_moves_the_sound() {
  auto in = make("synthbass");
  TEST_ASSERT_EQUAL_INT(2, in->knobs());
  TEST_ASSERT_EQUAL_STRING("cutoff", in->knobName(0));
  TEST_ASSERT_FLOAT_WITHIN(1e-6f, 0.15f, in->knobWritten(0));
  Instrument::Key key;
  in->press(48, 1, &key);
  rms(*in, 0.5);
  const float closed = edges(*in);
  in->turn(0, 1);
  rms(*in, 0.05);
  const float open = edges(*in);
  TEST_ASSERT_TRUE(open > closed * 2);
}

void test_the_engine_plays_velocity_pedal_and_all_off() {
  Rig soft("sine_bass"), loud("sine_bass");
  soft.engine.midi(MidiMsg::noteOn(1, 60, 60));
  loud.engine.midi(MidiMsg::noteOn(1, 60, 120));
  const float s = soft.run(100), l = loud.run(100);
  TEST_ASSERT_FLOAT_WITHIN(0.1f, 4, l / s);  // (a level is its velocity squared)
  loud.engine.midi(MidiMsg::cc(1, 64, 127));
  loud.engine.midi(MidiMsg::noteOff(1, 60));
  loud.run(200);
  TEST_ASSERT_EQUAL_INT(1, loud.engine.held());
  loud.engine.midi(MidiMsg::cc(1, 64, 0));
  loud.run(1);
  TEST_ASSERT_EQUAL_INT(0, loud.engine.held());
  soft.engine.midi(MidiMsg::cc(1, 120, 0));
  soft.run(20);
  TEST_ASSERT_EQUAL_INT(0, soft.engine.held());
  TEST_ASSERT_TRUE(soft.run(20) < 1e-4f);
}

// The key pressed and no other, 6 dB at most and back, without a step in the sound
void test_pressure_swells_a_held_key() {
  Rig a("sine_bass"), b("sine_bass");
  for (Rig* r : {&a, &b}) r->engine.midi(MidiMsg::noteOn(1, 60, 60)), r->run(300);
  b.engine.midi(MidiMsg{0, 0xA0, 62, 127});  // (a key that isn't held)
  TEST_ASSERT_EQUAL_FLOAT(a.run(20), b.run(20));
  const auto step = [](Rig& r) {
    float last = r.l[BLOCK - 1], most = 0;
    for (int k = 0; k < 40; ++k) {
      r.run(1);
      for (float x : r.l) most = std::fmax(most, std::fabs(x - last)), last = x;
    }
    return most;
  };
  const float before = step(a);
  step(b);
  b.engine.midi(MidiMsg{0, 0xA0, 60, 127});
  TEST_ASSERT_TRUE(step(b) < 2.1f * before);
  TEST_ASSERT_FLOAT_WITHIN(0.03f, 2, b.run(40) / a.run(40));
  b.engine.midi(MidiMsg{0, 0xD0, 0, 0});
  b.run(100), a.run(100);
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 1, b.run(40) / a.run(40));
}

// A resonator by keys: struck as hard as the velocity, ringing on when let go, damped by a hand that leans on it, and
// rung by one near it that doesn't touch; silent and at rest once all is over
void test_a_resonator_is_struck_damped_and_bowed() {
  for (const char* id : {"kalimba", "bowls", "pipes"}) {
    Rig soft(id), hard(id);
    soft.engine.midi(MidiMsg::noteOn(1, 64, 50)), hard.engine.midi(MidiMsg::noteOn(1, 64, 127));
    const float a = soft.run(75), b = hard.run(75);
    TEST_ASSERT_TRUE_MESSAGE(b > 4 * a && a > 0.003f && b > 0.1f && b < 0.5f, id);
    hard.engine.midi(MidiMsg::noteOff(1, 64));
    hard.run(225);
    const float rings = hard.run(15);
    TEST_ASSERT_TRUE_MESSAGE(rings > 0.02f * b, id);

    Rig held(id);
    held.engine.midi(MidiMsg::noteOn(1, 64, 127));
    held.engine.midi(MidiMsg{0, 0xA0, 64, 127});  // (the finger is on it as it strikes: a tap isn't damped)
    TEST_ASSERT_FLOAT_WITHIN_MESSAGE(0.02f, b, held.run(75), id);
    held.run(225);
    TEST_ASSERT_TRUE_MESSAGE(held.run(15) < 0.1f * rings, id);

    Rig bow(id);
    bow.engine.midi(MidiMsg{0, 0xA0, 64, 30});
    TEST_ASSERT_TRUE_MESSAGE(bow.run(75) < 1e-6f, id);  // (too far off)
    bow.engine.midi(MidiMsg{0, 0xA0, 64, 127});
    bow.run(375);
    const float bowed = bow.run(375);
    TEST_ASSERT_TRUE_MESSAGE(bowed > 0.02f && bowed < 0.5f, id);
    TEST_ASSERT_EQUAL_INT(0, bow.engine.held());
    bow.engine.midi(MidiMsg{0, 0xA0, 64, 0});
    bow.engine.midi(MidiMsg::cc(1, 120, 0));
    bow.run(750);
    TEST_ASSERT_TRUE_MESSAGE(bow.run(15) < 0.01f * bowed, id);
    bow.run(3000);
    TEST_ASSERT_EQUAL_INT_MESSAGE(0, bow.engine.awake(), id);
  }
}

// nautilus: two resonators that ring each other, every one of its knobs heard as it rings, a gesture lifting one from
// where it is set, breath, a firm release, and its room dying away in the end
void test_nautilus_is_coupled_and_turned_as_it_rings() {
  const char* const KNOBS[] = {"bend", "ring", "strike", "glow", "shell", "echo", "space"};
  auto in = make("nautilus");
  TEST_ASSERT_EQUAL_INT(7, in->knobs());
  std::vector<float> plain, other;
  const auto played = [](int knob, float to, bool lift) {
    Rig rig("nautilus");
    std::vector<float> out;
    if (knob == 2) rig.engine.turn(knob, to), rig.run(100);  // (a mallet is heard at the strike)
    rig.engine.midi(MidiMsg::noteOn(1, 57, 100));
    for (int k = 0; k < 750; ++k) {
      if (k == 150 && knob >= 0 && lift) rig.engine.lift(knob, to);
      else if (k == 150 && knob >= 0) rig.engine.turn(knob, to);
      rig.run(1);
      for (float x : rig.l) out.push_back(x);
    }
    return out;
  };
  const auto apart = [](const std::vector<float>& a, const std::vector<float>& b) {
    float d = 0, s = 0;
    for (size_t i = a.size() / 2; i < a.size(); ++i) d += (a[i] - b[i]) * (a[i] - b[i]), s += a[i] * a[i];
    return std::sqrt(d / s);
  };
  plain = played(-1, 0, false);
  for (int k = 0; k < 7; ++k) {
    TEST_ASSERT_EQUAL_STRING(KNOBS[k], in->knobName(k));
    TEST_ASSERT_TRUE(in->glides(k));
    TEST_ASSERT_TRUE_MESSAGE(apart(plain, played(k, in->knobWritten(k) > 0.5f ? 0.1f : 0.95f, false)) > 0.02f, KNOBS[k]);
  }
  // half a lift of a knob is it halfway from where it is set to its end
  TEST_ASSERT_TRUE(apart(played(3, 0.5f + in->knobWritten(3) / 2, false), played(3, 0.5f, true)) < 1e-4f);

  Rig bow("nautilus");
  bow.engine.midi(MidiMsg::noteOn(1, 57, 30));
  bow.run(1500);
  const float rings = bow.run(75);
  bow.engine.midi(MidiMsg::cc(1, 2, 127)), bow.run(750);
  TEST_ASSERT_TRUE(bow.run(75) > 1.5f * rings);

  Rig open("nautilus"), firm("nautilus");
  for (Rig* r : {&open, &firm}) r->engine.midi(MidiMsg::noteOn(1, 57, 100)), r->run(300);
  open.engine.midi(MidiMsg::noteOff(1, 57)), firm.engine.midi(MidiMsg::noteOff(1, 57, 127));
  open.run(300), firm.run(300);
  TEST_ASSERT_TRUE(firm.run(75) < 0.5f * open.run(75));
  firm.run(30000);
  TEST_ASSERT_EQUAL_INT(0, firm.engine.awake());
}

// Tuned to other tones: each has a resonator that rings at its pitch, a root moves them all, what rings then goes along
// without a click, and an instrument that isn't coupled stays as it is
void test_coupled_resonators_are_tuned_to_a_scale() {
  static const Instrument::Tuning LYDIAN = {{0, 2, 4, 6, 7, 9, 11, 12, 14, 16, 18, 19, 21, 23}};
  const auto part = [](const std::vector<float>& x, double hz) {  // how much of it is at `hz`
    double c = 0, s = 0, all = 0;
    for (size_t i = 0; i < x.size(); ++i) {
      const double w = 2 * 3.14159265358979 * hz * static_cast<double>(i) / 48000;
      c += x[i] * std::cos(w), s += x[i] * std::sin(w), all += x[i] * x[i];
    }
    return 2 * (c * c + s * s) / (static_cast<double>(x.size()) * all);
  };
  const auto hz = [](int note) { return 440 * std::pow(2.0, (note - 69) / 12.0); };
  for (const int root : {0, -5, 6})
    for (const int tone : {4, 18}) {
      Rig rig("nautilus");
      rig.engine.tune(&LYDIAN, root);
      for (const int k : {1, 4, 5, 6}) rig.engine.turn(k, k == 1 ? 1.0f : 0.0f);  // (the chamber alone, dry)
      rig.run(100);
      rig.engine.midi(MidiMsg::noteOn(1, static_cast<uint8_t>(50 + root + tone), 100));
      rig.run(375);
      std::vector<float> x;
      for (int k = 0; k < 375; ++k) rig.run(1), x.insert(x.end(), rig.l, rig.l + 64);
      TEST_ASSERT_TRUE(part(x, hz(50 + root + tone)) > 0.8);
    }
  Rig rig("nautilus");
  rig.engine.midi(MidiMsg::noteOn(1, 57, 100));
  rig.run(375);
  float before = 0, after = 0, last = rig.l[63];
  const auto step = [&](float& most) {
    rig.run(1);
    for (float y : rig.l) most = std::max(most, std::fabs(y - last)), last = y;
  };
  for (int k = 0; k < 75; ++k) step(before);
  rig.engine.tune(&LYDIAN, 2);
  for (int k = 0; k < 75; ++k) step(after);
  TEST_ASSERT_TRUE(after < 2 * before);
  Rig plain("kalimba"), tuned("kalimba");
  tuned.engine.tune(&LYDIAN, 3);
  for (Rig* r : {&plain, &tuned}) r->engine.midi(MidiMsg::noteOn(1, 64, 100));
  TEST_ASSERT_EQUAL_FLOAT(plain.run(50), tuned.run(50));
}

void test_a_kit_of_resonators_answers_on_its_drum_notes() {
  auto in = make("metal");
  TEST_ASSERT_TRUE(in->kit());
  TEST_ASSERT_EQUAL_INT(7, in->voices());
  Instrument::Key key;
  for (int k = 0; k < in->voices(); ++k) {
    TEST_ASSERT_TRUE(in->press(in->kitNote(k), 1, &key));
    TEST_ASSERT_TRUE(rms(*in, 0.1) > 0.004f);
    in->release(key);
  }
  TEST_ASSERT_FALSE(in->press(60, 1, &key));
}

// A resonator in blocks of any length gives what it gives a frame at a time: struck, damped, bowed, bent and hushed, with a
// board and without, a body of modes and a spring
void test_a_resonator_in_blocks_is_the_one_in_frames() {
  static constexpr long FRAMES = 96000;
  static std::vector<float> a(FRAMES), b(FRAMES);
  for (const char* body : {"bell", "tine", "spring"})
    for (const char* board : {"none", "box"}) {
      mc::cells::BodySpec spec;
      spec.body = body, spec.board = board, spec.freq = 262, spec.ring = 2, spec.coupling = 0.06;
      for (int shift : {0, 4, 7}) spec.exciters.push_back({}), spec.exciters.back().shift = shift;
      mc::cells::render::Resonator blocks(spec, 48000), frames(spec, 48000);
      double off = 0, sum = 0;
      long n = 0;
      for (long f = 0, k = 0; f < FRAMES; f += n, ++k) {
        for (auto* r : {&blocks, &frames}) {
          if (k == 0) r->strike(0, 0, 0.5), r->strike(700, 1, 0.3, 0.5);
          if (k == 300) r->damp(0, 0.4f), r->bow(2, 0.1f);
          if (k >= 400 && k < 500) r->tune(262 * (1 + 0.0005 * static_cast<double>(k - 400))), r->ring(2 + 0.01 * static_cast<double>(k - 400));
          if (k == 600) r->damp(0, 0), r->bow(2, 0), r->strike(f + 9, 0, 0.5);
          if (k == 1000) r->hush();
        }
        n = std::min<long>(k % 3 == 2 ? 37 : 64, FRAMES - f);
        blocks.render(&a[static_cast<size_t>(f)], static_cast<size_t>(n), f);
        for (long i = f; i < f + n; ++i) b[static_cast<size_t>(i)] = static_cast<float>(frames.step(i, 0));
      }
      for (size_t i = 0; i < a.size(); ++i) off += (a[i] - b[i]) * (a[i] - b[i]), sum += b[i] * b[i];
      TEST_ASSERT_TRUE_MESSAGE(sum > 1 && off < 1e-8 * sum, body);  // (-80 dB)
    }
}

// Bent up and back while it rings, a resonator is as loud as one left alone: a mode moved keeps what rings in it
void test_a_bend_keeps_what_rings() {
  for (const char* body : {"fork", "bell"}) {
    mc::cells::BodySpec spec;
    spec.body = body, spec.board = "none", spec.freq = 147, spec.ring = 7;
    mc::cells::render::Resonator bent(spec, 48000), still(spec, 48000);
    double a = 0, b = 0;
    bent.strike(0, 0, 0.5), still.strike(0, 0, 0.5);
    for (long k = 0; k < 1500; ++k) {
      float x[64], y[64];
      if (k >= 200 && k <= 1000) bent.tune(147 * std::pow(2.0, std::sin((k - 200) * 3.14159265 / 800) / 6));
      bent.render(x, 64, k * 64), still.render(y, 64, k * 64);
      if (k > 1000)
        for (int i = 0; i < 64; ++i) a += x[i] * x[i], b += y[i] * y[i];
    }
    TEST_ASSERT_TRUE_MESSAGE(a > 0.9 * b && a < 1.1 * b, body);
  }
}

// The sound late: one key goes at a time, the oldest, a resonator's sound with it, and no more than are left may be
// pressed until it is given back
void test_late_it_sheds_the_oldest_key() {
  Rig rig("bowls");
  mc::cells::EngineGroup group;
  rig.engine.join(group);
  TEST_ASSERT_FALSE(Engine::shed(group));
  for (uint8_t n : {60, 62, 64, 67}) rig.engine.midi(MidiMsg::noteOn(1, n, 100));
  rig.run(1);
  TEST_ASSERT_TRUE(Engine::shed(group));
  TEST_ASSERT_TRUE(Engine::shed(group));
  TEST_ASSERT_EQUAL_INT(2, rig.engine.held());
  rig.engine.midi(MidiMsg::noteOn(1, 69, 100));
  rig.run(1);
  TEST_ASSERT_EQUAL_INT(2, rig.engine.held());
  TEST_ASSERT_TRUE(Engine::shed(group));
  TEST_ASSERT_FALSE(Engine::shed(group));  // (the last one plays on)
  for (int k = 0; k < 3; ++k) Engine::giveBack(group);
  for (uint8_t n = 60; n < 70; ++n) rig.engine.midi(MidiMsg::noteOn(1, n, 100));
  rig.run(1);
  TEST_ASSERT_EQUAL_INT(10, rig.engine.held());
}

// Coupled resonators all work whatever is held, so late they keep their keys, and another part gives up its own
void test_late_coupled_resonators_keep_their_keys() {
  static Rig hull("nautilus"), bass("sine_bass");
  static mc::cells::EngineGroup group;
  hull.engine.join(group);
  for (uint8_t n : {50, 52, 53, 55}) hull.engine.midi(MidiMsg::noteOn(1, n, 100));
  hull.run(1);
  TEST_ASSERT_FALSE(Engine::shed(group));
  bass.engine.join(group);
  for (uint8_t n : {40, 43, 47}) bass.engine.midi(MidiMsg::noteOn(1, n, 100));
  bass.run(1);
  TEST_ASSERT_TRUE(Engine::shed(group));
  TEST_ASSERT_EQUAL_INT(4, hull.engine.held());
  TEST_ASSERT_EQUAL_INT(2, bass.engine.held());
  hull.engine.midi(MidiMsg::noteOn(1, 57, 100)), bass.engine.midi(MidiMsg::noteOn(1, 50, 100));
  hull.run(1), bass.run(1);
  TEST_ASSERT_EQUAL_INT(5, hull.engine.held());
  TEST_ASSERT_EQUAL_INT(2, bass.engine.held());
  hull.engine.most = 5;  // (as many as are asked for is still the most)
  hull.engine.midi(MidiMsg::noteOn(1, 59, 100));
  hull.run(1);
  TEST_ASSERT_EQUAL_INT(5, hull.engine.held() + bass.engine.held());
}

void test_past_the_most_keys_the_oldest_goes() {
  Rig rig("sine_bass");
  rig.engine.most = 4;
  for (uint8_t n = 60; n < 66; ++n) rig.engine.midi(MidiMsg::noteOn(1, n, 100));
  rig.run(1);
  TEST_ASSERT_EQUAL_INT(4, rig.engine.held());
  TEST_ASSERT_EQUAL_UINT32(2, rig.engine.takeStats().stolen);
  rig.run(100);
  TEST_ASSERT_TRUE(rig.engine.sounding() <= 5);
  rig.engine.midi(MidiMsg::noteOff(1, 60));  // (long gone: nothing else is let go)
  rig.run(1);
  TEST_ASSERT_EQUAL_INT(4, rig.engine.held());
}

// Four parts on one audio task: eight keys between them, the oldest let go wherever it is
void test_parts_share_the_keys() {
  static Rig a("sine_bass"), b("synthlead"), c("synthpad"), d("drumkit");
  static mc::cells::EngineGroup group;
  Rig* const rigs[] = {&a, &b, &c, &d};
  for (Rig* r : rigs) r->engine.join(group), r->engine.most = 8;
  const auto run = [&](int blocks) {
    for (int k = 0; k < blocks; ++k)
      for (Rig* r : rigs) r->run(1);
  };
  const auto held = [&] { return a.engine.held() + b.engine.held() + c.engine.held() + d.engine.held(); };
  for (uint8_t n = 0; n < 4; ++n) a.engine.midi(MidiMsg::noteOn(1, static_cast<uint8_t>(40 + n), 100)), run(1);
  for (uint8_t n = 0; n < 4; ++n) b.engine.midi(MidiMsg::noteOn(1, static_cast<uint8_t>(60 + n), 100)), run(1);
  TEST_ASSERT_EQUAL_INT(8, held());
  for (uint8_t n = 0; n < 3; ++n) c.engine.midi(MidiMsg::noteOn(1, static_cast<uint8_t>(72 + n), 100)), run(1);
  d.engine.midi(MidiMsg::noteOn(1, 36, 100));
  run(1);
  TEST_ASSERT_EQUAL_INT(8, held());
  TEST_ASSERT_EQUAL_INT(0, a.engine.held());  // (its four were the first)
  TEST_ASSERT_EQUAL_INT(4, b.engine.held());
  run(60);
  TEST_ASSERT_TRUE(a.engine.sounding() + b.engine.sounding() + c.engine.sounding() + d.engine.sounding() <= 9);
  // one exchanged, the others play on
  d.engine.retire();
  run(20);
  Instrument* back = nullptr;
  TEST_ASSERT_TRUE(d.engine.take(&back));
  TEST_ASSERT_EQUAL_INT(7, held());
  TEST_ASSERT_TRUE(b.run(10) > 0.01f);
}

// An instrument begun on another thread while one plays gives what it gives alone (run under a thread checker too:
// g++ -fsanitize=thread)
void test_one_is_built_while_another_plays() {
  Rig rig("synthlead"), alone("synthlead");
  for (Rig* r : {&rig, &alone}) r->engine.midi(MidiMsg::noteOn(1, 60, 100));
  std::atomic<bool> done{false};
  std::thread builder([&] {
    for (const char* id : {"synthstab", "drumkit", "clarinet"}) {
      auto in = make(id);
      in->warm(36, 84, [](const void*) { return true; }, 0xFF);
      render::noises().clear();
    }
    done = true;
  });
  int blocks = 0;
  bool same = true;
  for (; !done || blocks < 200; ++blocks) {
    if (blocks % 20 == 10) rig.engine.midi(MidiMsg::noteOn(1, 64, 100)), alone.engine.midi(MidiMsg::noteOn(1, 64, 100));
    rig.run(1);
    if (blocks >= 2000) continue;
    alone.run(1);
    same = same && std::memcmp(rig.l, alone.l, sizeof(rig.l)) == 0;
  }
  builder.join();
  TEST_ASSERT_TRUE(same);
}

// A clock that says every press took 3 ms
static uint64_t slowNow = 0;
static uint64_t slowClock() { return slowNow += 1500; }

void test_a_chord_waits_its_turn_when_keys_are_dear() {
  Rig rig("sine_bass");
  rig.engine.clock = slowClock;
  for (uint8_t n = 60; n < 68; ++n) rig.engine.midi(MidiMsg::noteOn(1, n, 100));
  rig.run(1);
  const int first = rig.engine.held();
  TEST_ASSERT_TRUE(first >= 1 && first <= 2);  // (1.5 ms a press here: 2 ms of credit holds two)
  rig.run(12);
  TEST_ASSERT_EQUAL_INT(8, rig.engine.held());
  const Engine::Stats s = rig.engine.takeStats();
  TEST_ASSERT_EQUAL_UINT32(8, s.presses);
  TEST_ASSERT_EQUAL_UINT32(1500, s.pressMeanUs);
  TEST_ASSERT_TRUE(s.waitedMs >= 5 && s.waitedMs <= 12);
}

void test_a_line_that_overflows_lets_everything_go() {
  Rig rig("sine_bass");
  rig.engine.midi(MidiMsg::noteOn(1, 60, 100));
  rig.run(1);
  for (int k = 0; k <= Engine::QUEUE; ++k) rig.engine.midi(MidiMsg::noteOn(1, static_cast<uint8_t>(k % 100), 1));
  rig.run(1);
  TEST_ASSERT_EQUAL_INT(0, rig.engine.held());
  TEST_ASSERT_TRUE(rig.engine.takeStats().lost > 0);
}

void test_an_instrument_is_exchanged_after_a_fade() {
  Rig rig("sine_bass");
  rig.engine.midi(MidiMsg::noteOn(1, 60, 100));
  TEST_ASSERT_TRUE(rig.run(50) > 0.05f);
  rig.engine.retire();
  Instrument* back = nullptr;
  TEST_ASSERT_FALSE(rig.engine.take(&back));
  rig.run(20);
  TEST_ASSERT_TRUE(rig.engine.take(&back));
  TEST_ASSERT_TRUE(back == rig.in.get());
  rig.engine.midi(MidiMsg::noteOn(1, 60, 100));  // (nothing to play it)
  TEST_ASSERT_EQUAL_FLOAT(0, rig.run(5));
  auto next = make("synthstab");
  rig.engine.offer(next.get());
  TEST_ASSERT_FLOAT_WITHIN(1e-6f, 0.5f, rig.engine.knob(0));
  TEST_ASSERT_EQUAL_FLOAT(0, rig.run(5));  // (nor is it kept for the next)
  rig.engine.midi(MidiMsg::noteOn(1, 60, 100));
  TEST_ASSERT_TRUE(rig.run(50) > 0.02f);
  // with nothing playing it is given up at once
  rig.engine.retire();
  rig.run(20);
  TEST_ASSERT_TRUE(rig.engine.take(&back));
  rig.engine.retire();
  rig.run(1);
  TEST_ASSERT_TRUE(rig.engine.take(&back));
  TEST_ASSERT_NULL(back);
  // one offered and asked back before a block has run isn't lost
  rig.engine.offer(next.get());
  rig.engine.retire();
  rig.run(1);
  TEST_ASSERT_TRUE(rig.engine.take(&back));
  TEST_ASSERT_TRUE(back == next.get());
}

void test_the_engines_knobs_turn_one_at_a_time() {
  Rig rig("synthstab");
  rig.engine.turn(0, 1);
  rig.engine.turn(1, 0.5f);
  rig.engine.midi(MidiMsg::noteOn(1, 60, 100));
  TEST_ASSERT_TRUE(rig.run(200) > 0.02f);
  TEST_ASSERT_EQUAL_FLOAT(1, rig.engine.knob(0));
}

void test_the_stage_plays_it() {
  static mc::engine::Stage<2, 64> stage;
  static Engine engine;
  auto in = make("clarinet");
  stage.add(0, engine, 48000);
  engine.offer(in.get());
  stage.mix(BLOCK);
  mc::engine::Port port(stage.events(0), stage.clock());
  port.send(MidiMsg::noteOn(1, 72, 100));
  float peak = 0;
  for (int k = 0; k < 100; ++k) {
    stage.mix(BLOCK);
    for (size_t i = 0; i < BLOCK; ++i) peak = std::fmax(peak, std::fabs(stage.left()[i]));
  }
  TEST_ASSERT_TRUE(peak > 0.02f);
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_every_seed_instrument_but_the_large_kit_is_played);
  RUN_TEST(test_bytes_that_are_no_bytecode_are_refused);
  RUN_TEST(test_a_kit_answers_on_its_drum_notes);
  RUN_TEST(test_a_mix_presses_each_of_its_voices);
  RUN_TEST(test_a_key_sounds_at_its_midi_note);
  RUN_TEST(test_a_silent_voice_stops_and_starts_again);
  RUN_TEST(test_a_knob_moves_the_sound);
  RUN_TEST(test_the_engine_plays_velocity_pedal_and_all_off);
  RUN_TEST(test_pressure_swells_a_held_key);
  RUN_TEST(test_a_resonator_is_struck_damped_and_bowed);
  RUN_TEST(test_nautilus_is_coupled_and_turned_as_it_rings);
  RUN_TEST(test_coupled_resonators_are_tuned_to_a_scale);
  RUN_TEST(test_a_kit_of_resonators_answers_on_its_drum_notes);
  RUN_TEST(test_a_resonator_in_blocks_is_the_one_in_frames);
  RUN_TEST(test_a_bend_keeps_what_rings);
  RUN_TEST(test_late_it_sheds_the_oldest_key);
  RUN_TEST(test_late_coupled_resonators_keep_their_keys);
  RUN_TEST(test_past_the_most_keys_the_oldest_goes);
  RUN_TEST(test_parts_share_the_keys);
  RUN_TEST(test_one_is_built_while_another_plays);
  RUN_TEST(test_a_chord_waits_its_turn_when_keys_are_dear);
  RUN_TEST(test_a_line_that_overflows_lets_everything_go);
  RUN_TEST(test_an_instrument_is_exchanged_after_a_fade);
  RUN_TEST(test_the_engines_knobs_turn_one_at_a_time);
  RUN_TEST(test_the_stage_plays_it);
  return UNITY_END();
}
