// The shell driven by a finger and the band it plays, on the computer: what is pushed always
// equals a full render, the start screen gives way to a push, a tap opens an app through its wipe,
// the mixer sets levels, a hold breaks the screen into an effect and FIX mends it, untouched
// apps close, the phone dials a bassline, POWER switches it off, the arcade digs for chords, Options changes the shared groove and keeps SIMs through the host.
#include <unity.h>

#include <cmath>
#include <cstring>
#include <initializer_list>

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
  TEST_ASSERT_EQUAL(Shell::START, shell->screen());
  tap(120, 200);  // PUSH SCREEN TO CONTINUE
  frames(10);
  TEST_ASSERT_EQUAL(Shell::HOME, shell->screen());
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

void test_start_screen_is_silent_until_pushed() {
  delete shell;
  shell = new Shell(ppu, chr, band, *host);
  band.begin();
  shell->begin(0);
  frame();  // silent at once, no fade
  for (int t = 0; t < cellphone::Band::TRACKS; ++t) TEST_ASSERT_TRUE(band.closed(t));
  tap(120, 200);
  frames(10);
  for (int t = 0; t < cellphone::Band::TRACKS; ++t) TEST_ASSERT_FALSE(band.closed(t));
}

void test_hold_breaks_the_screen_and_fix_mends_it() {
  start();
  hold(cardX(7), cardY(7), 25);  // held below the block: no crack, only the block is glass to break
  TEST_ASSERT_EQUAL(0, shell->cracks());
  hold(40, 28, 25);  // the SIM's block, left: a crack (stutter), no tap
  TEST_ASSERT_EQUAL(1, shell->cracks());
  TEST_ASSERT_EQUAL(Shell::HOME, shell->screen());
  TEST_ASSERT_EQUAL(1, band.glitch.slot[Glitch::STUTTER].on);
  frames(30);  // let go: it closes partly
  const uint8_t closed = band.glitch.slot[Glitch::STUTTER].amount;
  TEST_ASSERT_TRUE(closed > 0 && closed < 128);
  hold(44, 30, 25);  // held again: open, and wider when let go
  frames(30);
  TEST_ASSERT_TRUE(band.glitch.slot[Glitch::STUTTER].amount > closed);
  TEST_ASSERT_EQUAL(1, shell->cracks());
  // a second, on the right, dragged up and right: the low-pass, shifted
  for (int i = 0; i < 25; ++i) shell->touch(true, 200, 28, now), frame();
  for (int i = 0; i < 10; ++i) shell->touch(true, 200 + 2 * i, 28 - 2 * i, now), frame();
  shell->touch(false, 0, 0, now), frame();
  TEST_ASSERT_EQUAL(2, shell->cracks());
  TEST_ASSERT_EQUAL(1, band.glitch.slot[Glitch::FILTER].on);
  TEST_ASSERT_TRUE(band.glitch.slot[Glitch::FILTER].x > 128);
  TEST_ASSERT_TRUE(band.glitch.slot[Glitch::FILTER].y > 128);
  hold(120, 28, 25);  // two at most: the middle reopens the nearest
  TEST_ASSERT_EQUAL(2, shell->cracks());
  TEST_ASSERT_EQUAL(0, band.glitch.slot[Glitch::CRUSH].on);
  tap(120, 39 * 8 + 4);  // FIX SCREEN
  TEST_ASSERT_EQUAL(0, shell->cracks());
  TEST_ASSERT_FALSE(band.glitch.any());
  TEST_ASSERT_EQUAL(0, wrongFrames);
}

int dozing() {
  int n = 0;
  for (int t = 0; t < cellphone::Band::TRACKS; ++t) n += !band.isOpen(t);
  return n;
}

void test_untouched_apps_fade_and_close() {
  start();
  frames(30 * 50);
  tap(cardX(2), cardY(2));  // LAB, touched at 50 s
  frames(10);
  tap(16, 39 * 8 + 4);      // BACK
  frames(30 * 12);          // 62 s: the first app dozes off, alone
  TEST_ASSERT_EQUAL(1, dozing());
  int first = -1;
  for (int t = 0; t < cellphone::Band::TRACKS; ++t)
    if (!band.isOpen(t)) first = t;
  frames(30 * 2);  // two seconds into its fade: still half there (a gentle fade)
  TEST_ASSERT_TRUE(band.life(first) > cellphone::Band::LIFE / 2);
  frames(30 * 11);  // 75 s: the next one, twelve seconds later
  TEST_ASSERT_EQUAL(2, dozing());
  TEST_ASSERT_TRUE(band.closed(first));
  TEST_ASSERT_TRUE(band.isOpen(groove::DRUMS));
  frames(30 * 75);  // 150 s: every app asleep, the LAB too
  TEST_ASSERT_TRUE(band.closed(groove::DRUMS));
  TEST_ASSERT_EQUAL(cellphone::Band::TRACKS, dozing());
  tap(cardX(0), cardY(0));  // touching PHONE opens it again
  frames(10);
  TEST_ASSERT_FALSE(band.closed(groove::BASS));
}

void test_mixer_sets_levels() {
  start();
  const uint8_t before = band.sim.tracks[3].level;
  hold(cardX(3), cardY(3), 10, -30);  // dragged up
  TEST_ASSERT_TRUE(band.sim.tracks[3].level > before);
  TEST_ASSERT_EQUAL(Shell::HOME, shell->screen());
  TEST_ASSERT_EQUAL(-1, band.focused());  // home is the mixer: every app heard
  TEST_ASSERT_EQUAL(32, band.sim.tracks[0].level);  // levels start at half
  frames(100);  // three seconds after the last edit: kept
  TEST_ASSERT_TRUE(host->keeps >= 1);
  TEST_ASSERT_EQUAL(0, wrongFrames);
}

