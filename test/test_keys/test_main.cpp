#include <unity.h>

#include <algorithm>
#include <cstring>
#include <functional>
#include <set>
#include <string>
#include <vector>

#include <microcell/keys/live.h>
#include <microcell/keys/strikes.h>

namespace {

struct Tape : mc::MidiOut {
  std::string s;
  void writeRaw(const uint8_t* d, size_t n, bool = true) override {
    char b[4];
    for (size_t i = 0; i < n; ++i) {
      std::snprintf(b, sizeof b, "%02X ", d[i]);
      s += b;
    }
  }
};

const mc::voice::Route ROUTES[2] = {{"A", "Port A", 0b01}, {"B", "Port B", 0b10}};

struct Rig {
  Tape a, b;
  mc::voice::Voices voices;
  mc::keys::LiveKeys keys{voices};
  Rig() {
    voices.addPort(a);
    voices.addPort(b);
    voices.setRoutes(ROUTES, 2);
  }
  void clear() { a.s.clear(); b.s.clear(); }
};

}  // namespace

void setUp() {}
void tearDown() {}

// A key released after the target changed is released where it was pressed.
void test_release_goes_where_the_press_went() {
  Rig r;
  r.keys.play(0, 1, 60, 100);
  r.clear();
  r.keys.release(60, 0);
  TEST_ASSERT_EQUAL_STRING("80 3C 00 ", r.a.s.c_str());
  TEST_ASSERT_EQUAL_STRING("", r.b.s.c_str());
  r.clear();
  r.keys.release(60, 0);  // a second release sends nothing
  TEST_ASSERT_EQUAL_STRING("", r.a.s.c_str());
}

// Playing a key still sounding releases the earlier press first; sound() leaves it.
void test_play_retriggers_sound_does_not() {
  Rig r;
  r.keys.play(0, 1, 60, 100);
  r.clear();
  r.keys.play(1, 2, 60, 90);
  TEST_ASSERT_EQUAL_STRING("80 3C 00 ", r.a.s.c_str());
  TEST_ASSERT_EQUAL_STRING("91 3C 5A ", r.b.s.c_str());
  r.clear();
  r.keys.sound(0, 1, 60, 80);
  TEST_ASSERT_EQUAL_STRING("90 3C 50 ", r.a.s.c_str());
  TEST_ASSERT_EQUAL_STRING("", r.b.s.c_str());
}

// The pedal lifts where it went down; down on another voice lifts the first.
void test_pedal_follows_its_voice() {
  Rig r;
  r.keys.pedal(0, 1, 127);
  r.keys.pedal(1, 2, 127);
  TEST_ASSERT_EQUAL_STRING("B0 40 7F B0 40 00 ", r.a.s.c_str());
  TEST_ASSERT_EQUAL_STRING("B1 40 7F ", r.b.s.c_str());
  r.clear();
  r.keys.pedal(0, 1, 0);  // up: on the voice it went down on
  TEST_ASSERT_EQUAL_STRING("", r.a.s.c_str());
  TEST_ASSERT_EQUAL_STRING("B1 40 00 ", r.b.s.c_str());
}

void test_release_all_lifts_everything() {
  Rig r;
  r.keys.play(0, 1, 60, 100);
  r.keys.pedal(0, 1, 127);
  r.keys.padSustain(true, 1, 3);
  TEST_ASSERT_TRUE(r.keys.padSustained());
  r.clear();
  r.keys.releaseAll();
  TEST_ASSERT_EQUAL_STRING("80 3C 00 B0 40 00 ", r.a.s.c_str());
  TEST_ASSERT_EQUAL_STRING("B2 40 00 ", r.b.s.c_str());
  TEST_ASSERT_FALSE(r.keys.padSustained());
}

// ---------------------------------------------------------------- a few keys struck together (strikes.h)

namespace {
struct Struck {
  mc::keys::Strikes s;
  uint32_t t = 1000;
  std::vector<mc::MidiMsg> out;
  Struck() { s.set = {0.45f, 28, 0.8f, 0.7f, 0}; }  // every strike alike
  auto to() {
    return [this](const mc::MidiMsg& m) { out.push_back(m); };
  }
  void press(int k, uint8_t v = 100) { s.press(k, v, t, to()); }
  void lift(int k) { s.lift(k, t, to()); }
  void wait(int ms, float press = 0) {
    for (int i = 0; i < ms; ++i) s.run(++t, press, to());
  }
  std::string notes() {  // the notes since, `n!v` struck, `n-v` ended; breath left out
    std::string r;
    for (const mc::MidiMsg& m : out)
      if (m.isNoteOn() || m.isNoteOff()) r += std::to_string(m.data1) + (m.isNoteOn() ? "!" : "-") + std::to_string(m.data2) + " ";
    out.clear();
    return r;
  }
};
}  // namespace

