// vox-cell's instrument on the computer: a tap plants and sounds, a drag paints, the heaviest notes
// get the twelve voices, a note that goes leaves its voice free once faded.
#include <unity.h>

#include <cmath>
#include <cstring>

#include "../../src/engine.h"
#include "../../src/instrument.h"
#include "../../src/rings.h"

using namespace voxcell;
using namespace voxcell::instrument;
using Inst = Instrument<480>;

void setUp() {}
void tearDown() {}

static int alive(const Inst& in) {
  int n = 0;
  for (int i = 0; i < CELLS; ++i) n += in.life.state[i] ? 1 : 0;
  return n;
}
static int sounding(const Inst& in) {
  int n = 0;
  for (int v = 0; v < VOICES; ++v) n += in.voices()[v].note >= 0 && in.voices()[v].level > 0 ? 1 : 0;
  return n;
}

void test_a_tap_plants_and_sounds_at_once() {
  static Inst in;
  in.begin(1, 0);  // an empty field
  TEST_ASSERT_EQUAL_INT(0, sounding(in));
  Finger f{0, 100, 300, 30};  // row 15
  in.update(&f, 1, 1000);
  TEST_ASSERT_TRUE(in.update(nullptr, 0, 1100));  // let go within the tap time
  TEST_ASSERT_TRUE(alive(in) >= 5 && alive(in) <= 7);
  TEST_ASSERT_EQUAL_INT(1, sounding(in));
  const Target* t = in.voices();
  for (int v = 0; v < VOICES; ++v)
    if (t[v].note >= 0) {
      TEST_ASSERT_EQUAL_INT(1, t[v].note % BANDS);  // rows 12-17 are the second band from the bottom
      TEST_ASSERT_TRUE(t[v].pan < 0);               // the left side
      TEST_ASSERT_TRUE(t[v].tau < 0.2f);            // a touch glides fast
    }
}

void test_a_drag_paints_its_path_in_one_colour() {
  static Inst in;
  in.begin(1, 0);
  for (int k = 0; k <= 10; ++k) {
    Finger f{0, static_cast<int16_t>(20 + 40 * k), 250, 30};
    in.update(&f, 1, 1000 + 20 * k);
  }
  in.update(nullptr, 0, 1300);
  TEST_ASSERT_TRUE(alive(in) >= 10);
  uint8_t colour = 0;
  for (int i = 0; i < CELLS; ++i)
    if (in.life.state[i]) {
      if (!colour) colour = in.life.state[i];
      TEST_ASSERT_EQUAL_UINT8(colour, in.life.state[i]);
    }
  TEST_ASSERT_TRUE(in.sparkle > 0);
}

void test_the_heaviest_notes_get_the_twelve_voices() {
  static Inst in;
  in.begin(7, 40);  // a dense soup: all 20 notes alive
  TEST_ASSERT_EQUAL_INT(VOICES, sounding(in));
  bool seen[Inst::NOTES] = {};
  for (int v = 0; v < VOICES; ++v) {
    const int n = in.voices()[v].note;
    TEST_ASSERT_FALSE(seen[n]);  // no note twice
    seen[n] = true;
    TEST_ASSERT_TRUE(in.voices()[v].level > 0 && in.voices()[v].level <= 1);
  }
}

void test_a_gone_note_frees_its_voice_after_fading() {
  static Inst in;
  in.begin(1, 0);
  Finger f{0, 240, 60, 30};
  in.update(&f, 1, 1000);
  in.update(nullptr, 0, 1100);
  int voice = -1;
  for (int v = 0; v < VOICES; ++v)
    if (in.voices()[v].note >= 0) voice = v;
  TEST_ASSERT_TRUE(voice >= 0);
  std::memset(in.life.state, 0, sizeof(in.life.state));  // the field cleared
  in.update(nullptr, 0, 2000);                            // a generation: fading
  TEST_ASSERT_EQUAL_FLOAT(0, in.voices()[voice].level);
  TEST_ASSERT_TRUE(in.voices()[voice].note >= 0);  // still its note while it fades
  for (uint32_t t = 2900; t < 6000; t += 900) in.update(nullptr, 0, t);
  TEST_ASSERT_EQUAL_INT(-1, in.voices()[voice].note);
}

void test_the_engine_plays_the_targets() {
  static Inst in;
  static Engine engine;
  in.begin(7, 25);
  engine.begin();
  engine.set(in.voices());
  float buf[64 * 2];
  float peak = 0;
  for (int b = 0; b < 48000 / 64; ++b) {
    engine.render(buf, 64);
    for (float v : buf) {
      TEST_ASSERT_FALSE(std::isnan(v));
      peak = std::fmax(peak, std::fabs(v));
    }
  }
  TEST_ASSERT_TRUE(peak > 0.05f && peak < 3.0f);
}

// a hand of fingers, each at its place, played for `ms` in 20 ms loops from `t`
static uint32_t hand(Inst& in, uint32_t t, uint32_t ms, int n, const int (*xy)[2], int dx = 0, int dy = 0) {
  for (uint32_t e = 0; e <= ms; e += 20) {
    Finger f[5];
    for (int i = 0; i < n; ++i)
      f[i] = {static_cast<uint8_t>(i), static_cast<int16_t>(xy[i][0] + dx * static_cast<int>(e) / static_cast<int>(ms ? ms : 1)),
              static_cast<int16_t>(xy[i][1] + dy * static_cast<int>(e) / static_cast<int>(ms ? ms : 1)), 30};
    in.update(f, n, t + e);
  }
  in.update(nullptr, 0, t + ms + 20);
  return t + ms + 40;
}

void test_a_double_tap_launches_a_glider() {
  static Inst in;
  in.begin(1, 0);
  const int at[1][2] = {{100, 100}};
  uint32_t t = hand(in, 1000, 60, 1, at);
  hand(in, t + 100, 60, 1, at);
  TEST_ASSERT_EQUAL_INT(5, alive(in));
  const int before = alive(in);
  for (int g = 0; g < 8; ++g) in.update(nullptr, 0, 2000 + 900 * g);
  TEST_ASSERT_EQUAL_INT(before, alive(in));  // a glider keeps its five cells as it walks
}