// The jets: aliens shot down are the arp's steps (stars), a star shot brings the alien back; the
// plane's altitude is the note a shot writes, its side the arp's motion; the hangar changes the plane.
void test_jets_squadron_is_the_arp() {
  start();
  tap(cardX(4), cardY(4));
  frames(10);
  TEST_ASSERT_EQUAL(groove::ARPS, shell->screen());
  Jets& j = shell->jets();
  groove::Track& tr = band.sim.tracks[groove::ARPS];
  for (uint8_t v : tr.pattern) TEST_ASSERT_EQUAL(0, v);  // a new SIM: the whole squadron
  // fly to the far left, low, and fire for two seconds
  for (int i = 0; i < 60; ++i) shell->touch(true, 10, 254, now), frame();
  shell->touch(false, 0, 0, now), frame();
  int stars = 0, roots = 0;
  for (uint8_t v : tr.pattern) {
    stars += v != 0, roots += v == 1;  // fired low: the root (the first shots while the plane sank, a rung or two up)
    TEST_ASSERT_TRUE(v <= 3);
  }
  TEST_ASSERT_TRUE(stars >= 1 && roots >= 1);
  TEST_ASSERT_TRUE(j.score() >= 100);
  TEST_ASSERT_EQUAL(groove::PLAIN, groove::arpMotion(tr));  // far left
  // to the right, high: higher notes, the echo
  for (int i = 0; i < 40; ++i) shell->touch(true, 230, 150, now), frame();
  shell->touch(false, 0, 0, now), frame();
  TEST_ASSERT_EQUAL(groove::ECHO, groove::arpMotion(tr));
  TEST_ASSERT_EQUAL(Jets::RUNGS - 1, j.rung());
  int high = 0;
  for (uint8_t v : tr.pattern) high += v == Jets::RUNGS;
  TEST_ASSERT_TRUE(high >= 1);
  tap(24 * 8, 33 * 8);  // the hangar: the jet
  TEST_ASSERT_EQUAL(1, tr.sound);
  for (int i = 0; i < 8; ++i) shell->touch(true, 40 + i * 14, 33 * 8 + 4, now), frame();  // THROTTLE up
  shell->touch(false, 0, 0, now), frame();
  TEST_ASSERT_TRUE(tr.knob[0] > 128);
  frames(30);
  TEST_ASSERT_TRUE(band.peak(groove::ARPS) > 0 || band.hits(groove::ARPS) > 0);
  hold(120, 20, 25);  // the scoreboard is glass
  TEST_ASSERT_EQUAL(1, shell->cracks());
  TEST_ASSERT_EQUAL(0, wrongFrames);
}

// The dance: arrows rise, a lane tapped as its arrow arrives catches it (a note in the melody's
// loop), the combo grows the form; the band plays along (not alone); missing resets the form.
void test_dance_rewards_skill() {
  start();
  tap(cardX(3), cardY(3));
  frames(10);
  TEST_ASSERT_EQUAL(groove::MELODY, shell->screen());
  TEST_ASSERT_EQUAL(groove::MELODY, band.focused());  // in front, the band behind
  Dance& d = shell->dance();
  // a perfect dancer: tap each lane when its next arrow's step begins
  int caught = 0;
  for (int f = 0; f < 600 && caught < 14; ++f) {
    frame();
    for (int l = 0; l < Dance::LANES; ++l) {
      const int64_t n = d.nextIn(l);
      if (n >= 0 && int64_t(band.step()) == n) {
        tap(Dance::laneX(l), 150);
        ++caught;
        break;
      }
    }
  }
  TEST_ASSERT_TRUE(d.combo() >= 12);
  TEST_ASSERT_EQUAL(2, band.lush());  // twelve in a row: doubled
  int notes = 0;
  for (uint8_t v : band.sim.tracks[groove::MELODY].pattern) notes += v != 0;
  TEST_ASSERT_TRUE(notes >= 3);
  TEST_ASSERT_TRUE(d.score() > 0);
  frames(60);  // stop dancing: arrows go by
  TEST_ASSERT_EQUAL(0, d.combo());
  TEST_ASSERT_EQUAL(0, band.lush());
  for (int i = 0; i < 8; ++i) shell->touch(true, 110 - i * 10, 33 * 8 + 4, now), frame();  // LIGHTS down
  shell->touch(false, 0, 0, now), frame();
  TEST_ASSERT_TRUE(band.sim.tracks[groove::MELODY].knob[0] < 128);
  hold(120, 24, 25);  // the scoreboard is glass
  TEST_ASSERT_EQUAL(1, shell->cracks());
  TEST_ASSERT_EQUAL(0, wrongFrames);
}

int verbX(int i) { return (2 + (i % 3) * 5) * 8 + 8; }
int verbY(int i) { return (31 + (i / 3) * 3) * 8 + 4; }

