#include <unity.h>

#include <cstring>

#include <microcell/groove/groove.h>
#include <microcell/groove/sim.h>
#include <microcell/groove/tracks.h>
#include <microcell/mix/sum.h>

using namespace mc::groove;

namespace {

struct Recorder {
  int ons = 0, offs = 0, hits = 0, alls = 0;
  uint8_t lastNote = 0, lastVel = 0, notes[8] = {};
  void noteOn(uint8_t n, uint8_t v) {
    if (ons < 8) notes[ons] = n;
    ++ons, lastNote = n, lastVel = v;
  }
  void noteOff(uint8_t) { ++offs; }
  void hit(uint8_t n, uint8_t v) { ++hits, lastNote = n, lastVel = v; }
  void allNotesOff() { ++alls; }
};

void test_note_in_key_and_scale() {
  Settings s;
  s.key = 0, s.scale = MAJOR;
  TEST_ASSERT_EQUAL(60, note(s, 0, 4));
  TEST_ASSERT_EQUAL(64, note(s, 2, 4));
  TEST_ASSERT_EQUAL(72, note(s, 7, 4));
  TEST_ASSERT_EQUAL(59, note(s, -1, 4));  // B below
  s.key = 9, s.scale = MINOR;               // A minor
  TEST_ASSERT_EQUAL(57, note(s, 0, 3));
  TEST_ASSERT_EQUAL(60, note(s, 2, 3));
}

void test_chords_and_names() {
  Settings s;
  s.key = 0, s.scale = MAJOR;
  uint8_t ns[4];
  TEST_ASSERT_EQUAL(3, chordNotes(s, {0, TRIAD}, 4, ns));
  TEST_ASSERT_EQUAL(60, ns[0]);
  TEST_ASSERT_EQUAL(64, ns[1]);
  TEST_ASSERT_EQUAL(67, ns[2]);
  TEST_ASSERT_EQUAL(4, chordNotes(s, {4, SEVENTH}, 4, ns));
  TEST_ASSERT_EQUAL(77, ns[3]);  // G7's F
  char name[8];
  chordName(s, {0, TRIAD}, name);
  TEST_ASSERT_EQUAL_STRING("C", name);
  chordName(s, {5, TRIAD}, name);
  TEST_ASSERT_EQUAL_STRING("Am", name);
  chordName(s, {6, TRIAD}, name);
  TEST_ASSERT_EQUAL_STRING("Bdim", name);
  chordName(s, {4, SEVENTH}, name);
  TEST_ASSERT_EQUAL_STRING("G7", name);
  chordName(s, {0, SEVENTH}, name);
  TEST_ASSERT_EQUAL_STRING("CM7", name);
  chordName(s, {1, SEVENTH}, name);
  TEST_ASSERT_EQUAL_STRING("Dm7", name);
  chordName(s, {1, SUS4}, name);
  TEST_ASSERT_EQUAL_STRING("Dsus", name);
}

void test_clock_straight() {
  Settings s;
  s.bpm = 120, s.swing = 50;
  Clock c(32000);
  c.set(s);
  TEST_ASSERT_EQUAL(4000, c.length(0));  // a sixteenth at 120 is 125 ms
  TEST_ASSERT_EQUAL(4000, c.length(1));
  uint32_t samples = 0;
  int steps = 0;
  while (steps < 16) {
    const uint32_t n = c.untilStep() < 64 ? c.untilStep() : 64;
    samples += n;
    if (c.advance(n)) ++steps;
  }
  TEST_ASSERT_EQUAL(64000, samples);  // a bar: two seconds
  TEST_ASSERT_EQUAL(16, c.step());
  TEST_ASSERT_EQUAL(1, c.bar());
  TEST_ASSERT_EQUAL(0, c.sixteenth());
}

void test_clock_swing_keeps_pairs() {
  Settings s;
  s.bpm = 100, s.swing = 66;
  Clock c(32000);
  c.set(s);
  TEST_ASSERT_TRUE(c.length(0) > c.length(1));
  TEST_ASSERT_EQUAL(uint32_t(32000 * 30 / 100), c.length(0) + c.length(1));
  c.advance(c.untilStep());
  TEST_ASSERT_EQUAL(1, c.step());
  TEST_ASSERT_EQUAL(c.length(1), c.untilStep());
}

void test_play_by_role() {
  Settings s;
  s.key = 0, s.scale = MAJOR;
  s.loop = LOOPS[0].loop;  // I V vi IV
  Track t;
  Recorder r;
  t.pattern[0] = KICK | HAT;
  play(DRUMS, t, s, 0, r);
  TEST_ASSERT_EQUAL(2, r.hits);
  r = Recorder();
  t.pattern[0] = 1;
  play(BASS, t, s, 16, r);  // bar 1: V = G
  TEST_ASSERT_EQUAL(1, r.ons);
  TEST_ASSERT_EQUAL(note(s, 4, 2), r.lastNote);
  r = Recorder();
  play(CHORDS, t, s, 32, r);  // bar 2: vi = Am, voiced close: C E A
  TEST_ASSERT_EQUAL(3, r.ons);
  TEST_ASSERT_EQUAL(60, r.notes[0]);
  TEST_ASSERT_EQUAL(64, r.notes[1]);
  TEST_ASSERT_EQUAL(69, r.notes[2]);
  r = Recorder();
  t.pattern[3] = 5;  // a broken tone: the voiced chord's third from below
  play(CHORDS, t, s, 3, r);  // bar 0: I = C, voiced C E G
  TEST_ASSERT_EQUAL(1, r.ons);
  TEST_ASSERT_EQUAL(67, r.lastNote);
  r = Recorder();
  t.pattern[3] = 0;
  Track a;
  a.pattern[0] = 1, a.pattern[1] = 3;  // the arp's ladder: rung 0 the root an octave up, rung 2 the fifth
  a.knob[2] = 0;                       // PLAIN
  play(ARPS, a, s, 0, r);
  TEST_ASSERT_EQUAL(72, r.lastNote);
  play(ARPS, a, s, 1, r);
  TEST_ASSERT_EQUAL(79, r.lastNote);
  r = Recorder();
  a.knob[2] = 255;  // ECHO: a rest repeats the note two steps back, softer
  play(ARPS, a, s, 2, r);
  TEST_ASSERT_EQUAL(1, r.ons);
  TEST_ASSERT_EQUAL(72, r.lastNote);
  TEST_ASSERT_TRUE(r.lastVel < 60);
  r = Recorder();
  a.knob[2] = 128;  // BOUNCE: the odd steps an octave up
  play(ARPS, a, s, 1, r);
  TEST_ASSERT_EQUAL(91, r.lastNote);
  r = Recorder();
  t.pattern[1] = 0;
  play(MELODY, t, s, 1, r);  // a rest plays nothing
  TEST_ASSERT_EQUAL(0, r.ons + r.alls);
  r = Recorder();
  t.pattern[2] = 3 | 0x40 | 0x80;  // a slide with an accent: no release before it
  play(BASS, t, s, 2, r);
  TEST_ASSERT_EQUAL(0, r.alls);
  TEST_ASSERT_EQUAL(127, r.lastVel);
  TEST_ASSERT_EQUAL(note(s, 2, 2), r.lastNote);
  r = Recorder();
  play(BASS, t, s, 1, r);  // a bass rest stops the note
  TEST_ASSERT_EQUAL(1, r.alls);
}

void test_lab_wheels() {
  uint8_t knob[KNOBS] = {wheel(4, 0), wheel(2, 4), wheel(0, 0), wheel(1, 10)}, pat[16] = {};
  wheelsPattern(knob, pat);
  TEST_ASSERT_EQUAL(KICK, pat[0]);
  TEST_ASSERT_EQUAL(KICK | SNARE, pat[4]);
  TEST_ASSERT_EQUAL(KICK, pat[8]);
  TEST_ASSERT_EQUAL(ZAP, pat[10]);
  TEST_ASSERT_EQUAL(KICK | SNARE, pat[12]);
  TEST_ASSERT_EQUAL(0, pat[1]);
  // a part's drum (the lab's KICK) rides in the high nibble and outlives the wheels
  setDrumVariant(pat, 0, 2);
  TEST_ASSERT_EQUAL(48, drumNote(pat, 0));  // the hammer as a high tom
  TEST_ASSERT_EQUAL(42, drumNote(pat, 2));  // the coils as they were
  knob[0] = wheel(3, 1);
  wheelsPattern(knob, pat);
  TEST_ASSERT_EQUAL(48, drumNote(pat, 0));
  TEST_ASSERT_EQUAL(KICK, pat[1] & 0x0F);
  Sim s = freshSim();
  uint8_t want[16] = {};
  wheelsPattern(s.tracks[DRUMS].knob, want);
  TEST_ASSERT_EQUAL_MEMORY(want, s.tracks[DRUMS].pattern, 16);
}

void test_sim_round_trip() {
  Sim a = freshSim();
  a.settings.bpm = 133, a.settings.key = 7, a.settings.loop.bar[2] = {3, SUS2};
  a.tracks[2].level = 17, a.tracks[5].sound = 2, a.tracks[1].pattern[9] = 2, a.tracks[0].knob[3] = 200;
  a.book[6].used = 1, a.book[6].pattern[4] = 0xC5;
  a.tracks[DRUMS].slide[1] = 40;
  uint8_t bytes[SIM_BYTES];
  pack(a, bytes);
  Sim b;
  TEST_ASSERT_TRUE(unpack(bytes, b));
  TEST_ASSERT_EQUAL(133, b.settings.bpm);
  TEST_ASSERT_EQUAL(7, b.settings.key);
  TEST_ASSERT_EQUAL(3, b.settings.loop.bar[2].degree);
  TEST_ASSERT_EQUAL(SUS2, b.settings.loop.bar[2].kind);
  TEST_ASSERT_EQUAL(17, b.tracks[2].level);
  TEST_ASSERT_EQUAL(2, b.tracks[5].sound);
  TEST_ASSERT_EQUAL(1, b.tracks[NOISE].mute);
  TEST_ASSERT_EQUAL_MEMORY(a.tracks[0].pattern, b.tracks[0].pattern, 16);
  TEST_ASSERT_EQUAL(2, b.tracks[1].pattern[9]);
  TEST_ASSERT_EQUAL(200, b.tracks[0].knob[3]);
  TEST_ASSERT_EQUAL(128, b.tracks[0].knob[0]);
  TEST_ASSERT_EQUAL(1, b.book[0].used);  // a new phone's contacts
  TEST_ASSERT_EQUAL(0, b.book[5].used);
  TEST_ASSERT_EQUAL(1, b.book[6].used);
  TEST_ASSERT_EQUAL(0xC5, b.book[6].pattern[4]);
  TEST_ASSERT_EQUAL(40, b.tracks[DRUMS].slide[1]);
  TEST_ASSERT_EQUAL(128, b.tracks[DRUMS].slide[0]);
  TEST_ASSERT_EQUAL(32, freshSim().tracks[BASS].level);  // the mix starts at half
}

// A version 3 SIM (no sliders) is still read, its sliders as the presets have them.
void test_sim_reads_version_3() {
  Sim a = freshSim();
  a.settings.bpm = 99, a.tracks[3].knob[1] = 7, a.book[8].used = 1;
  uint8_t v4[SIM_BYTES], v3[SIM_BYTES_V3];
  pack(a, v4);
  size_t i = 0, j = 0;
  for (; j < 21; ++j) v3[i++] = v4[j];
  v3[4] = 3;
  for (int t = 0; t < SIM_TRACKS; ++t, j += SIM_TRACK_BYTES)
    for (int k = 0; k < 23; ++k) v3[i++] = v4[j + k];
  for (; j < SIM_BYTES - 2; ++j) v3[i++] = v4[j];
  const uint16_t c = crc16(v3, i);
  v3[i++] = uint8_t(c), v3[i++] = uint8_t(c >> 8);
  TEST_ASSERT_EQUAL(SIM_BYTES_V3, i);
  Sim b;
  TEST_ASSERT_TRUE(unpack(v3, sizeof v3, b));
  TEST_ASSERT_EQUAL(99, b.settings.bpm);
  TEST_ASSERT_EQUAL(7, b.tracks[3].knob[1]);
  TEST_ASSERT_EQUAL(1, b.book[8].used);
  TEST_ASSERT_EQUAL(128, b.tracks[DRUMS].slide[0]);
  TEST_ASSERT_FALSE(unpack(v3, sizeof v3 - 1, b));
}

// The five slots a new phone has: each a groove of its own, its drums its wheels' pattern, every
// office pace valid, and as they are after a save and a load.
void test_sim_presets() {
  for (int i = 0; i < SIM_SLOTS; ++i) {
    const Sim a = presetSim(i);
    uint8_t want[16];
    wheelsPattern(a.tracks[DRUMS].knob, want);
    TEST_ASSERT_EQUAL_MEMORY(want, a.tracks[DRUMS].pattern, 16);
    for (int m = 0; m < OFFICE_MACHINES; ++m) TEST_ASSERT_TRUE(a.tracks[OFFICE].pattern[8 + m] < OFFICE_PACE_COUNT);
    int notes = 0;
    for (uint8_t v : a.tracks[BASS].pattern) notes += v != 0;
    TEST_ASSERT_TRUE(notes > 0);
    uint8_t bytes[SIM_BYTES];
    pack(a, bytes);
    Sim b;
    TEST_ASSERT_TRUE(unpack(bytes, b));
    TEST_ASSERT_EQUAL(a.settings.bpm, b.settings.bpm);
    TEST_ASSERT_EQUAL_MEMORY(a.tracks[OFFICE].pattern, b.tracks[OFFICE].pattern, 16);
  }
  TEST_ASSERT_TRUE(presetSim(0).settings.bpm != presetSim(2).settings.bpm);
  TEST_ASSERT_EQUAL(100, freshSim().settings.bpm);  // a slower tempo to start
}

// The office: each machine on its own pace, eight steps round.
void test_office_paces() {
  uint8_t p[16] = {1, 0, 0, 0, 0, 0, 0, 0, 0, 1, 2, 3};  // the bin on its first step; paces x2, x1, 2:3, 1:2
  TEST_ASSERT_EQUAL(0, officeStep(p, 0, 0));
  TEST_ASSERT_EQUAL(1, officeStep(p, 0, 1));
  TEST_ASSERT_EQUAL(0, officeStep(p, 0, 8));   // eight sixteenths: round again
  TEST_ASSERT_EQUAL(-1, officeStep(p, 1, 3));  // between its eighths
  TEST_ASSERT_EQUAL(2, officeStep(p, 2, 6));   // dotted eighths
  TEST_ASSERT_EQUAL(0, officeStep(p, 2, 24));  // 8 x 3 sixteenths: round after a bar and a half
  TEST_ASSERT_EQUAL(4, officeStep(p, 3, 16));
}

void test_sim_rejects_damage() {
  Sim a = freshSim();
  uint8_t bytes[SIM_BYTES];
  pack(a, bytes);
  Sim b;
  b.settings.bpm = 77;
  bytes[30] ^= 1;
  TEST_ASSERT_FALSE(unpack(bytes, b));
  TEST_ASSERT_EQUAL(77, b.settings.bpm);  // untouched
  uint8_t empty[SIM_BYTES];
  memset(empty, 0xFF, sizeof empty);  // an erased slot
  TEST_ASSERT_FALSE(unpack(empty, b));
}

void test_mix_knee() {
  using mc::mix::knee;
  TEST_ASSERT_EQUAL(1000, knee(1000));
  TEST_ASSERT_EQUAL(-16384, knee(-16384));
  TEST_ASSERT_EQUAL(32767, knee(3 * 16384));
  TEST_ASSERT_EQUAL(32767, knee(1 << 30));
  TEST_ASSERT_EQUAL(-32767, knee(-(1 << 30)));
  int prev = 0;
  for (int v = 0; v < 60000; v += 97) {  // rises, never falls
    const int k = knee(v);
    TEST_ASSERT_TRUE(k >= prev);
    prev = k;
  }
}

void test_mix_sum() {
  int32_t bus[4] = {};
  const int16_t a[4] = {1000, -1000, 30000, 0}, b[4] = {1000, -1000, 30000, 5};
  mc::mix::add(bus, a, 4, 64);
  mc::mix::add(bus, b, 4, 32);
  int16_t out[4];
  mc::mix::finish(bus, out, 4, 64);
  TEST_ASSERT_EQUAL(1500, out[0]);
  TEST_ASSERT_EQUAL(-1500, out[1]);
  TEST_ASSERT_TRUE(out[2] > 30000 && out[2] <= 32767);  // bent, not wrapped
  TEST_ASSERT_EQUAL(30000, mc::mix::peak(a, 4));
}

}  // namespace

void setUp() {}
void tearDown() {}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_note_in_key_and_scale);
  RUN_TEST(test_chords_and_names);
  RUN_TEST(test_clock_straight);
  RUN_TEST(test_clock_swing_keeps_pairs);
  RUN_TEST(test_play_by_role);
  RUN_TEST(test_lab_wheels);
  RUN_TEST(test_sim_round_trip);
  RUN_TEST(test_sim_reads_version_3);
  RUN_TEST(test_sim_presets);
  RUN_TEST(test_office_paces);
  RUN_TEST(test_sim_rejects_damage);
  RUN_TEST(test_mix_knee);
  RUN_TEST(test_mix_sum);
  return UNITY_END();
}