// a loose double tap as fingers make it: the second a little apart, a little slow, sliding a little
void test_a_loose_double_tap_still_launches_a_glider() {
  static Inst in;
  in.begin(1, 0);
  const int first[1][2] = {{100, 100}}, second[1][2] = {{140, 130}};
  uint32_t t = hand(in, 1000, 120, 1, first);
  const int seen = in.didVersion;
  hand(in, t + 380, 200, 1, second, 15, 0);
  TEST_ASSERT_EQUAL_INT(seen + 1, in.didVersion);
  TEST_ASSERT_EQUAL_INT(static_cast<int>(instrument::Did::Glider), static_cast<int>(in.did));
  TEST_ASSERT_EQUAL_INT(140, in.didX);
}

void test_a_hold_keeps_cells_alive_and_swells_its_note() {
  static Inst in;
  in.begin(1, 0);
  const int at[1][2] = {{240, 240}};
  // held for four generations: its plus survives them
  for (uint32_t e = 0; e <= 4000; e += 20) {
    Finger f{0, 240, 240, static_cast<uint16_t>(e < 1000 ? 30 : 75)};  // pressed harder after a second
    in.update(&f, 1, 1000 + e);
  }
  (void)at;
  TEST_ASSERT_TRUE(alive(in) >= 5);
  float most = 0;
  for (int v = 0; v < VOICES; ++v) most = std::fmax(most, in.voices()[v].cutoff);
  TEST_ASSERT_TRUE(most > 0.8f);  // pressed: open
}

void test_a_pinch_sets_the_rate_and_a_turn_the_key() {
  static Inst in;
  in.begin(1, 10);
  const int two[2][2] = {{200, 240}, {280, 240}};
  // apart to twice the span: half as fast
  for (uint32_t e = 0; e <= 400; e += 20) {
    const int w = 40 + static_cast<int>(e) / 10;
    Finger f[2] = {{0, static_cast<int16_t>(240 - w), 240, 30}, {1, static_cast<int16_t>(240 + w), 240, 30}};
    in.update(f, 2, 1000 + e);
  }
  in.update(nullptr, 0, 1500);
  TEST_ASSERT_UINT32_WITHIN(60, 1800, in.generationMs);
  // a turn of 30 degrees: a fifth up
  const float r = 80;
  for (int a = 0; a <= 30; a += 2) {
    const float rad = a / 57.2957795f;
    Finger f[2] = {{0, static_cast<int16_t>(240 - r * std::cos(rad)), static_cast<int16_t>(240 - r * std::sin(rad)), 30},
                   {1, static_cast<int16_t>(240 + r * std::cos(rad)), static_cast<int16_t>(240 + r * std::sin(rad)), 30}};
    in.update(f, 2, 2000 + 20 * a);
  }
  in.update(nullptr, 0, 3000);
  TEST_ASSERT_EQUAL_INT(7, in.key);
  (void)two;
}

void test_three_fingers_swiped_exhale_the_field() {
  static Inst in;
  in.begin(3, 30);
  const int three[3][2] = {{150, 200}, {240, 180}, {330, 200}};
  uint32_t t = hand(in, 1000, 300, 3, three, 0, 150);
  TEST_ASSERT_TRUE(alive(in) > 0);
  for (int g = 0; g < 8; ++g) in.update(nullptr, 0, t + 900 * (g + 1));
  TEST_ASSERT_EQUAL_INT(0, alive(in));
}

// two swipes close together: every cell gone at once, the swipe's way kept for the screen
void test_two_swipes_clear_the_field() {
  static Inst in;
  in.begin(3, 30);
  const int three[3][2] = {{150, 200}, {240, 180}, {330, 200}};
  uint32_t t = hand(in, 1000, 300, 3, three, 150, 0);
  TEST_ASSERT_EQUAL_INT(static_cast<int>(instrument::Did::Exhale), static_cast<int>(in.did));
  TEST_ASSERT_TRUE(in.didDX > 80 && std::abs(in.didDY) < 20);
  TEST_ASSERT_TRUE(alive(in) > 0);
  hand(in, t + 200, 300, 3, three, -150, 0);
  TEST_ASSERT_EQUAL_INT(static_cast<int>(instrument::Did::Clear), static_cast<int>(in.did));
  TEST_ASSERT_EQUAL_INT(0, alive(in));
}

// a pinch bends every pitch with its span, and springs back past rest and home once it lets go
void test_a_pinch_bends_and_springs_back() {
  static Inst in;
  in.begin(1, 10);
  for (uint32_t e = 0; e <= 400; e += 20) {
    const int w = 40 + static_cast<int>(e) / 10;
    Finger f[2] = {{0, static_cast<int16_t>(240 - w), 240, 30}, {1, static_cast<int16_t>(240 + w), 240, 30}};
    in.update(f, 2, 1000 + e);
  }
  TEST_ASSERT_FLOAT_WITHIN(0.3f, 2.0f, in.bend);  // twice the span: two semitones
  float least = 0;
  for (uint32_t e = 20; e <= 2000; e += 20) in.update(nullptr, 0, 1400 + e), least = std::fmin(least, in.bend);
  TEST_ASSERT_TRUE(least < -0.1f);  // past rest: elastic
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 0.0f, in.bend);
}

// a fast drag hurries the generations, which slow back once it stops
void test_a_drag_hurries_the_pulse() {
  static Inst in;
  in.begin(1, 10);
  for (uint32_t e = 0; e <= 400; e += 20) {
    Finger f{0, static_cast<int16_t>(60 + e), 240, 30};
    in.update(&f, 1, 1000 + e);
  }
  TEST_ASSERT_TRUE(in.period() < in.generationMs * 3 / 4);
  for (uint32_t e = 20; e <= 6000; e += 20) in.update(nullptr, 0, 1400 + e);
  TEST_ASSERT_UINT32_WITHIN(5, in.generationMs, in.period());
}