void test_lab_machine_plays_the_drums() {
  start();
  tap(cardX(2), cardY(2));
  frames(10);
  TEST_ASSERT_EQUAL(groove::DRUMS, shell->screen());
  TEST_ASSERT_EQUAL(groove::DRUMS, band.focused());  // an open app plays in front
  groove::Track& tr = band.sim.tracks[groove::DRUMS];
  const uint8_t kick = tr.knob[0];
  tap(100, 46);  // LOOK at the hammer: nothing changes
  TEST_ASSERT_EQUAL(kick, tr.knob[0]);
  tap(verbX(Lab::PUSH), verbY(Lab::PUSH));
  tap(100, 46);  // PUSH the hammer: a peg more on the kick's wheel
  TEST_ASSERT_EQUAL(groove::wheelPegs(kick) + 1, groove::wheelPegs(tr.knob[0]));
  uint8_t want[16] = {};
  groove::wheelsPattern(tr.knob, want);
  TEST_ASSERT_EQUAL_MEMORY(want, tr.pattern, 16);
  tap(verbX(Lab::TURN), verbY(Lab::TURN));
  const uint8_t snare = tr.knob[1];
  tap(144, 96);  // TURN the snare's wheel a notch
  TEST_ASSERT_EQUAL((groove::wheelTurn(snare) + 1) % 16, groove::wheelTurn(tr.knob[1]));
  tap(verbX(Lab::USE), verbY(Lab::USE));
  tap(196, 156);  // USE the flywheel: the machine stops
  TEST_ASSERT_EQUAL(1, tr.mute);
  tap(196, 156);  // and starts
  TEST_ASSERT_EQUAL(0, tr.mute);
  tap(22 * 8, 31 * 8);  // the C64 cartridge
  TEST_ASSERT_EQUAL(1, tr.sound);
  tap(verbX(Lab::KICK), verbY(Lab::KICK));
  const uint8_t pegs[4] = {uint8_t(groove::wheelPegs(tr.knob[0])), uint8_t(groove::wheelPegs(tr.knob[1])),
                           uint8_t(groove::wheelPegs(tr.knob[2])), uint8_t(groove::wheelPegs(tr.knob[3]))};
  tap(60, 140);  // KICK the tanks: they sound different (another effect), the wheels stay
  for (int v = 0; v < 4; ++v) TEST_ASSERT_EQUAL(pegs[v], groove::wheelPegs(tr.knob[v]));
  TEST_ASSERT_TRUE(groove::drumNote(tr.pattern, 3) >= 60 && groove::drumNote(tr.pattern, 3) < 72);
  hold(60, 140, 25);  // held down: the tanks break
  TEST_ASSERT_EQUAL(8, band.broken());
  tap(verbX(Lab::USE), verbY(Lab::USE));
  tap(60, 140);  // USE mends them
  TEST_ASSERT_EQUAL(0, band.broken());
  frames(30);  // the room shakes and settles
  TEST_ASSERT_EQUAL(0, ppu.band(Ppu::BACK, 0).sx);
  // the coils are sliders: the left one's charge is the kit's pitch, the right one's its decay
  for (int i = 0; i < 10; ++i) shell->touch(true, 20, 150 - i * 8, now), frame();
  shell->touch(false, 0, 0, now), frame();
  TEST_ASSERT_TRUE(tr.slide[0] > 200);
  TEST_ASSERT_EQUAL(128, tr.slide[1]);
  for (int i = 0; i < 10; ++i) shell->touch(true, 220, 100 + i * 8, now), frame();
  shell->touch(false, 0, 0, now), frame();
  TEST_ASSERT_TRUE(tr.slide[1] < 60);
  hold(100, 28, 25);  // the shelf is glass
  TEST_ASSERT_EQUAL(1, shell->cracks());
  frames(200);  // the machine runs: its wheels turn, frames stay right
  TEST_ASSERT_EQUAL(0, wrongFrames);
}

// The arcade's pad: a way (0 up, 1 right, 2 down, 3 left) held for n frames, then let go.
void steer(int d, int n) {
  static const int X[4] = {68, 92, 68, 44}, Y[4] = {236, 256, 276, 256};
  for (int i = 0; i < n; ++i) shell->touch(true, X[d], Y[d], now), frame();
  shell->touch(false, 0, 0, now);
  frame();
}
void act() { tap(200, 30 * 8 + 4); }

void test_arcade_digs_for_chords() {
  start();
  tap(cardX(1), cardY(1));
  frames(10);
  TEST_ASSERT_EQUAL(groove::CHORDS, shell->screen());
  Arcade& a = shell->arcade();
  a.putGem(0, 12, 11), a.putGem(1, 13, 11), a.putGem(2, 0, 11);  // out of the way
  TEST_ASSERT_EQUAL(0, a.diggerY());
  steer(2, 48);  // down through the topsoil: a tunnel behind him
  TEST_ASSERT_EQUAL(48, a.diggerY());
  TEST_ASSERT_TRUE(a.dugAt(7, 1) && a.dugAt(7, 2) && a.dugAt(7, 3));
  // FLAG: the bar playing now becomes the spot's chord (column 7: degree 4; topsoil: a triad)
  const int bar = int((band.step() / 16) % groove::LOOP_BARS);
  act();
  TEST_ASSERT_EQUAL(3, band.sim.settings.loop.bar[bar].degree);
  TEST_ASSERT_EQUAL(groove::TRIAD, band.sim.settings.loop.bar[bar].kind);
  int notes = 0;
  for (uint8_t v : band.sim.tracks[groove::CHORDS].pattern) notes += v != 0;
  TEST_ASSERT_TRUE(notes > 0);  // an empty voice starts stabbing
  // a bug in the tunnel ahead: four pumps and it pops
  a.digAt(7, 4), a.digAt(7, 5), a.placeBug(0, 7, 5);
  for (int i = 0; i < 4; ++i) act();
  TEST_ASSERT_EQUAL(1, a.pops());
  // a gem dug up picks the style
  a.putGem(0, 8, 3);
  steer(1, 16);
  TEST_ASSERT_EQUAL(1, a.found());
  // the earth under a rock dug away: it wobbles, falls, lands
  a.digAt(6, 7);
  frames(80);
  TEST_ASSERT_EQUAL(7 * 16, a.rockY(2));
  hold(120, 100, 25);  // the dig is glass too
  TEST_ASSERT_EQUAL(1, shell->cracks());
  // the dig plays the sound: deeper, a dimmer lamp; underground, the air runs low; a bug near, tension
  const groove::Track& ct = band.sim.tracks[groove::CHORDS];
  TEST_ASSERT_TRUE(a.lamp() < 200);
  TEST_ASSERT_EQUAL(a.lamp(), ct.knob[0]);
  TEST_ASSERT_TRUE(a.air() < 255);
  TEST_ASSERT_TRUE(ct.knob[3] < 255);
  const int cx = (a.diggerX() + 8) / 16, cy = (a.diggerY() + 8) / 16;
  a.placeBug(1, cx + 2, cy);
  frames(6);
  TEST_ASSERT_TRUE(a.danger() > 64);
  TEST_ASSERT_TRUE(ct.knob[1] > 128);
  TEST_ASSERT_EQUAL(0, wrongFrames);
}

