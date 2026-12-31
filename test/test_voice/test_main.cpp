#include <unity.h>

#include <cstring>
#include <string>

#include <microcell/voice/voices.h>

namespace {

// A port that writes what it is sent as hex.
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

// Gear that spells tone as NRPN and keeps CC 0 off channel 10, as a GS chip does.
struct GsLike : mc::voice::Gear {
  void tone(mc::MidiOut& o, uint8_t ch, mc::voice::Tone t, uint8_t v) override {
    o.nrpn(ch, 1, static_cast<uint8_t>(0x20 + static_cast<uint8_t>(t)), v);
  }
  void program(mc::MidiOut& o, uint8_t ch, uint8_t bank, uint8_t prog) override {
    if (ch == 10) o.programChange(10, prog);
    else o.bankProgram(ch, bank, prog);
  }
  bool pass(const mc::MidiMsg& m) const override { return !(m.isCc() && m.channel() == 10 && m.data1 == 0); }
};

uint32_t fakeNow = 0;
uint32_t now() { return fakeNow; }

const mc::voice::Route ROUTES[3] = {
  {"A", "Port A", 0b001},
  {"C", "Port C", 0b100},
  {"A+C", "A and C", 0b101},
};

struct Rig {
  Tape a, b, c;
  GsLike gs;
  mc::voice::Voices v;
  Rig() {
    v.addPort(a, &gs);
    v.addPort(b);
    v.addPort(c);
    v.setRoutes(ROUTES, 3);
    v.setClock(now);
  }
};

}  // namespace

void setUp() {}
void tearDown() {}

void test_routes_fan_out_in_port_order() {
  Rig r;
  r.v.noteOn(2, 1, 60, 100);
  TEST_ASSERT_EQUAL_STRING("90 3C 64 ", r.a.s.c_str());
  TEST_ASSERT_EQUAL_STRING("", r.b.s.c_str());
  TEST_ASSERT_EQUAL_STRING("90 3C 64 ", r.c.s.c_str());
  TEST_ASSERT_EQUAL_STRING("A+C", r.v.routeShortName(2));
  TEST_ASSERT_TRUE(r.v.reaches(2, 2));
  TEST_ASSERT_FALSE(r.v.reaches(1, 0));
}

void test_tone_and_program_as_each_gear_spells_them() {
  Rig r;
  r.v.tone(2, 3, mc::voice::Tone::Cutoff, 80);
  TEST_ASSERT_EQUAL_STRING("B2 63 01 B2 62 20 B2 06 50 ", r.a.s.c_str());  // NRPN on the GS-like port
  TEST_ASSERT_EQUAL_STRING("B2 4A 50 ", r.c.s.c_str());                    // GM: brightness, CC 74
  r.a.s.clear(); r.c.s.clear();
  r.v.tone(1, 3, mc::voice::Tone::Attack, 10);
  TEST_ASSERT_EQUAL_STRING("B2 49 0A ", r.c.s.c_str());                    // GM: attack, CC 73
  r.v.program(2, 10, 5, 16);
  TEST_ASSERT_EQUAL_STRING("C9 10 ", r.a.s.c_str());                       // no bank on the drum part
  TEST_ASSERT_EQUAL_STRING("B2 49 0A B9 00 05 C9 10 ", r.c.s.c_str());
}

void test_gear_rules_on_raw_messages() {
  Rig r;
  r.v.cc(2, 10, 0, 1);
  TEST_ASSERT_EQUAL_STRING("", r.a.s.c_str());
  TEST_ASSERT_EQUAL_STRING("B9 00 01 ", r.c.s.c_str());
  r.v.play(2, mc::MidiMsg::cc(10, 7, 90));
  TEST_ASSERT_EQUAL_STRING("B9 07 5A ", r.a.s.c_str());
}

void test_play_maps_note_on_zero_and_program() {
  Rig r;
  r.v.play(0, mc::MidiMsg::noteOn(1, 60, 0));
  TEST_ASSERT_EQUAL_STRING("80 3C 00 ", r.a.s.c_str());
  r.a.s.clear();
  r.v.play(0, mc::MidiMsg::programChange(2, 7));
  TEST_ASSERT_EQUAL_STRING("B1 00 00 C1 07 ", r.a.s.c_str());
}

void test_glide_and_panic() {
  Rig r;
  r.v.glide(1, 1, true, 20);
  r.v.glide(1, 1, false, 20);
  TEST_ASSERT_EQUAL_STRING("B0 05 14 B0 41 7F B0 41 00 ", r.c.s.c_str());
  r.v.panic();
  TEST_ASSERT_EQUAL_UINT(16 * 9, r.b.s.size() / 3);  // all notes and sound off, 16 channels
}

void test_note_activity_by_route_and_channel() {
  Rig r;
  fakeNow = 1000;
  r.v.noteOn(1, 4, 60, 90);
  auto level = [](uint8_t vel, uint32_t age) { return static_cast<uint8_t>(age < 100 ? vel : 0); };
  TEST_ASSERT_EQUAL_UINT8(90, r.v.noteActivity(1, 4, 1050, level));
  TEST_ASSERT_EQUAL_UINT8(0, r.v.noteActivity(1, 4, 1200, level));
  TEST_ASSERT_EQUAL_UINT8(0, r.v.noteActivity(0, 4, 1050, level));
}

// A route's notes, where a device has processors before its gear, go to them first; what they take goes no further,
// what they play comes back past them, and anything but notes is never theirs
void test_notes_pass_what_comes_before_the_gear() {
  Rig r;
  struct Seen {
    std::string s;
  } seen;
  r.v.before(
      [](void* ctx, uint8_t route, const mc::MidiMsg& m) {
        char b[24];
        std::snprintf(b, sizeof b, "%u:%02X %02X ", route, m.status, m.data1);
        static_cast<Seen*>(ctx)->s += b;
        return route == 1;  // (route 1's are the processors')
      },
      &seen);
  r.v.noteOn(1, 1, 60, 100);
  r.v.noteOff(1, 1, 60);
  r.v.cc(1, 1, 7, 100);
  r.v.noteOn(0, 2, 62, 90);
  TEST_ASSERT_EQUAL_STRING("1:90 3C 1:80 3C 0:91 3E ", seen.s.c_str());
  TEST_ASSERT_EQUAL_STRING("B0 07 64 ", r.c.s.c_str());
  TEST_ASSERT_EQUAL_STRING("91 3E 5A ", r.a.s.c_str());
  r.v.past(1, mc::MidiMsg::noteOn(1, 64, 80));
  TEST_ASSERT_EQUAL_STRING("B0 07 64 90 40 50 ", r.c.s.c_str());
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_routes_fan_out_in_port_order);
  RUN_TEST(test_tone_and_program_as_each_gear_spells_them);
  RUN_TEST(test_gear_rules_on_raw_messages);
  RUN_TEST(test_play_maps_note_on_zero_and_program);
  RUN_TEST(test_glide_and_panic);
  RUN_TEST(test_note_activity_by_route_and_channel);
  RUN_TEST(test_notes_pass_what_comes_before_the_gear);
  return UNITY_END();
}
