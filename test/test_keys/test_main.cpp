#include <unity.h>

#include <cstring>
#include <string>

#include <microcell/keys/live.h>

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

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_release_goes_where_the_press_went);
  RUN_TEST(test_play_retriggers_sound_does_not);
  RUN_TEST(test_pedal_follows_its_voice);
  RUN_TEST(test_release_all_lifts_everything);
  return UNITY_END();
}