void test_options_change_the_groove_and_keep_sims() {
  start();
  tap(120, 8);  // the status bar: Options
  frames(10);
  TEST_ASSERT_EQUAL(Shell::OPTIONS, shell->screen());
  tap(200, 7 * 8 + 4);  // TEMPO +
  TEST_ASSERT_EQUAL(101, band.sim.settings.bpm);  // from 100
  hold(200, 7 * 8 + 4, 30);  // held: repeats
  TEST_ASSERT_TRUE(band.sim.settings.bpm > 103);
  tap(40, 10 * 8 + 4);  // select SWING
  tap(30, 10 * 8 + 4);  // SWING -: stays straight at 50
  TEST_ASSERT_EQUAL(50, band.sim.settings.swing);
  tap(220, 39 * 8 + 4);  // SAVE into SIM 1
  TEST_ASSERT_TRUE(host->slots[0]);
  const uint8_t saved = band.sim.settings.bpm;
  tap(40, 28 * 8 + 4);   // select SIM
  tap(200, 28 * 8 + 4);  // slot 2: never saved to, its own groove (ARCADE)
  frames(2);
  TEST_ASSERT_EQUAL(1, shell->slot());
  TEST_ASSERT_EQUAL(groove::presetSim(1).settings.bpm, band.sim.settings.bpm);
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

int keyPx(int k) { return (2 + (k % 3) * 9 + 4) * 8; }
int keyPy(int k) { return (15 + (k / 3) * 5 + 2) * 8; }
constexpr int BAR_Y = 38 * 8 + 4, BAR_RIGHT = 210, SOFT_Y = 13 * 8 + 4;

void test_phone_dials_a_bassline() {
  start();
  tap(cardX(0), cardY(0));
  frames(10);
  TEST_ASSERT_EQUAL(groove::BASS, shell->screen());
  tap(keyPx(0), keyPy(0));    // 1
  tap(keyPx(9), keyPy(9));    // * accent
  tap(keyPx(4), keyPy(4));    // 5
  tap(keyPx(11), keyPy(11));  // # slide
  tap(keyPx(10), keyPy(10));  // 0 rest
  tap(BAR_RIGHT, BAR_Y);      // CALL
  const uint8_t* pat = band.sim.tracks[groove::BASS].pattern;
  TEST_ASSERT_EQUAL(0x81, pat[0]);
  TEST_ASSERT_EQUAL(0x45, pat[1]);
  TEST_ASSERT_EQUAL(0, pat[2]);
  TEST_ASSERT_EQUAL(0x81, pat[3]);  // looped to fill
  TEST_ASSERT_EQUAL(0, pat[14]);
  TEST_ASSERT_EQUAL(0x81, pat[15]);
  // STORE, then 5: the number is a contact on the SIM
  TEST_ASSERT_EQUAL(0, band.sim.book[4].used);
  tap(15 * 8, SOFT_Y);
  tap(keyPx(4), keyPy(4));
  TEST_ASSERT_EQUAL(1, band.sim.book[4].used);
  TEST_ASSERT_EQUAL_MEMORY(pat, band.sim.book[4].pattern, 16);
  TEST_ASSERT_EQUAL(0x81, pat[0]);  // storing dialed nothing
  // holding 2 speed-dials PIZZA
  hold(keyPx(1), keyPy(1), 20);
  TEST_ASSERT_EQUAL_MEMORY(band.sim.book[1].pattern, pat, 16);
  // the LCD does not take taps, it cracks
  hold(100, 50, 25);
  TEST_ASSERT_EQUAL(1, shell->cracks());
  hold(keyPx(4), keyPy(4) + 8, 25);  // nor do the keys
  TEST_ASSERT_EQUAL(1, shell->cracks());
  // CLEAR: on a call, the call ends; dialing, the last key is taken back
  tap(24 * 8, SOFT_Y);
  for (int i = 0; i < 16; ++i) TEST_ASSERT_EQUAL(0, pat[i]);
  tap(keyPx(0), keyPy(0));  // 1
  tap(keyPx(1), keyPy(1));  // 2
  tap(24 * 8, SOFT_Y);      // CLEAR: the 2 taken back
  tap(BAR_RIGHT, BAR_Y);    // CALL
  for (int i = 0; i < 16; ++i) TEST_ASSERT_EQUAL(1, pat[i]);
  // DIALTONE: the TONE pad up and right raises cutoff and resonance
  tap(5 * 8, SOFT_Y);
  const uint8_t* knob = band.sim.tracks[groove::BASS].knob;
  for (int i = 0; i < 10; ++i) shell->touch(true, 60 + 4 * i, 180 - 4 * i, now), frame();
  shell->touch(false, 0, 0, now), frame();
  TEST_ASSERT_TRUE(knob[0] > 128);
  TEST_ASSERT_TRUE(knob[1] > 128);
  TEST_ASSERT_EQUAL(128, knob[2]);
  tap(15 * 8, 30 * 8);  // LINE 2
  TEST_ASSERT_EQUAL(1, band.sim.tracks[groove::BASS].sound);
  TEST_ASSERT_EQUAL(0, wrongFrames);
}

void test_power_switches_the_phone_off() {
  start();
  const uint8_t sound = band.sim.tracks[groove::BASS].pattern[0];
  hold(40, 28, 25);  // a crack first: switching off mends it
  TEST_ASSERT_EQUAL(1, shell->cracks());
  tap(BAR_RIGHT, BAR_Y);  // POWER
  frames(10);
  TEST_ASSERT_EQUAL(Shell::START, shell->screen());
  TEST_ASSERT_EQUAL(0, shell->cracks());
  for (int t = 0; t < cellphone::Band::TRACKS; ++t) TEST_ASSERT_TRUE(band.closed(t));  // silent at once
  tap(120, 200);  // pushed: on again, the groove as it was
  frames(10);
  TEST_ASSERT_EQUAL(Shell::HOME, shell->screen());
  TEST_ASSERT_FALSE(band.closed(groove::BASS));
  TEST_ASSERT_EQUAL(sound, band.sim.tracks[groove::BASS].pattern[0]);
  TEST_ASSERT_EQUAL(0, wrongFrames);
}

// The office: a sheet in a slot is the machine's step, each machine on its own pace.
void test_office_processes_paper() {
  start();
  tap(cardX(6), cardY(6));
  frames(10);
  TEST_ASSERT_EQUAL(groove::OFFICE, shell->screen());
  TEST_ASSERT_EQUAL(groove::OFFICE, band.focused());
  const uint8_t* pat = band.sim.tracks[groove::OFFICE].pattern;
  tap(3 * 8 + 8, 14 * 8 + 4);   // the bin's week, its first day
  tap(15 * 8 + 8, 19 * 8 + 4);  // the stapler's week, its fifth day
  TEST_ASSERT_EQUAL(1, pat[0]);
  TEST_ASSERT_EQUAL(2, pat[4]);
  tap(27 * 8 + 4, 17 * 8 + 4);  // the stapler faster: x2
  TEST_ASSERT_EQUAL(0, pat[9]);
  tap(20 * 8 + 4, 13 * 8 + 4);  // the bin slower: 2:3
  TEST_ASSERT_EQUAL(2, pat[8]);
  // PAPER dragged right: the machines higher
  for (int i = 0; i < 8; ++i) shell->touch(true, 40 + i * 16, 31 * 8 + 4, now), frame();
  shell->touch(false, 0, 0, now), frame();
  TEST_ASSERT_TRUE(band.sim.tracks[groove::OFFICE].knob[0] > 128);
  tap(24 * 8, 31 * 8);  // ROOM: the open-plan floor
  TEST_ASSERT_EQUAL(1, band.sim.tracks[groove::OFFICE].sound);
  tap(24 * 8, 34 * 8);  // PRIORITIZE: everything reshuffled, the bin still on the first day
  TEST_ASSERT_EQUAL(1, pat[0] & 1);
  const uint8_t hits = band.hits(groove::OFFICE);
  frames(90);  // three seconds: the bin and the stapler at work
  TEST_ASSERT_TRUE(uint8_t(band.hits(groove::OFFICE) - hits) >= 2);
  TEST_ASSERT_TRUE(band.peak(groove::OFFICE) > 0 || band.mixPeak() > 0);
  hold(120, 40, 25);  // the wall is glass
  TEST_ASSERT_EQUAL(1, shell->cracks());
  TEST_ASSERT_EQUAL(0, wrongFrames);
}

// The modem: ATDT dials (DTMF, the handshake) and connects; bits are the packets; ATH hangs up.
void test_modem_dials_the_bbs() {
  start();
  tap(cardX(5), cardY(5));
  frames(10);
  TEST_ASSERT_EQUAL(groove::NOISE, shell->screen());
  groove::Track& tr = band.sim.tracks[groove::NOISE];
  TEST_ASSERT_EQUAL(1, tr.mute);  // a new SIM: the modem waits
  tap(3 * 8, 33 * 8 + 4);         // ATDT
  frames(3);
  TEST_ASSERT_EQUAL(0, tr.mute);
  TEST_ASSERT_EQUAL(Dialup::DIALING, band.line().state());
  bool connected = false;
  for (int i = 0; i < 400 && !connected; ++i) frame(), connected = band.line().state() == Dialup::ONLINE;
  TEST_ASSERT_TRUE(connected);
  frames(2);
  bool said = false;
  for (int l = 0; l < Modem::LINES; ++l) said |= strncmp(shell->modem().lineAt(l), "CONNECT", 7) == 0;
  TEST_ASSERT_TRUE(said);
  tap(7 * 8 + 4, 27 * 8 + 4);  // the first byte's second bit: a burst, then held
  TEST_ASSERT_EQUAL(1, tr.pattern[1]);
  tap(7 * 8 + 4, 27 * 8 + 4);
  TEST_ASSERT_EQUAL(2, tr.pattern[1]);
  for (int i = 0; i < 8; ++i) shell->touch(true, 150 - i * 12, 22 * 8 + 4, now), frame();  // BAUD down
  shell->touch(false, 0, 0, now), frame();
  TEST_ASSERT_TRUE(tr.knob[0] < 128);
  frames(30);
  TEST_ASSERT_TRUE(band.peak(groove::NOISE) > 0);
  tap(15 * 8, 33 * 8 + 4);  // +++
  frames(2);
  TEST_ASSERT_EQUAL(Dialup::ESCAPED, band.line().state());
  tap(21 * 8, 33 * 8 + 4);  // ATH
  frames(6);
  TEST_ASSERT_EQUAL(Dialup::HUNG_UP, band.line().state());
  TEST_ASSERT_EQUAL_STRING("NO CARRIER", shell->modem().lineAt(Modem::LINES - 1));
  hold(120, 60, 25);  // the terminal is glass
  TEST_ASSERT_EQUAL(1, shell->cracks());
  TEST_ASSERT_EQUAL(0, wrongFrames);
}

// Options from the status bar: tapped, or pulled down; BACK returns to the app.
void test_options_from_the_status_bar() {
  start();
  tap(cardX(0), cardY(0));
  frames(10);
  for (int i = 0; i < 8; ++i) shell->touch(true, 120, 6 + i * 6, now), frame();
  shell->touch(false, 0, 0, now), frame();
  frames(10);
  TEST_ASSERT_EQUAL(Shell::OPTIONS, shell->screen());
  tap(16, 39 * 8 + 4);  // BACK: the phone again
  frames(10);
  TEST_ASSERT_EQUAL(groove::BASS, shell->screen());
  TEST_ASSERT_EQUAL(0, wrongFrames);
}

// The incoming call: CALL ME in Options rings from the next bar; the call screen comes over;
// MAILBOX picked: the answering machine replays the beat; then back where the call came in.
void test_incoming_call() {
  start();
  tap(cardX(0), cardY(0));
  frames(10);
  tap(120, 6);  // the status bar: Options
  frames(10);
  TEST_ASSERT_EQUAL(Shell::OPTIONS, shell->screen());
  tap(60, 25 * 8 + 4);  // the CALLS row
  tap(25 * 8, 39 * 8 + 4);  // CALL ME
  TEST_ASSERT_TRUE(band.callPending());
  for (int i = 0; i < 150 && band.call() != cellphone::Band::RINGING; ++i) frame();
  TEST_ASSERT_EQUAL(cellphone::Band::RINGING, band.call());
  frames(12);
  TEST_ASSERT_EQUAL(Shell::CALL, shell->screen());
  tap(21 * 8, 27 * 8);  // MAILBOX
  frames(6);
  TEST_ASSERT_EQUAL(cellphone::Band::MAILBOX, band.call());
  for (int i = 0; i < 200 && band.call() != cellphone::Band::NO_CALL; ++i) frame();
  TEST_ASSERT_EQUAL(cellphone::Band::NO_CALL, band.call());
  frames(12);
  TEST_ASSERT_EQUAL(groove::BASS, shell->screen());  // back where it rang
  // DROP: everything but the drums goes quiet for the bars of the call
  band.ring();
  for (int i = 0; i < 150 && band.call() != cellphone::Band::RINGING; ++i) frame();
  frames(12);
  tap(21 * 8, 22 * 8);  // DROP
  frames(6);
  TEST_ASSERT_EQUAL(cellphone::Band::DROP, band.call());
  TEST_ASSERT_EQUAL(0, wrongFrames);
}

// The light is the master filter's cutoff (bright open, dark closed, within the range seen) and
// the colours' drift; a flash rolls a step. The contrast wheel plays the mix too.
void test_light_and_contrast_play_the_mix() {
  start();
  const int bright = 4095 - 3000, dark = 4095 - 600;  // the raw reading: a darker room reads higher
  for (int i = 0; i < 30; ++i) shell->light(dark, now), frame();
  for (int i = 0; i < 30; ++i) shell->light(bright, now), frame();
  TEST_ASSERT_TRUE(shell->lightLevel() > 240);  // the brightest seen: open
  TEST_ASSERT_TRUE(ppu.hueDrift() < 4);
  for (int i = 0; i < 60; ++i) shell->light(dark, now), frame();
  TEST_ASSERT_TRUE(shell->lightLevel() < 20);  // the darkest seen: closed
  TEST_ASSERT_TRUE(ppu.hueDrift() >= 16);       // and the colours drifted round
  for (int i = 0; i < 30; ++i) shell->light((bright + dark) / 2, now), frame();
  TEST_ASSERT_TRUE(shell->lightLevel() > 100 && shell->lightLevel() < 160);
  shell->light(4095 - 4000, now), frame();  // a torch: a roll
  frames(4);
  TEST_ASSERT_TRUE(band.rolling());
  // the mix through the wheel: hard drives it louder, washed out darker
  int16_t buf[cellphone::Band::BLOCK];
  auto loudness = [&](uint8_t c) {
    band.setContrast(c);
    long sum = 0;
    for (int i = 0; i < 400; ++i) {
      band.render(buf, cellphone::Band::BLOCK);
      for (int16_t v : buf) sum += v < 0 ? -v : v;
    }
    return sum;
  };
  for (int t = 0; t < groove::ROLE_COUNT; ++t) groove::demoPattern(groove::Role(t), band.sim.tracks[t].pattern);
  const long mid = loudness(2), hard = loudness(4);
  TEST_ASSERT_TRUE(hard > mid);
  band.setContrast(2);
  TEST_ASSERT_EQUAL(0, wrongFrames);
}

void test_antenna_bends_like_a_theremin() {
  start();
  using mc::chip::T_BEND;
  int16_t buf[cellphone::Band::BLOCK];
  auto blocks = [&](int n) {
    for (int i = 0; i < n; ++i) band.render(buf, cellphone::Band::BLOCK);
  };
  shell->antenna(0.0f);
  blocks(20);
  TEST_ASSERT_EQUAL_FLOAT(0.0f, band.macroOffset(groove::CHORDS, T_BEND));
  // at home: a hand at the wire bends the whole band up an octave, gliding there
  band.focus(-1);
  shell->antenna(1.0f);
  blocks(1);
  const float early = band.macroOffset(groove::MELODY, T_BEND);
  TEST_ASSERT_TRUE(early > 0.5f && early < 11.0f);
  blocks(40);
  for (int t : {groove::BASS, groove::CHORDS, groove::MELODY, groove::ARPS}) TEST_ASSERT_FLOAT_WITHIN(0.1f, 12.0f, band.macroOffset(t, T_BEND));
  TEST_ASSERT_EQUAL(255, shell->antennaLevel());
  // in an app, its own effect, on its track alone: the arcade's torch shimmers, nothing bends
  band.focus(groove::CHORDS);
  blocks(2);
  TEST_ASSERT_EQUAL_FLOAT(0.0f, band.macroOffset(groove::CHORDS, T_BEND));
  TEST_ASSERT_TRUE(band.macroOffset(groove::CHORDS, mc::chip::T_MOTION) > 0.5f);
  TEST_ASSERT_EQUAL_FLOAT(0.0f, band.macroOffset(groove::MELODY, T_BEND));
  // the lab's machine charges up: the kit's pitch rises
  band.focus(groove::DRUMS);
  blocks(2);
  TEST_ASSERT_TRUE(band.macroOffset(groove::DRUMS, mc::chip::RHYTHM_TARGET + mc::chip::RP_PITCH) > 5.0f);
  // the jets' afterburner bends their arps a fifth
  band.focus(groove::ARPS);
  blocks(2);
  TEST_ASSERT_FLOAT_WITHIN(0.1f, 7.0f, band.macroOffset(groove::ARPS, T_BEND));
  shell->antenna(0.0f);
  blocks(60);
  TEST_ASSERT_EQUAL_FLOAT(0.0f, band.macroOffset(groove::ARPS, T_BEND));
  band.focus(-1);
  // the phone's DTMF line follows: an octave up halves the period (autocorrelation), at any TONE
  auto period = [](uint8_t tone, float semis) {
    cellphone::Keytone k(32000.0f);
    k.setKnobs(tone, 0, 0, 255);
    k.setBend(semis);
    k.noteOn(45, 100);
    static float x[8192];
    int16_t b[64];
    for (int i = 0; i < 128; ++i) {
      k.render(b, 64);
      for (int j = 0; j < 64; ++j) x[i * 64 + j] = b[j];
    }
    int best = 0;
    double most = -1e30;
    for (int lag = 16; lag < 800; ++lag) {
      double a = 0;
      for (int i = 2000; i < 6000; ++i) a += double(x[i]) * x[i + lag];
      if (a > most) most = a, best = lag;
    }
    return best;
  };
  for (uint8_t tone : {uint8_t(128), uint8_t(255)}) {
    const int flat = period(tone, 0), up = period(tone, 12);
    TEST_ASSERT_INT_WITHIN(3, 291, flat);  // A2's 110 Hz: the body on the note
    TEST_ASSERT_INT_WITHIN(2, flat / 2, up);
  }
}

void test_band_plays_in_time() {
  band.sim = groove::freshSim();
  for (int t = 0; t < groove::ROLE_COUNT; ++t) TEST_ASSERT_EQUAL(0, band.sim.tracks[t].pattern[0]);  // a new SIM is silent
  for (int t = 0; t < groove::ROLE_COUNT; ++t) groove::demoPattern(groove::Role(t), band.sim.tracks[t].pattern);
  band.sim.settings.bpm = 120;
  band.begin();
  const uint8_t modemHits = band.hits(groove::NOISE);
  int16_t buf[cellphone::Band::BLOCK];
  for (int i = 0; i < 500; ++i) band.render(buf, cellphone::Band::BLOCK);  // 1 s: 8 sixteenths at 120
  TEST_ASSERT_EQUAL(8, band.step());
  TEST_ASSERT_TRUE(band.hits(groove::DRUMS) > 0);
  TEST_ASSERT_TRUE(band.mixPeak() > 0 || band.peak(groove::BASS) > 0);
  TEST_ASSERT_EQUAL(modemHits, band.hits(groove::NOISE));  // the modem starts muted
}

// Each app's glass breaks its own way: the lab's into a stutter tuned to repeat hard, and its
// machine melts down with it (its crack macro on its own voice).
void test_each_app_breaks_its_own_way() {
  start();
  tap(cardX(2), cardY(2));
  frames(10);
  TEST_ASSERT_EQUAL(groove::DRUMS, shell->screen());
  hold(70, 28, 25);  // the flasks' shelf, left
  TEST_ASSERT_EQUAL(1, shell->cracks());
  TEST_ASSERT_EQUAL(1, band.glitch.slot[Glitch::STUTTER].on);
  TEST_ASSERT_EQUAL(160, band.glitch.slot[Glitch::STUTTER].x);
  int16_t buf[cellphone::Band::BLOCK];
  for (int i = 0; i < 40; ++i) band.render(buf, cellphone::Band::BLOCK);
  TEST_ASSERT_TRUE(band.macroOffset(groove::DRUMS, mc::chip::RHYTHM_TARGET + mc::chip::RP_CRUSH) > 0.1f);
  hold(130, 28, 25);  // the right: the lab's ring modulator, not the home screen's low-pass
  TEST_ASSERT_EQUAL(1, band.glitch.slot[Glitch::RING].on);
  TEST_ASSERT_EQUAL(0, band.glitch.slot[Glitch::FILTER].on);
  tap(120, 39 * 8 + 4);  // FIX
  for (int i = 0; i < 80; ++i) band.render(buf, cellphone::Band::BLOCK);
  TEST_ASSERT_EQUAL_FLOAT(0.0f, band.macroOffset(groove::DRUMS, mc::chip::RHYTHM_TARGET + mc::chip::RP_CRUSH));
}

void test_glitch_effects() {
  static Glitch g;
  int16_t buf[4000];
  // stutter: the first slice caught, then repeated
  g.clear();
  g.slot[0].on = 1, g.slot[0].x = 128, g.slot[0].y = 255;  // one sixteenth of 1000 samples, all wet
  for (int i = 0; i < 4000; ++i) buf[i] = int16_t(i);
  g.process(buf, 4000, 1000, 32000);
  TEST_ASSERT_EQUAL(999, buf[999]);   // the slice caught as it plays (x 128: a whole sixteenth)
  TEST_ASSERT_EQUAL(500, buf[1500]);  // then repeated
  TEST_ASSERT_EQUAL(buf[2000 + 7], buf[3000 + 7]);
  // crush: fewer bits
  g.clear();
  g.slot[1].on = 1, g.slot[1].x = 255, g.slot[1].y = 0;  // 4 bits, nothing held
  for (int i = 0; i < 100; ++i) buf[i] = int16_t(i * 300 - 15000);
  g.process(buf, 100, 1000, 32000);
  for (int i = 0; i < 100; ++i) TEST_ASSERT_EQUAL(0, buf[i] & 0x0FFF);
  // filter: a low cutoff takes the top off a fast square
  g.clear();
  g.slot[2].on = 1, g.slot[2].x = 0, g.slot[2].y = 0;
  for (int i = 0; i < 4000; ++i) buf[i] = int16_t((i / 4) % 2 ? 10000 : -10000);  // 4 kHz
  g.process(buf, 4000, 1000, 32000);
  int peak = 0;
  for (int i = 2000; i < 4000; ++i) peak = buf[i] > peak ? buf[i] : peak;
  TEST_ASSERT_TRUE(peak < 1000);
  // ring: a slow carrier all wet takes a steady signal through zero and back
  g.clear();
  g.slot[Glitch::RING].on = 1, g.slot[Glitch::RING].x = 0, g.slot[Glitch::RING].y = 255;  // 30 Hz
  for (int i = 0; i < 4000; ++i) buf[i] = 10000;
  g.process(buf, 4000, 1000, 32000);
  int lo = 32767, hi = -32768;
  for (int i = 0; i < 4000; ++i) lo = buf[i] < lo ? buf[i] : lo, hi = buf[i] > hi ? buf[i] : hi;
  TEST_ASSERT_TRUE(lo < -9000 && hi > 9000);
  // warble: a steady tone comes out late and wavering, never louder
  g.clear();
  g.slot[Glitch::WARBLE].on = 1, g.slot[Glitch::WARBLE].x = 255, g.slot[Glitch::WARBLE].y = 255;
  for (int i = 0; i < 4000; ++i) buf[i] = int16_t(8000 * std::sin(i * 0.05));
  g.process(buf, 4000, 1000, 32000);
  TEST_ASSERT_EQUAL(0, buf[0]);  // delayed: the tape had nothing on it yet
  peak = 0;
  for (int i = 1000; i < 4000; ++i) peak = std::abs(buf[i]) > peak ? std::abs(buf[i]) : peak;
  TEST_ASSERT_TRUE(peak > 6000 && peak <= 8100);
}

}  // namespace