void test_a_palm_held_freezes_the_field() {
  static Inst in;
  in.begin(3, 30);
  const int five[5][2] = {{100, 300}, {170, 220}, {240, 200}, {310, 220}, {380, 300}};
  hand(in, 1000, 2200, 5, five);
  TEST_ASSERT_TRUE(in.frozen);
  uint8_t snap[CELLS];
  std::memcpy(snap, in.life.state, sizeof(snap));
  for (int g = 0; g < 4; ++g) in.update(nullptr, 0, 4000 + 900 * g);
  TEST_ASSERT_EQUAL_MEMORY(snap, in.life.state, sizeof(snap));
}

void test_a_mood_sets_the_rule_and_its_sound() {
  static Inst in;
  in.begin(3, 25);
  in.setMood(3);  // rain: Seeds, B2/S
  TEST_ASSERT_EQUAL_UINT16(1u << 2, in.life.birth);
  TEST_ASSERT_EQUAL_UINT16(0, in.life.survive);
  in.update(nullptr, 0, 1000);
  in.update(nullptr, 0, 1900);  // a generation: in Seeds nothing survives one
  for (int v = 0; v < VOICES; ++v) TEST_ASSERT_TRUE(in.voices()[v].level <= MOODS[3].level + 1e-6f);
}

void test_a_scene_comes_back_as_it_was_kept() {
  static Inst in;
  in.begin(5, 25);
  in.setMood(2), in.setScale(2);
  in.key = 5, in.generationMs = 1500;
  const Scene kept = in.snapshot();
  in.begin(9, 10);
  TEST_ASSERT_TRUE(in.load(kept));
  TEST_ASSERT_EQUAL_INT(2, in.moodIndex);
  TEST_ASSERT_EQUAL_INT(2, in.scaleIndex);
  TEST_ASSERT_EQUAL_INT(5, in.key);
  TEST_ASSERT_EQUAL_UINT32(1500, in.generationMs);
  TEST_ASSERT_EQUAL_MEMORY(kept.cells, in.life.state, sizeof(kept.cells));
}

void test_a_scale_change_keeps_each_cell_in_the_scale() {
  static Inst in;
  in.begin(5, 30);
  in.setScale(2);  // dorian, seven degrees
  in.setScale(0);  // back to five
  for (int i = 0; i < CELLS; ++i) TEST_ASSERT_TRUE(in.life.state[i] <= 5);
}

using R = rings::Rings<480>;
static int ringStep(R& r, const Finger* f, int n, uint32_t now, rings::Pick& p) {
  Finger out[5];
  return r.update(f, n, now, out, p);
}

void test_a_corner_held_opens_its_ring_and_a_lift_picks() {
  static R r;
  rings::Pick p;
  Finger f{0, 20, 20, 30};
  TEST_ASSERT_EQUAL_INT(0, ringStep(r, &f, 1, 0, p));  // kept from the field
  ringStep(r, &f, 1, 500, p);
  TEST_ASSERT_TRUE(r.open() == rings::Corner::None);
  ringStep(r, &f, 1, 1000, p);
  TEST_ASSERT_TRUE(r.open() == rings::Corner::Voice);
  const rings::Item it = r.items()[rings::VOICE_RAYS + 3];  // the fourth mood
  Finger on{0, it.x, it.y, 30};
  ringStep(r, &on, 1, 1100, p);
  ringStep(r, nullptr, 0, 1200, p);
  TEST_ASSERT_TRUE(p.corner == rings::Corner::Voice);
  TEST_ASSERT_EQUAL_INT(rings::VOICE_RAYS + 3, p.index);
  TEST_ASSERT_TRUE(r.open() == rings::Corner::None);
}

void test_a_quick_corner_touch_reaches_the_field_as_a_tap() {
  static R r;
  static Inst in;
  in.begin(1, 0);
  rings::Pick p;
  Finger f{0, 460, 20, 30}, out[5];
  int n = r.update(&f, 1, 1000, out, p);
  in.update(out, n, 1000);
  n = r.update(nullptr, 0, 1100, out, p);  // lifted: the field gets the touch now
  TEST_ASSERT_EQUAL_INT(1, n);
  in.update(out, n, 1100);
  n = r.update(nullptr, 0, 1120, out, p);
  in.update(out, n, 1120);
  TEST_ASSERT_TRUE(alive(in) >= 5);
}

void test_resting_on_a_scene_slot_keeps_the_field_there() {
  static R r;
  rings::Pick p;
  Finger f{0, 470, 470, 30};
  ringStep(r, &f, 1, 0, p);
  ringStep(r, &f, 1, 1000, p);
  TEST_ASSERT_TRUE(r.open() == rings::Corner::Scenes);
  const rings::Item it = r.items()[5];
  Finger on{0, it.x, it.y, 30};
  for (uint32_t t = 1100; t < 2800; t += 50) ringStep(r, &on, 1, t, p);
  ringStep(r, nullptr, 0, 2900, p);
  TEST_ASSERT_TRUE(p.keep);
  TEST_ASSERT_EQUAL_INT(5, p.index);
}


// a generation from `in` (with no fingers), its events
static Events generationOf(Inst& in, uint32_t& now) {
  now += in.generationMs;
  in.update(nullptr, 0, now);
  return in.takeEvents();
}

void test_births_ring_as_grains_eight_at_most() {
  static Inst in;
  in.begin(7, 30);  // a busy soup: many births
  uint32_t now = 0;
  in.update(nullptr, 0, now);
  int most = 0, total = 0;
  for (int g = 0; g < 12; ++g) {
    const int before = in.generations;
    const Events e = generationOf(in, now);
    TEST_ASSERT_EQUAL_INT(before + 1, in.generations);
    TEST_ASSERT_TRUE(e.grains <= MAX_GRAINS);
    most = e.grains > most ? e.grains : most, total += e.grains;
    for (int k = 0; k < e.grains; ++k) {
      const Grain& gr = e.grain[k];
      TEST_ASSERT_TRUE(gr.delayMs <= in.generationMs * 2 / 3);
      TEST_ASSERT_TRUE(gr.level > 0 && gr.level <= in.mood().grain);
      TEST_ASSERT_TRUE(gr.pan >= -1 && gr.pan <= 1);
      // an octave over a pad note: a degree of the scale over the root
      const int pc = (static_cast<int>(gr.pitch) - in.root - in.key + 120) % 12;
      bool inScale = false;
      for (int d = 0; d < in.scale.count; ++d) inScale |= in.scale.steps[d] == pc;
      TEST_ASSERT_TRUE(inScale);
      TEST_ASSERT_TRUE(gr.pitch >= in.root + 12 && gr.pitch < in.root + 12 * (BANDS + 1) + 12);
    }
  }
  TEST_ASSERT_EQUAL_INT(MAX_GRAINS, most);  // a busy field fills a generation
  TEST_ASSERT_TRUE(total > 30);
  TEST_ASSERT_EQUAL_INT(0, in.takeEvents().grains);  // taken: cleared
}