void test_the_order_of_the_keys_is_the_chord() {
  const auto chord = [](std::vector<int> keys) {
    mc::keys::Stack s;
    std::string r;
    for (int k : keys) r += std::to_string(s.press(k)) + " ";
    return r;
  };
  TEST_ASSERT_EQUAL_STRING("50 53 57 ", chord({0, 2, 4}).c_str());  // D F A
  TEST_ASSERT_EQUAL_STRING("53 57 62 ", chord({2, 4, 0}).c_str());  // F A D
  TEST_ASSERT_EQUAL_STRING("57 65 62 ", chord({4, 2, 0}).c_str());  // A F D: past the top it comes in underneath
  // every order of any keys: how many, and how many sets of tones they give
  std::set<std::set<int>> sets;
  int orders = 0, lowest = 127, highest = 0;
  const std::function<void(mc::keys::Stack)> all = [&](mc::keys::Stack s) {
    std::set<int> tones;
    for (int i = 0; i < s.count(); ++i) tones.insert(s.tone(i)), lowest = std::min<int>(lowest, s.tone(i)), highest = std::max<int>(highest, s.tone(i));
    TEST_ASSERT_EQUAL_INT(s.count(), static_cast<int>(tones.size()));
    if (s.count()) ++orders, sets.insert(tones);
    for (int k = 0; k < mc::keys::Stack::KEYS; ++k) {
      bool held = false;
      for (int i = 0; i < s.count(); ++i) held = held || s.key(i) == k;
      if (held) continue;
      mc::keys::Stack further = s;
      further.press(k), all(further);
    }
  };
  all({});
  TEST_ASSERT_EQUAL_INT(13699, orders);
  TEST_ASSERT_EQUAL_INT(1738, static_cast<int>(sets.size()));
  TEST_ASSERT_TRUE(lowest == 50 && highest == 72);
}

// Every scale to choose from: no order of any keys leaves its tones, which have a resonator each, or strikes one twice
void test_every_scale_stays_on_its_tones() {
  const std::vector<int> dorian = {0, 2, 3, 5, 7, 9, 10, 12, 14, 15, 17, 19, 21, 22};
  for (int i = 0; i < mc::keys::Mode::TONES; ++i) TEST_ASSERT_EQUAL_INT(dorian[static_cast<size_t>(i)], mc::keys::MODES[0].tone(i));
  TEST_ASSERT_TRUE(mc::keys::MODES[0].scale() == mc::keys::Stack::Scale{});
  for (const mc::keys::Mode& m : mc::keys::MODES)
    for (const int root : {-5, 6}) {
      std::set<int> tones;
      for (int i = 0; i < mc::keys::Mode::TONES; ++i) tones.insert(50 + root + m.tone(i));
      TEST_ASSERT_EQUAL_INT(mc::keys::Mode::TONES, static_cast<int>(tones.size()));
      TEST_ASSERT_TRUE(tones.count(57 + root) == 1);  // the fifth, which the hull rings with
      int keys[] = {0, 1, 2, 3, 4, 5, 6};
      do {
        mc::keys::Stack s;
        s.scale = m.scale(root);
        std::set<int> held;
        for (const int k : keys) {
          const int t = s.press(k);
          TEST_ASSERT_TRUE_MESSAGE(tones.count(t) == 1, m.name);
          TEST_ASSERT_TRUE_MESSAGE(held.insert(t).second, m.name);
        }
      } while (std::next_permutation(keys, keys + 7));
    }
}

void test_a_strike_rings_those_held_again() {
  Struck k;
  k.press(0), k.wait(300), k.press(2), k.wait(300);
  k.notes();
  k.press(4, 100);
  TEST_ASSERT_EQUAL_STRING("57!100 ", k.notes().c_str());
  k.wait(27);
  TEST_ASSERT_EQUAL_STRING("", k.notes().c_str());
  k.wait(1);
  TEST_ASSERT_EQUAL_STRING("53-0 53!45 ", k.notes().c_str());
  k.wait(28);
  TEST_ASSERT_EQUAL_STRING("50-0 50!38 ", k.notes().c_str());
  k.wait(1000);
  // one lifted out of it is damped, the last ones together ring on
  k.lift(2), k.wait(59);
  TEST_ASSERT_EQUAL_STRING("", k.notes().c_str());
  k.wait(1);
  TEST_ASSERT_EQUAL_STRING("53-108 ", k.notes().c_str());
  // (once the breath on them has run out)
  k.lift(0), k.wait(20), k.lift(4), k.wait(2499);
  TEST_ASSERT_EQUAL_STRING("", k.notes().c_str());
  k.wait(21);
  TEST_ASSERT_EQUAL_STRING("50-0 57-0 ", k.notes().c_str());
  TEST_ASSERT_TRUE(k.s.idle());
  // a tap over a held one rings, and without ghosts nothing is struck again
  k.s.set.ghost = 0;
  k.press(0), k.wait(400), k.press(4), k.wait(100), k.lift(4), k.wait(100);
  TEST_ASSERT_EQUAL_STRING("50!100 57!100 57-0 ", k.notes().c_str());
  // a new chord while the last one's breath runs out: that is let go at once
  k.lift(0), k.wait(100), k.press(2);
  TEST_ASSERT_EQUAL_STRING("50-0 53!100 ", k.notes().c_str());
}

