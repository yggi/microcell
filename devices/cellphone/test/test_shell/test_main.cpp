// The shell driven by a finger and the band it plays, on the computer: what is pushed always
// equals a full render, a tap opens an app through its wipe, the mixer mutes and sets levels,
// Options changes the shared groove and keeps SIMs through the host.
#include <unity.h>

#include <cstring>

#include "../../src/shell/shell.h"

using namespace cellphone;

namespace {

class FakeHost : public Host {
public:
  bool slots[groove::SIM_SLOTS] = {};
  uint8_t bytes[groove::SIM_SLOTS][groove::SIM_BYTES];
  int keeps = 0, tests = 0;
  bool loadSim(int slot, groove::Sim& out) override { return slots[slot] && groove::unpack(bytes[slot], out); }
  bool saveSim(int slot, const groove::Sim& s) override {
    groove::pack(s, bytes[slot]);
    return slots[slot] = true;
  }
  void keep(const groove::Sim&, int) override { ++keeps; }
  void runTest() override { ++tests; }
  int load() override { return 40; }
};

tiles::Chr chr;
Ppu ppu;
cellphone::Band band;
FakeHost* host = nullptr;
Shell* shell = nullptr;
uint16_t pushed[SCREEN_W * SCREEN_H], full[SCREEN_W * SCREEN_H];
uint32_t now = 0;
int wrongFrames = 0;

// A frame: 1/30 s of audio, the shell's frame, the flush checked against a full render.
void frame() {
  int16_t buf[cellphone::Band::BLOCK];
  for (int i = 0; i < 16; ++i) band.render(buf, cellphone::Band::BLOCK);  // about 1/30 s
  now += 33;
  shell->frame(now);
  ppu.flush([](int x, int y, int w, int h, const uint16_t* px) {
    for (int j = 0; j < h; ++j) memcpy(pushed + (y + j) * SCREEN_W + x, px + j * w, size_t(w) * 2);
  });
  for (int y = 0; y < SCREEN_H; ++y) ppu.renderLine(y, 0, SCREEN_W, full + y * SCREEN_W);
  if (memcmp(pushed, full, sizeof full) != 0) ++wrongFrames;
}
void frames(int n) {
  for (int i = 0; i < n; ++i) frame();
}
void tap(int x, int y) {
  shell->touch(true, x, y, now);
  frame();
  shell->touch(false, 0, 0, now);
  frame();
}
void hold(int x, int y, int n, int dy = 0) {
  for (int i = 0; i < n; ++i) shell->touch(true, x, y + dy * i / n, now), frame();
  shell->touch(false, 0, 0, now);
  frame();
}
int cardX(int i) { return (1 + (i % 3) * 10) * 8 + 36; }
int cardY(int i) { return (7 + (i / 3) * 10) * 8 + 40; }

void start() {
  static bool inked = false;
  if (!inked) tiles::ink(chr), inked = true;
  delete shell;
  delete host;
  host = new FakeHost;
  band.sim = groove::freshSim();
  band.begin();
  shell = new Shell(ppu, chr, band, *host);
  shell->begin(0);
  ppu.markAll();
  now = 0, wrongFrames = 0;
  frame();
}

void test_opens_an_app_and_comes_back() {
  start();
  tap(cardX(2), cardY(2));
  frames(10);
  TEST_ASSERT_EQUAL(groove::DRUMS, shell->screen());
  tap(16, 39 * 8 + 4);  // BACK
  frames(10);
  TEST_ASSERT_EQUAL(Shell::HOME, shell->screen());
  TEST_ASSERT_EQUAL(0, wrongFrames);
}

void test_mixer_mutes_and_sets_levels() {
  start();
  hold(cardX(0), cardY(0), 20);  // long press
  TEST_ASSERT_EQUAL(1, band.sim.tracks[0].mute);
  TEST_ASSERT_EQUAL(Shell::HOME, shell->screen());  // no tap after a long press
  const uint8_t before = band.sim.tracks[3].level;
  hold(cardX(3), cardY(3), 10, -30);  // dragged up
  TEST_ASSERT_TRUE(band.sim.tracks[3].level > before);
  TEST_ASSERT_EQUAL(Shell::HOME, shell->screen());
  frames(100);  // three seconds after the last edit: kept
  TEST_ASSERT_TRUE(host->keeps >= 1);
  TEST_ASSERT_EQUAL(0, wrongFrames);
}

void test_app_screen_edits_its_track() {
  start();
  tap(cardX(2), cardY(2));
  frames(10);
  const uint8_t step7 = band.sim.tracks[2].pattern[7];
  tap((7 + 7 + 1) * 8 + 4, 8 * 8 + 4);  // KICK lane, step 8 (index 7)
  TEST_ASSERT_EQUAL(step7 ^ groove::KICK, band.sim.tracks[2].pattern[7]);
  tap(15 * 8, 26 * 8);  // the second sound
  TEST_ASSERT_EQUAL(1, band.sim.tracks[2].sound);
  tap(25 * 8, 31 * 8);  // MUTE
  TEST_ASSERT_EQUAL(1, band.sim.tracks[2].mute);
  tap(20 * 8, 35 * 8);  // CLEAR
  for (uint8_t v : band.sim.tracks[2].pattern) TEST_ASSERT_EQUAL(0, v);
  tap(5 * 8, 35 * 8);  // DEMO
  TEST_ASSERT_EQUAL(groove::KICK | groove::HAT, band.sim.tracks[2].pattern[0]);
  TEST_ASSERT_EQUAL(0, wrongFrames);
}

void test_options_change_the_groove_and_keep_sims() {
  start();
  tap(cardX(6), cardY(6));
  frames(10);
  TEST_ASSERT_EQUAL(Shell::OPTIONS, shell->screen());
  tap(200, 7 * 8 + 4);  // TEMPO +
  TEST_ASSERT_EQUAL(121, band.sim.settings.bpm);
  hold(200, 7 * 8 + 4, 30);  // held: repeats
  TEST_ASSERT_TRUE(band.sim.settings.bpm > 123);
  tap(40, 10 * 8 + 4);  // select SWING
  tap(30, 10 * 8 + 4);  // SWING -: stays straight at 50
  TEST_ASSERT_EQUAL(50, band.sim.settings.swing);
  tap(220, 39 * 8 + 4);  // SAVE into SIM 1
  TEST_ASSERT_TRUE(host->slots[0]);
  const uint8_t saved = band.sim.settings.bpm;
  tap(40, 28 * 8 + 4);   // select SIM
  tap(200, 28 * 8 + 4);  // slot 2: empty, the groove stays
  TEST_ASSERT_EQUAL(1, shell->slot());
  TEST_ASSERT_EQUAL(saved, band.sim.settings.bpm);
  band.sim.settings.bpm = 90;
  tap(30, 28 * 8 + 4);  // back to slot 1: loaded at the next block
  frames(2);
  TEST_ASSERT_EQUAL(0, shell->slot());
  TEST_ASSERT_EQUAL(saved, band.sim.settings.bpm);
  tap(40, 31 * 8 + 4);  // ABOUT
  frames(10);
  TEST_ASSERT_EQUAL(Shell::ABOUT, shell->screen());
  tap(120, 32 * 8 + 4);  // the hardware test
  TEST_ASSERT_EQUAL(1, host->tests);
  shell->home();
  frames(10);
  TEST_ASSERT_EQUAL(Shell::HOME, shell->screen());
  TEST_ASSERT_EQUAL(0, wrongFrames);
}

void test_band_plays_in_time() {
  band.sim = groove::freshSim();
  band.sim.settings.bpm = 120;
  band.begin();
  int16_t buf[cellphone::Band::BLOCK];
  for (int i = 0; i < 500; ++i) band.render(buf, cellphone::Band::BLOCK);  // 1 s: 8 sixteenths at 120
  TEST_ASSERT_EQUAL(8, band.step());
  TEST_ASSERT_TRUE(band.hits(groove::DRUMS) > 0);
  TEST_ASSERT_TRUE(band.mixPeak() > 0 || band.peak(groove::BASS) > 0);
  TEST_ASSERT_EQUAL(0, band.hits(groove::NOISE));  // the modem starts muted
}

}  // namespace

void setUp() {}
void tearDown() {}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_opens_an_app_and_comes_back);
  RUN_TEST(test_mixer_mutes_and_sets_levels);
  RUN_TEST(test_app_screen_edits_its_track);
  RUN_TEST(test_options_change_the_groove_and_keep_sims);
  RUN_TEST(test_band_plays_in_time);
  return UNITY_END();
}