void test_the_breath_thumps_on_its_first_generation_when_busy() {
  static Inst in;
  in.begin(7, 30);
  uint32_t now = 0;
  in.update(nullptr, 0, now);
  int thumps = 0;
  for (int g = 0; g < 3 * Inst::BREATH; ++g) {
    const int gen = in.generations;
    const Events e = generationOf(in, now);
    if (e.pulse > 0) {
      ++thumps;
      TEST_ASSERT_EQUAL_INT(0, gen % Inst::BREATH);
      TEST_ASSERT_TRUE(e.pulse <= in.mood().pulse);
      TEST_ASSERT_EQUAL_FLOAT(static_cast<float>(in.root - 12 + in.key % 12), e.pulsePitch);
    }
  }
  TEST_ASSERT_EQUAL_INT(3, thumps);
  // a sparse field: silent
  in.begin(7, 0);
  Finger f{0, 240, 240, 30};
  in.update(&f, 1, 0);
  in.update(nullptr, 0, 100);
  now = 100;
  for (int g = 0; g < 2 * Inst::BREATH; ++g) TEST_ASSERT_EQUAL_FLOAT(0, generationOf(in, now).pulse);
}

void test_a_midi_note_plants_its_colour_in_its_register() {
  static Inst in;
  in.begin(1, 0);
  in.update(nullptr, 0, 0);
  // A3 (57): the root is D2 (38), so a fifth (degree 3 of pentatonic minor) in the second band
  in.noteIn(57, 100);
  int n = 0;
  for (int i = 0; i < CELLS; ++i)
    if (in.life.state[i]) {
      ++n;
      TEST_ASSERT_EQUAL_INT(1 + 3, in.life.state[i]);
      TEST_ASSERT_EQUAL_INT(1, Inst::bandOf(i / COLS));
    }
  TEST_ASSERT_TRUE(n >= 5 && n <= 7);
  TEST_ASSERT_EQUAL_INT(1, sounding(in));
  // off the scale: the nearest degree (E, 2 over the root D: the minor third F is 1 away)
  in.begin(1, 0);
  in.noteIn(40, 100);
  for (int i = 0; i < CELLS; ++i)
    if (in.life.state[i]) TEST_ASSERT_EQUAL_INT(1 + 1, in.life.state[i]);
  // far beyond the bands: the highest
  in.begin(1, 0);
  in.noteIn(120, 100);
  for (int i = 0; i < CELLS; ++i)
    if (in.life.state[i]) TEST_ASSERT_EQUAL_INT(BANDS - 1, Inst::bandOf(i / COLS));
  // a note off (velocity 0) plants nothing
  in.begin(1, 0);
  in.noteIn(57, 0);
  TEST_ASSERT_EQUAL_INT(0, alive(in));
}

void test_cc1_sets_the_rate_on_a_log_scale() {
  static Inst in;
  in.begin(1, 0);
  in.rateIn(0);
  TEST_ASSERT_EQUAL_UINT32(Inst::MAX_GENERATION_MS, in.generationMs);
  in.rateIn(127);
  TEST_ASSERT_EQUAL_UINT32(Inst::MIN_GENERATION_MS, in.generationMs);
  in.rateIn(68);
  TEST_ASSERT_TRUE(in.generationMs > 850 && in.generationMs < 950);  // near the default
}

// The cells voice (voice/vox.cells): it reads, takes the loudest targets (up to its count), the pads let those go,
// it sounds, follows a target's new pitch, and lets go what falls silent; at 0 notes the pads play alone.
void test_the_voice_takes_the_loudest_notes() {
  static Engine e;
  e = Engine{};
  const char* why = nullptr;
  TEST_ASSERT_TRUE_MESSAGE(e.begin(&why), why ? why : "");
  TEST_ASSERT_TRUE(e.hasVoice());
  e.mood(MOODS[0]);
  e.setVoiceNotes(2);
  Target t[VOICES];
  for (int v = 0; v < 4; ++v) t[v].note = static_cast<int8_t>(v), t[v].pitch = 50.0f + 4 * v, t[v].level = 0.2f + 0.2f * v;
  e.set(t);
  TEST_ASSERT_EQUAL(2, e.voiceSounding());
  TEST_ASSERT_EQUAL_UINT32(2, e.presses);
  static float buf[128];
  float peak = 0;
  for (int b = 0; b < 48000 / 64; ++b) {
    e.render(buf, 64);
    for (float v : buf) {
      TEST_ASSERT_TRUE(std::isfinite(v));
      peak = std::fabs(v) > peak ? std::fabs(v) : peak;
    }
  }
  TEST_ASSERT_TRUE(peak > 0.01f);
  TEST_ASSERT_TRUE(e.pad.voice[3].level() < 0.01f);  // the two loudest (2, 3) are the voice's: their pads faded
  TEST_ASSERT_TRUE(e.pad.voice[3].level() < e.pad.voice[0].level());
  t[3].pitch = 61;  // a new note: let go and pressed again
  e.set(t);
  TEST_ASSERT_EQUAL_UINT32(3, e.presses);
  t[2].level = 0;  // silent: let go, the next loudest taken
  e.set(t);
  TEST_ASSERT_EQUAL(2, e.voiceSounding());
  TEST_ASSERT_EQUAL_UINT32(4, e.presses);
  e.setVoiceNotes(0);
  TEST_ASSERT_EQUAL(0, e.voiceSounding());
  Engine::Macros m;
  m.grit = 0.9f, m.air = 1;
  e.macros(m);  // turns the knobs live
  for (int b = 0; b < 48000 / 64; ++b) {
    e.render(buf, 64);
    for (float v : buf) TEST_ASSERT_TRUE(std::isfinite(v));
  }
}