void setUp() {}
void tearDown() {}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_opens_an_app_and_comes_back);
  RUN_TEST(test_start_screen_is_silent_until_pushed);
  RUN_TEST(test_hold_breaks_the_screen_and_fix_mends_it);
  RUN_TEST(test_untouched_apps_fade_and_close);
  RUN_TEST(test_mixer_sets_levels);
  RUN_TEST(test_jets_squadron_is_the_arp);
  RUN_TEST(test_lab_machine_plays_the_drums);
  RUN_TEST(test_options_change_the_groove_and_keep_sims);
  RUN_TEST(test_phone_dials_a_bassline);
  RUN_TEST(test_power_switches_the_phone_off);
  RUN_TEST(test_arcade_digs_for_chords);
  RUN_TEST(test_office_processes_paper);
  RUN_TEST(test_dance_rewards_skill);
  RUN_TEST(test_modem_dials_the_bbs);
  RUN_TEST(test_options_from_the_status_bar);
  RUN_TEST(test_incoming_call);
  RUN_TEST(test_light_and_contrast_play_the_mix);
  RUN_TEST(test_antenna_bends_like_a_theremin);
  RUN_TEST(test_band_plays_in_time);
  RUN_TEST(test_each_app_breaks_its_own_way);
  RUN_TEST(test_glitch_effects);
  return UNITY_END();
}