void test_a_hold_is_breathed_on_and_a_hand_bows_what_it_would_strike() {
  Struck k;
  k.press(0), k.wait(3000);
  int breath = 0, last = 0;
  for (const mc::MidiMsg& m : k.out)
    if (m.isCc() && m.data1 == 2) {
      TEST_ASSERT_TRUE(m.data2 > last);
      ++breath, last = m.data2;
    }
  TEST_ASSERT_TRUE(breath > 20 && last == 71);
  k.wait(40, 1);
  TEST_ASSERT_EQUAL_UINT8(102, k.out.back().data2);  // pressed harder
  k.out.clear();
  k.s.near(2, 80, k.to());
  TEST_ASSERT_TRUE(k.out[0].type() == 0xA0 && k.out[0].data1 == 53 && k.out[0].data2 == 80);
  k.press(2);
  TEST_ASSERT_TRUE(k.out[1].type() == 0xA0 && k.out[1].data2 == 0 && k.out[2].isNoteOn());
  k.out.clear();
  k.s.letGo(k.to());
  TEST_ASSERT_TRUE(k.s.idle() && k.out.back().isCc() && k.out.back().data2 == 0);
  TEST_ASSERT_EQUAL_STRING("50-0 53-0 ", k.notes().c_str());
}

// Varied: the same chord again and again comes in other orders, times and forces, and held it rings by itself, softer than
// it was struck, on its own tones or their octaves; every note that starts ends, and all of it with the hands
void test_strikes_vary_and_a_held_chord_rings_by_itself() {
  Struck k;
  k.s.set.vary = 1;
  std::set<std::string> ways;
  for (int n = 0; n < 20; ++n) {
    for (int key : {0, 2, 4}) k.press(key), k.wait(key == 4 ? 500 : 150);
    for (int key : {0, 2, 4}) k.lift(key);
    k.wait(3000);
    ways.insert(k.notes());
  }
  TEST_ASSERT_TRUE(ways.size() > 15);
  for (int key : {0, 2, 4}) k.press(key), k.wait(500);
  k.out.clear();
  k.wait(60000);
  int rung = 0;
  std::set<int> tones;
  for (const mc::MidiMsg& m : k.out)
    if (m.isNoteOn()) {
      ++rung, tones.insert(m.data1);
      TEST_ASSERT_TRUE(m.data2 >= 25 && m.data2 <= 60);
    }
  TEST_ASSERT_TRUE_MESSAGE(rung > 20 && rung < 90, std::to_string(rung).c_str());
  const std::set<int> may = {50, 53, 57, 62, 65, 69};
  TEST_ASSERT_TRUE(tones == may);
  for (int key : {0, 2, 4}) k.lift(key);
  k.wait(3000);
  TEST_ASSERT_TRUE(k.s.idle());
  k.out.clear();
  k.wait(5000);
  TEST_ASSERT_EQUAL_STRING("", k.notes().c_str());
}

void test_the_field_is_the_firmest_and_the_nearest() {
  mc::keys::Field f;
  f.touch(1, 0.2f);
  TEST_ASSERT_EQUAL_FLOAT(0, f.press());
  f.touch(3, 1), f.hover(2, 0.4f), f.hover(5, 0.6f);
  TEST_ASSERT_EQUAL_FLOAT(1, f.press());
  TEST_ASSERT_EQUAL_FLOAT(0.6f, f.near());
  f.touch(5, 0.3f);
  TEST_ASSERT_EQUAL_FLOAT(0.4f, f.near());
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_release_goes_where_the_press_went);
  RUN_TEST(test_play_retriggers_sound_does_not);
  RUN_TEST(test_pedal_follows_its_voice);
  RUN_TEST(test_release_all_lifts_everything);
  RUN_TEST(test_the_order_of_the_keys_is_the_chord);
  RUN_TEST(test_every_scale_stays_on_its_tones);
  RUN_TEST(test_a_strike_rings_those_held_again);
  RUN_TEST(test_a_hold_is_breathed_on_and_a_hand_bows_what_it_would_strike);
  RUN_TEST(test_strikes_vary_and_a_held_chord_rings_by_itself);
  RUN_TEST(test_the_field_is_the_firmest_and_the_nearest);
  return UNITY_END();
}