void test_the_shimmer_rings_on_and_falls_silent() {
  // every mood's reverb, a full generation's grains and a thump: the tail falls, never grows
  for (int m = 0; m < MOOD_COUNT; ++m) {
    static Engine e;
    e = Engine{};
    e.begin();
    e.mood(MOODS[m]);
    Events ev;
    ev.grains = MAX_GRAINS;
    for (int g = 0; g < MAX_GRAINS; ++g) ev.grain[g] = {static_cast<uint16_t>(g * 60), 62.0f + 5 * g, 1.0f, g % 2 ? 0.5f : -0.5f, grains::Kind::Glass};
    ev.pulse = 1, ev.pulsePitch = 26;
    e.ring(ev);
    static float buf[128];
    float early = 0, late = 0;
    for (int b = 0; b < 48000 * 16 / 64; ++b) {
      e.render(buf, 64);
      for (float v : buf) {
        TEST_ASSERT_TRUE(std::isfinite(v));
        const float a = std::fabs(v);
        if (b < 48000 / 64) early = a > early ? a : early;
        else if (b > 48000 * 15 / 64) late = a > late ? a : late;
      }
    }
    TEST_ASSERT_TRUE(early > 0.05f);
    TEST_ASSERT_TRUE(late < early * 0.01f);
  }
}

void test_the_grain_pool_drops_the_quietest() {
  grains::Grains<2> pool;
  pool.add(60, 0.5f, 0, grains::Kind::Bell, 0);
  pool.add(64, 0.4f, 0, grains::Kind::Bell, 0);
  pool.add(67, 0.1f, 0, grains::Kind::Bell, 0);  // quieter than both: dropped
  float buf[128] = {};
  pool.render(buf, 64);
  TEST_ASSERT_EQUAL_INT(2, pool.sounding());
  float peak = 0;
  for (float v : buf) peak = std::fabs(v) > peak ? std::fabs(v) : peak;
  TEST_ASSERT_TRUE(peak > 0.1f && peak < 1.0f);
}

void test_the_sound_ring_has_sunray_faders_that_a_crossing_finger_leaves_be() {
  static R r;
  rings::Pick p;
  Finger f{0, 20, 470, 30};
  ringStep(r, &f, 1, 0, p);
  ringStep(r, &f, 1, 1000, p);
  TEST_ASSERT_TRUE(r.open() == rings::Corner::Sound);
  TEST_ASSERT_EQUAL_INT(5, r.count());
  for (int i = 0; i < rings::FADERS; ++i) TEST_ASSERT_TRUE(r.items()[i].fader());
  TEST_ASSERT_EQUAL_STRING("speed", r.items()[static_cast<int>(rings::Sound::Speed)].label);
  TEST_ASSERT_EQUAL_STRING("midi", r.items()[static_cast<int>(rings::Sound::Midi)].label);
  const rings::Item vol = r.items()[static_cast<int>(rings::Sound::Volume)];
  const rings::Item light = r.items()[static_cast<int>(rings::Sound::Light)];
  // a point `v` of the way along a ray (0 its foot, 1 its tip), `side` pixels off it
  auto at = [](const rings::Item& it, float v, float side = 0) {
    const float a = it.a / 57.2957795f, out = rings::RAY_FROM + v * (it.h - rings::RAY_FROM);
    return Finger{0, static_cast<int16_t>(it.x + out * std::cos(a) - side * std::sin(a)),
                  static_cast<int16_t>(it.y - out * std::sin(a) - side * std::cos(a)), 30};
  };
  // crossing the volume ray on the way to the light's: untouched
  Finger cross = at(vol, 0.5f);
  ringStep(r, &cross, 1, 1050, p);
  TEST_ASSERT_EQUAL_INT(-1, p.fader);
  // resting on the light's ray 0.9 of the way out: it follows
  Finger rest = at(light, 0.9f);
  ringStep(r, &rest, 1, 1100, p);
  TEST_ASSERT_EQUAL_INT(-1, p.fader);
  ringStep(r, &rest, 1, 1300, p);
  TEST_ASSERT_EQUAL_INT(static_cast<int>(rings::Sound::Light), p.fader);
  TEST_ASSERT_FLOAT_WITHIN(0.02f, 0.9f, p.value);
  // in to its foot, a little to the side: still held, at 0
  Finger low = at(light, 0.0f, light.w / 2 + 4);
  ringStep(r, &low, 1, 1320, p);
  TEST_ASSERT_EQUAL_INT(static_cast<int>(rings::Sound::Light), p.fader);
  TEST_ASSERT_FLOAT_WITHIN(0.02f, 0.0f, p.value);
  ringStep(r, nullptr, 0, 1400, p);
  TEST_ASSERT_TRUE(p.corner == rings::Corner::Sound);
  // the buttons on the screen and clear of the rays
  ringStep(r, &f, 1, 2000, p);
  ringStep(r, &f, 1, 3000, p);
  for (int i = rings::FADERS; i < r.count(); ++i) {
    const rings::Item& b = r.items()[i];
    TEST_ASSERT_TRUE(b.x - 44 >= 0 && b.x + 44 <= 480 && b.y - 44 >= 0 && b.y + 44 <= 480);
    for (int k = 0; k < rings::FADERS; ++k) {
      float along, across;
      R::onRay(r.items()[k], b.x, b.y, along, across);
      TEST_ASSERT_TRUE(std::fabs(across) > 44 + r.items()[k].w / 2 || along > r.items()[k].h + 44);
    }
  }
}

// The voice corner: six rays down from the top left, none touching another, each on the screen with its
// icon; the moods inside their feet, clear of them; a finger resting on a ray sets it
void test_the_voice_corner_has_rays_and_moods() {
  static R r;
  rings::Pick p;
  Finger f{0, 10, 10, 30};
  ringStep(r, &f, 1, 0, p);
  ringStep(r, &f, 1, 1000, p);
  TEST_ASSERT_TRUE(r.open() == rings::Corner::Voice);
  TEST_ASSERT_EQUAL_INT(rings::VOICE_RAYS + rings::MOODS, r.count());
  for (int i = 0; i < rings::VOICE_RAYS; ++i) {
    const rings::Item& it = r.items()[i];
    TEST_ASSERT_TRUE(it.fader());
    const float a = it.a / 57.2957795f, tip = it.h + 34 + 22;
    TEST_ASSERT_TRUE(tip * std::cos(a) <= 480 && -tip * std::sin(a) <= 480);  // the icon on the screen
    if (i) {  // feet apart: the gap between neighbours wider than both slops
      const float gap = it.from * std::sin((r.items()[i - 1].a - it.a) / 57.2957795f) - it.w;
      TEST_ASSERT_TRUE(gap > 2 * 12 - it.w / 2);
    }
  }
  for (int i = rings::VOICE_RAYS; i < r.count(); ++i) {
    const rings::Item& b = r.items()[i];
    TEST_ASSERT_TRUE(b.x - b.r >= 0 && b.y - b.r >= 0);
    TEST_ASSERT_TRUE(std::sqrt(static_cast<float>(b.x * b.x + b.y * b.y)) + b.r + 8 < r.items()[0].from - 12);
  }
  TEST_ASSERT_EQUAL_STRING("life", r.items()[static_cast<int>(rings::Macro::Life)].label);
  // resting 0.75 of the way along glow's ray
  const rings::Item& g = r.items()[static_cast<int>(rings::Macro::Glow)];
  const float a = g.a / 57.2957795f, out = g.from + 0.75f * (g.h - g.from);
  Finger on{0, static_cast<int16_t>(out * std::cos(a)), static_cast<int16_t>(-out * std::sin(a)), 30};
  ringStep(r, &on, 1, 1100, p);
  ringStep(r, &on, 1, 1300, p);
  TEST_ASSERT_EQUAL_INT(static_cast<int>(rings::Macro::Glow), p.fader);
  TEST_ASSERT_FLOAT_WITHIN(0.02f, 0.75f, p.value);
}

// The living macros: a sparse field pulls nothing; a crowded, young, churning field opens bloom and grit,
// followed over a breath, never past 0..1; at life 0 the field moves nothing
void test_the_field_moves_the_macros() {
  living::Macros m;
  living::Field sparse;
  sparse.alive = 3;
  m.field(sparse, CELLS);
  for (int k = 0; k < 100; ++k) m.update(50, 5400, 0.25f * 0);
  for (int i = 0; i < living::MACROS; ++i) TEST_ASSERT_FLOAT_WITHIN(0.001f, m.set[i], m.now[i]);
  living::Field busy;
  busy.alive = 200, busy.born = 80, busy.died = 70, busy.low = 10, busy.meanAge = 1;
  m.life = 1;
  m.field(busy, CELLS);
  m.update(50, 5400, 0);
  const float first = m.now[0];
  TEST_ASSERT_TRUE(first > m.set[0] && first < m.set[0] + 0.05f);  // followed, not jumped
  for (int k = 0; k < 600; ++k) m.update(50, 5400, 0);
  TEST_ASSERT_FLOAT_WITHIN(0.01f, m.set[0] + 0.5f, m.now[0]);  // bloom: a full pull
  TEST_ASSERT_TRUE(m.now[4] > m.set[4] + 0.4f);                 // grit: churn
  TEST_ASSERT_TRUE(m.now[1] < m.set[1]);                        // air: young cells, drier
  TEST_ASSERT_TRUE(m.now[3] < m.set[3]);                        // weight: little low life
  for (float v : m.now) TEST_ASSERT_TRUE(v >= 0 && v <= 1);
  m.life = 0;
  m.update(50, 5400, 0.25f);
  for (int i = 0; i < living::MACROS; ++i) TEST_ASSERT_FLOAT_WITHIN(0.001f, m.set[i], m.now[i]);
}

// The scan line: across the field once in SWEEP generations; a birth under it strikes once (in its
// band's body), the lowest band thumps four times a sweep while it lives; off, nothing strikes
void test_the_scan_line_strikes_births_and_thumps() {
  static Inst in;
  in.begin(7, 0);
  in.setMood(0);  // garden: wood, glass, a thump
  uint32_t now = 0;
  in.update(nullptr, 0, now);
  // a block in the lowest band (still life: it lives on) and a blinker in the middle bands (births each generation)
  for (int r : {20, 21})
    for (int c : {0, 1, 12, 13}) in.life.state[r * COLS + c] = 1;  // two blocks, under columns 0 and 12
  for (int c : {10, 11, 12}) in.life.state[9 * COLS + c] = 2;
  int thumps = 0, strikes = 0, columns[COLS] = {};
  const uint32_t sweep = in.generationMs * Inst::SWEEP;
  for (now = 20; now <= 2 * sweep; now += 20) {
    in.update(nullptr, 0, now);
    const Events e = in.takeEvents();
    for (int h = 0; h < e.hits; ++h) {
      const auto& s = e.hit[h];
      if (s.body == perc::Body::Thump) ++thumps;
      else {
        ++strikes;
        TEST_ASSERT_TRUE(s.body == perc::Body::Wood);  // the middle bands' body in garden
        TEST_ASSERT_TRUE(s.cell >= 0 && in.life.state[s.cell]);
        columns[s.cell % COLS]++;
      }
      TEST_ASSERT_TRUE(s.level > 0 && s.level <= 1 && s.pan >= -1 && s.pan <= 1);
    }
  }
  TEST_ASSERT_EQUAL_INT(4, thumps);  // two sweeps: columns 0 and 12 (of 0, 6, 12, 18) have low life, the band isn't busy
  TEST_ASSERT_TRUE(strikes >= 2 && strikes <= 6);
  for (int c = 0; c < COLS; ++c) TEST_ASSERT_TRUE(columns[c] <= 2);  // once a column a sweep
  in.percussion = false;
  for (uint32_t end = now + sweep; now < end; now += 20) {
    in.update(nullptr, 0, now);
    TEST_ASSERT_EQUAL_INT(0, in.takeEvents().hits);
  }
}

// Every body struck rings, stays finite and falls silent
void test_every_body_rings_and_falls_silent() {
  for (int b = 0; b < perc::BODIES; ++b) {
    perc::Perc<2> p;
    perc::Strike s;
    s.body = static_cast<perc::Body>(b), s.pitch = 62, s.level = 1;
    p.add(s);
    static float half[128];
    float peak = 0;
    int blocks = 0;
    for (; p.sounding() && blocks < 24000 * 20 / 64; ++blocks) {
      std::memset(half, 0, sizeof(half));
      p.render(half, 64);
      for (float v : half) {
        TEST_ASSERT_TRUE(std::isfinite(v));
        peak = std::fabs(v) > peak ? std::fabs(v) : peak;
      }
    }
    TEST_ASSERT_TRUE_MESSAGE(peak > 0.05f && peak < 2.0f, "a body's peak");
    TEST_ASSERT_TRUE_MESSAGE(blocks < 24000 * 8 / 64, "a body rings under 8 s");
  }
}

void test_a_fader_sets_the_rate_as_cc1_does() {
  static Inst in;
  in.begin(1, 0);
  in.setRate(0);
  TEST_ASSERT_EQUAL_UINT32(Inst::MAX_GENERATION_MS, in.generationMs);
  in.setRate(1);
  TEST_ASSERT_EQUAL_UINT32(Inst::MIN_GENERATION_MS, in.generationMs);
  in.setRate(0.5f);
  TEST_ASSERT_EQUAL_UINT32(1000, in.generationMs);  // the middle of 250 to 4000 on a log scale
  TEST_ASSERT_FLOAT_WITHIN(0.001f, 0.5f, in.rate());
}

void test_gestures_say_what_they_did() {
  static Inst in;
  in.begin(1, 0);
  const int v = in.didVersion;
  Finger f{0, 240, 240, 30};
  in.update(&f, 1, 1000);
  in.update(nullptr, 0, 1050);
  in.update(&f, 1, 1200);
  in.update(nullptr, 0, 1250);  // a double tap
  TEST_ASSERT_TRUE(in.did == Did::Glider);
  TEST_ASSERT_TRUE(in.didVersion > v);
}

// one quick tap at (x, y) landing at t; the events it rang
static Events tapAt(Inst& in, uint32_t t, int x, int y) {
  in.takeEvents();
  Finger f{0, static_cast<int16_t>(x), static_cast<int16_t>(y), 30};
  in.update(&f, 1, t);
  Events e = in.takeEvents();
  in.update(nullptr, 0, t + 60);
  const Events lift = in.takeEvents();
  for (int h = 0; h < lift.hits && e.hits < MAX_HITS; ++h) e.hit[e.hits++] = lift.hit[h];
  return e;
}
static const perc::Strike* drumIn(const Events& e) {
  for (int h = 0; h < e.hits; ++h)
    if (e.hit[h].finger) return &e.hit[h];
  return nullptr;
}

void test_three_steady_taps_start_the_drums_and_take_back_their_seeds() {
  static Inst in;
  in.begin(1, 0);
  in.percussion = false;  // the scan line's own strikes aside
  tapAt(in, 1000, 100, 380);
  TEST_ASSERT_TRUE(alive(in) > 0);  // a seed, as ever
  tapAt(in, 1500, 300, 380);
  TEST_ASSERT_FALSE(in.drumming);
  const Events e = tapAt(in, 2010, 120, 400);  // gaps 500 and 510: a beat
  TEST_ASSERT_TRUE(in.drumming);
  TEST_ASSERT_TRUE(in.did == Did::Drums);
  TEST_ASSERT_EQUAL_INT(0, alive(in));  // both seeds taken back, the third never planted
  TEST_ASSERT_UINT32_WITHIN(5, 505, in.beatMs);
  TEST_ASSERT_UINT32_WITHIN(5, 505, in.generationMs);  // the field follows the beat
  const perc::Strike* s = drumIn(e);
  TEST_ASSERT_NOT_NULL(s);
  TEST_ASSERT_EQUAL_INT(36, s->gm);  // bottom left: the kick
}

void test_uneven_taps_stay_seeds() {
  static Inst in;
  in.begin(1, 0);
  tapAt(in, 1000, 100, 380);
  tapAt(in, 1300, 300, 380);
  tapAt(in, 1900, 300, 100);  // gaps 300 and 600
  TEST_ASSERT_FALSE(in.drumming);
  TEST_ASSERT_TRUE(alive(in) >= 10);
}

void test_a_drum_hit_blends_the_corners_by_where_it_lands() {
  static Inst in;
  in.begin(1, 0);
  in.percussion = false;
  for (int i = 0; i < 3; ++i) tapAt(in, 1000 + 400 * i, 240, 240);
  TEST_ASSERT_TRUE(in.drumming);
  uint32_t t = 1800;
  // far apart, a beat each: no part plays a character yet
  const Events kick = tapAt(in, t += 400, 10, 470), snare = tapAt(in, t += 400, 470, 470);
  const Events hat = tapAt(in, t += 400, 10, 10), body = tapAt(in, t += 400, 470, 10);
  TEST_ASSERT_EQUAL_INT(1, kick.hits);
  TEST_ASSERT_EQUAL_INT(36, kick.hit[0].gm);
  TEST_ASSERT_EQUAL_INT(38, snare.hit[0].gm);
  TEST_ASSERT_EQUAL_INT(42, hat.hit[0].gm);
  TEST_ASSERT_EQUAL_INT(0, body.hit[0].gm);  // the mood's body, tuned: its pitch goes out
  TEST_ASSERT_TRUE(kick.hit[0].pitch < 40 && kick.hit[0].shape.noise < 0.01f && kick.hit[0].shape.drop > 1);
  TEST_ASSERT_TRUE(snare.hit[0].shape.noise > 0.5f);
  TEST_ASSERT_TRUE(hat.hit[0].pitch > 85);
  // the middle: a blend of all four, pitched between
  const Events mid = tapAt(in, t += 400, 240, 240);
  const auto& m = mid.hit[0];
  TEST_ASSERT_TRUE(m.pitch > kick.hit[0].pitch && m.pitch < hat.hit[0].pitch);
  TEST_ASSERT_TRUE(m.shape.noise > 0.1f && m.shape.drop > 0.1f);
  TEST_ASSERT_EQUAL_INT(0, alive(in));  // no drum seeds
  // each corner and the middle ring and fall silent
  for (const Events* e : {&kick, &snare, &hat, &body, &mid}) {
    perc::Perc<2> p;
    p.add(e->hit[0]);
    static float half[128];
    float peak = 0;
    int blocks = 0;
    for (; p.sounding() && blocks < 24000 * 8 / 64; ++blocks) {
      std::memset(half, 0, sizeof(half));
      p.render(half, 64);
      for (float v : half) peak = std::fabs(v) > peak ? std::fabs(v) : peak;
    }
    TEST_ASSERT_TRUE(peak > 0.1f && peak < 4.0f);
    TEST_ASSERT_TRUE(blocks < 24000 * 4 / 64);
  }
}

void test_how_a_part_is_played_gives_its_role() {
  static Inst in;
  in.begin(1, 0);
  in.percussion = false;
  for (int i = 0; i < 3; ++i) tapAt(in, 1000 + 500 * i, 240, 240);  // a beat of 0.5 s
  uint32_t t = 2000;
  // slow and steady in the top right (where the mood's body sits): heavy, a kick's note
  Events slow;
  for (int i = 0; i < 5; ++i) slow = tapAt(in, t += 1000, 400, 80);
  TEST_ASSERT_EQUAL_INT(36, slow.hit[0].gm);
  const float slowDecay = slow.hit[0].shape.mode[0].decayS;
  // fast and varied in the bottom left (where the kick sits): light, a hat's note
  static const int gaps[] = {120, 180, 110, 200, 130, 170, 120};
  Events fast;
  t += 600;
  for (int g : gaps) fast = tapAt(in, t += g, 60, 420);
  TEST_ASSERT_TRUE(fast.hit[0].gm == 42 || fast.hit[0].gm == 46);
  TEST_ASSERT_TRUE(fast.hit[0].level < slow.hit[0].level);
  TEST_ASSERT_TRUE(fast.hit[0].shape.mode[0].decayS < slowDecay);
}

void test_hits_pull_the_beat_and_drumming_ends() {
  static Inst in;
  in.begin(1, 0);
  for (int i = 0; i < 3; ++i) tapAt(in, 1000 + 500 * i, 240, 240);
  TEST_ASSERT_TRUE(in.drumming);
  uint32_t t = 2000;
  for (int i = 0; i < 12; ++i) tapAt(in, t += 540, 60, 420);  // a little slower
  TEST_ASSERT_TRUE(in.beatMs > 520 && in.beatMs <= 540);
  // two bars of quiet end it
  for (uint32_t q = 0; q <= 8 * 540 + 100; q += 50) in.update(nullptr, 0, t + 100 + q);
  TEST_ASSERT_FALSE(in.drumming);
  // as does a drag
  for (int i = 0; i < 3; ++i) tapAt(in, 20000 + 500 * i, 240, 240);
  TEST_ASSERT_TRUE(in.drumming);
  const int at[1][2] = {{100, 100}};
  hand(in, 21500, 300, 1, at, 120, 0);
  TEST_ASSERT_FALSE(in.drumming);
  TEST_ASSERT_TRUE(alive(in) > 0);  // the drag drew
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_a_tap_plants_and_sounds_at_once);
  RUN_TEST(test_a_drag_paints_its_path_in_one_colour);
  RUN_TEST(test_the_heaviest_notes_get_the_twelve_voices);
  RUN_TEST(test_a_gone_note_frees_its_voice_after_fading);
  RUN_TEST(test_the_engine_plays_the_targets);
  RUN_TEST(test_a_double_tap_launches_a_glider);
  RUN_TEST(test_a_loose_double_tap_still_launches_a_glider);
  RUN_TEST(test_a_hold_keeps_cells_alive_and_swells_its_note);
  RUN_TEST(test_a_pinch_sets_the_rate_and_a_turn_the_key);
  RUN_TEST(test_three_fingers_swiped_exhale_the_field);
  RUN_TEST(test_two_swipes_clear_the_field);
  RUN_TEST(test_a_pinch_bends_and_springs_back);
  RUN_TEST(test_a_drag_hurries_the_pulse);
  RUN_TEST(test_a_palm_held_freezes_the_field);
  RUN_TEST(test_a_mood_sets_the_rule_and_its_sound);
  RUN_TEST(test_a_scene_comes_back_as_it_was_kept);
  RUN_TEST(test_a_scale_change_keeps_each_cell_in_the_scale);
  RUN_TEST(test_a_corner_held_opens_its_ring_and_a_lift_picks);
  RUN_TEST(test_a_quick_corner_touch_reaches_the_field_as_a_tap);
  RUN_TEST(test_resting_on_a_scene_slot_keeps_the_field_there);
  RUN_TEST(test_births_ring_as_grains_eight_at_most);
  RUN_TEST(test_the_breath_thumps_on_its_first_generation_when_busy);
  RUN_TEST(test_a_midi_note_plants_its_colour_in_its_register);
  RUN_TEST(test_cc1_sets_the_rate_on_a_log_scale);
  RUN_TEST(test_the_shimmer_rings_on_and_falls_silent);
  RUN_TEST(test_the_grain_pool_drops_the_quietest);
  RUN_TEST(test_the_sound_ring_has_sunray_faders_that_a_crossing_finger_leaves_be);
  RUN_TEST(test_a_fader_sets_the_rate_as_cc1_does);
  RUN_TEST(test_gestures_say_what_they_did);
  RUN_TEST(test_the_voice_takes_the_loudest_notes);
  RUN_TEST(test_the_voice_corner_has_rays_and_moods);
  RUN_TEST(test_the_field_moves_the_macros);
  RUN_TEST(test_the_scan_line_strikes_births_and_thumps);
  RUN_TEST(test_every_body_rings_and_falls_silent);
  RUN_TEST(test_three_steady_taps_start_the_drums_and_take_back_their_seeds);
  RUN_TEST(test_uneven_taps_stay_seeds);
  RUN_TEST(test_a_drum_hit_blends_the_corners_by_where_it_lands);
  RUN_TEST(test_how_a_part_is_played_gives_its_role);
  RUN_TEST(test_hits_pull_the_beat_and_drumming_ends);
  return UNITY_END();
}
