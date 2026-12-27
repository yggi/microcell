// vox-cell's instrument on the computer: a tap plants and sounds, a drag paints, the heaviest notes
// get the twelve voices, a note that goes leaves its voice free once faded.
#include <unity.h>

#include <algorithm>
#include <cmath>
#include <cstring>

#include "../../src/engine.h"
#include <microcell/screen/dream.h>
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

// The melody's level glides the pads (and the voice and grains) down
void test_the_melody_level_quiets_the_field() {
  static Inst in;
  static Engine engine;
  in.begin(7, 25);
  engine.begin();
  engine.set(in.voices());
  float buf[64 * 2];
  const auto peak = [&](int blocks) {
    float p = 0;
    for (int b = 0; b < blocks; ++b) {
      engine.render(buf, 64);
      for (float v : buf) p = std::fmax(p, std::fabs(v));
    }
    return p;
  };
  const float full = peak(48000 / 64);
  engine.melody = 0;
  peak(48000 / 64 / 4);  // glided down, the reverb's tail let go
  peak(48000 / 64 * 3);
  TEST_ASSERT_TRUE(full > 0.05f);
  TEST_ASSERT_TRUE(peak(48000 / 64 / 2) < full * 0.01f);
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

// A quick tap is a soundcheck: nothing as it lands, its place's drum and note as it lifts, nothing planted; a touch
// lifted later (but before a hold) sounds nothing
void test_a_quick_tap_sounds_its_place_and_plants_nothing() {
  static Inst in;
  in.begin(1, 0);  // an empty field
  in.percussion = false;
  Finger f{0, 100, 300, 30};
  in.update(&f, 1, 1000);
  TEST_ASSERT_EQUAL_INT(0, in.takeEvents().hits);  // landing: nothing yet
  in.update(&f, 1, 1060);
  in.update(nullptr, 0, 1100);  // let go within QUICK_MS
  const Events e = in.takeEvents();
  TEST_ASSERT_EQUAL_INT(1, e.hits);
  TEST_ASSERT_TRUE(e.hit[0].finger);
  TEST_ASSERT_EQUAL_INT(1, e.grains);  // and its note
  TEST_ASSERT_TRUE(in.did == Did::Check);
  TEST_ASSERT_EQUAL_INT(0, alive(in));
  TEST_ASSERT_EQUAL_INT(0, sounding(in));
  // the place's note: an empty column walks the scale left to right; its band the register
  const int deg = (100 / Inst::CELL) * in.scale.count / COLS;
  TEST_ASSERT_FLOAT_WITHIN(0.01f, in.pitchOf(deg * BANDS + Inst::bandOf(300 / Inst::CELL)) + 12, e.grain[0].pitch);
  // a slow touch: lifted at 250 ms, nothing
  in.update(&f, 1, 2000);
  in.update(&f, 1, 2250);
  in.update(nullptr, 0, 2260);
  TEST_ASSERT_EQUAL_INT(0, in.takeEvents().hits);
  TEST_ASSERT_EQUAL_INT(1, in.rhythm.model().taps);  // (only the quick one counted)
}

// A finger that holds at (x0, y) for `hold` ms, then drags to x1 in 10 steps of 20 ms, and lifts; returns after
static uint32_t paint(Inst& in, uint32_t t, int x0, int y, int x1, uint32_t hold = 400) {
  Finger f{0, static_cast<int16_t>(x0), static_cast<int16_t>(y), 30};
  for (uint32_t e = 0; e <= hold; e += 20) in.update(&f, 1, t + e);
  t += hold;
  for (int k = 1; k <= 10; ++k) {
    f.x = static_cast<int16_t>(x0 + (x1 - x0) * k / 10);
    in.update(&f, 1, t += 20);
  }
  in.update(nullptr, 0, t += 20);
  return t + 20;
}

// A drag paints its path at once, in one colour, with no hold first; a hold that then drags paints too
void test_a_drag_paints_its_path_in_one_colour() {
  static Inst in;
  in.begin(1, 0);
  in.frozen = true;
  paint(in, 500, 20, 250, 420, 0);  // dragged at once: painted
  TEST_ASSERT_TRUE(alive(in) >= 10);
  TEST_ASSERT_TRUE(in.did == Did::Draw);
  TEST_ASSERT_EQUAL_INT(0, in.takeEvents().hits);  // (its tap taken back: no soundcheck)
  in.begin(1, 0);
  in.frozen = true;
  paint(in, 1000, 20, 250, 420);
  TEST_ASSERT_TRUE(alive(in) >= 10);
  TEST_ASSERT_TRUE(in.did == Did::Draw);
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
  paint(in, 1000, 240, 60, 250, 400);  // one cell, held and nudged
  int voice = -1;
  for (int v = 0; v < VOICES; ++v)
    if (in.voices()[v].note >= 0) voice = v;
  TEST_ASSERT_TRUE(voice >= 0);
  std::memset(in.life.state, 0, sizeof(in.life.state));  // the field cleared
  in.update(nullptr, 0, 2700);                            // a generation: fading
  TEST_ASSERT_EQUAL_FLOAT(0, in.voices()[voice].level);
  TEST_ASSERT_TRUE(in.voices()[voice].note >= 0);  // still its note while it fades
  for (uint32_t t = 3600; t < 7000; t += 900) in.update(nullptr, 0, t);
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

// A hold let go where it was spawns a glider, which keeps its five cells as it walks
void test_a_hold_lifted_spawns_a_glider() {
  static Inst in;
  in.begin(1, 0);
  const int at[1][2] = {{100, 100}};
  hand(in, 1000, 400, 1, at);
  TEST_ASSERT_TRUE(in.did == Did::Glider);
  TEST_ASSERT_EQUAL_INT(5, alive(in));
  for (int g = 0; g < 8; ++g) in.update(nullptr, 0, 2000 + 900 * g);
  TEST_ASSERT_EQUAL_INT(5, alive(in));
}

// A hold's landing sounded, but it is no hit of the rhythm: taken back as it became a hold
void test_a_hold_is_taken_back_from_the_rhythm() {
  static Inst in;
  in.begin(1, 0);
  in.percussion = false;
  const int at[1][2] = {{100, 100}};
  hand(in, 1000, 400, 1, at);
  TEST_ASSERT_EQUAL_INT(0, in.rhythm.model().taps);
  hand(in, 2000, 60, 1, at);  // a tap stays
  TEST_ASSERT_EQUAL_INT(1, in.rhythm.model().taps);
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

// Two fingers dragged together move what is under them, one cell for each cell the hand crosses, and push what is
// in the way ahead of it; their landings sound nothing
void test_two_fingers_dragged_move_the_cells() {
  static Inst in;
  in.begin(1, 0);
  in.percussion = false;
  in.frozen = true;  // (the rule held still: only the move moves them)
  in.place(10, 12, 1);       // under the hand
  in.place(13, 12, 2);       // in its way, three cells on
  in.place(14, 12, 3);       // and right behind that one
  const int two[2][2] = {{200, 250}, {220, 250}};  // the hand's middle at (210, 250): cell (10, 12)
  in.takeEvents();
  hand(in, 1000, 400, 2, two, 60, 0);  // three cells to the right
  TEST_ASSERT_TRUE(in.did == Did::Move);
  TEST_ASSERT_EQUAL_INT(0, in.takeEvents().hits);
  TEST_ASSERT_EQUAL_INT(3, alive(in));
  TEST_ASSERT_TRUE(in.life.state[12 * COLS + 13] != 0);  // the held cell, moved three on
  for (int c = 0; c < 13; ++c) TEST_ASSERT_TRUE(in.life.state[12 * COLS + c] == 0);
  // the two in the way pushed on ahead of it (and taken along once in reach): none lost, still in their order
  int ahead = 0;
  for (int c = 14; c < COLS; ++c) ahead += in.life.state[12 * COLS + c] != 0;
  TEST_ASSERT_EQUAL_INT(2, ahead);
  TEST_ASSERT_EQUAL_INT(0, in.rhythm.model().taps);
  // pushed off the field's edge: gone
  for (auto& c : in.life.state) c = 0;
  in.place(21, 12, 4);
  in.place(23, 12, 5);
  const int edge[2][2] = {{420, 250}, {440, 250}};  // middle (430, 250): cell 21, two cells on; the cell in its reach off the edge
  hand(in, 2000, 400, 2, edge, 30, 0);
  TEST_ASSERT_EQUAL_INT(1, alive(in));
  TEST_ASSERT_TRUE(in.life.state[12 * COLS + 23] != 0);
  // two fingers struck together and lifted at once are taps
  hand(in, 3000, 60, 2, two);
  TEST_ASSERT_EQUAL_INT(2, in.rhythm.model().taps);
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

// a fast drag (after its hold) hurries the generations, which slow back once it stops
void test_a_drag_hurries_the_pulse() {
  static Inst in;
  in.begin(1, 10);
  Finger f{0, 60, 240, 30};
  for (uint32_t e = 0; e <= 400; e += 20) in.update(&f, 1, 1000 + e);  // held first
  for (uint32_t e = 0; e <= 400; e += 20) {
    f.x = static_cast<int16_t>(60 + e);
    in.update(&f, 1, 1400 + e);
  }
  TEST_ASSERT_TRUE(in.period() < in.generationMs * 3 / 4);
  for (uint32_t e = 20; e <= 6000; e += 20) in.update(nullptr, 0, 1800 + e);
  TEST_ASSERT_UINT32_WITHIN(5, in.generationMs, in.period());
}

void test_a_palm_held_freezes_the_field() {
  static Inst in;
  in.begin(3, 30);
  const int four[4][2] = {{120, 300}, {190, 220}, {290, 220}, {360, 300}};  // four fingers are a palm
  hand(in, 1000, 1400, 4, four);
  TEST_ASSERT_TRUE(in.frozen);
  TEST_ASSERT_TRUE(in.did == Did::Freeze);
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
  const rings::Item it = r.items()[rings::VOICE_KNOBS + 3];  // the fourth mood
  Finger on{0, it.x, it.y, 30};
  ringStep(r, &on, 1, 1100, p);
  ringStep(r, nullptr, 0, 1200, p);
  TEST_ASSERT_TRUE(p.corner == rings::Corner::Voice);
  TEST_ASSERT_EQUAL_INT(rings::VOICE_KNOBS + 3, p.index);
  // it lingers: another lift on a button picks again, at once
  TEST_ASSERT_TRUE(r.open() == rings::Corner::Voice && r.lingering());
  const rings::Item other = r.items()[rings::VOICE_KNOBS + 1];
  Finger again{1, other.x, other.y, 30};
  ringStep(r, &again, 1, 1800, p);
  ringStep(r, nullptr, 0, 1850, p);
  TEST_ASSERT_EQUAL_INT(rings::VOICE_KNOBS + 1, p.index);
  // then goes in once nothing touches it for LINGER_MS
  ringStep(r, nullptr, 0, 1850 + R::LINGER_MS - 10, p);
  TEST_ASSERT_TRUE(r.open() == rings::Corner::Voice);
  ringStep(r, nullptr, 0, 1850 + R::LINGER_MS + 10, p);
  TEST_ASSERT_TRUE(r.open() == rings::Corner::None);
}

// A touch away from a lingering ring closes it, and the field never sees that touch
void test_a_touch_away_from_a_lingering_ring_closes_it() {
  static R r;
  rings::Pick p;
  Finger f{0, 20, 20, 30};
  ringStep(r, &f, 1, 0, p);
  ringStep(r, &f, 1, 1000, p);
  ringStep(r, nullptr, 0, 1100, p);
  TEST_ASSERT_TRUE(r.lingering());
  Finger away{1, 300, 300, 30};
  TEST_ASSERT_EQUAL_INT(0, ringStep(r, &away, 1, 1300, p));
  TEST_ASSERT_TRUE(r.open() == rings::Corner::None);
  TEST_ASSERT_EQUAL_INT(0, ringStep(r, &away, 1, 1350, p));  // still kept from the field
  ringStep(r, nullptr, 0, 1400, p);
  Finger next{2, 300, 300, 30};
  TEST_ASSERT_EQUAL_INT(1, ringStep(r, &next, 1, 1500, p));  // a new touch is the field's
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
  TEST_ASSERT_EQUAL_INT(1, in.takeEvents().hits);  // a soundcheck, as it lifts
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
  static float buf[128];
  // (the voice presses one note each PRESS_GAP blocks; the rest wait on the pads)
  auto settle = [&] {
    for (int b = 0; b < 16; ++b) e.render(buf, 64);  // (PRESS_GAP is 4)
  };
  e.set(t);
  settle();
  TEST_ASSERT_EQUAL(2, e.voiceSounding());
  TEST_ASSERT_EQUAL_UINT32(2, e.presses());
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
  settle();
  TEST_ASSERT_EQUAL_UINT32(3, e.presses());
  t[2].level = 0;  // silent: let go, the next loudest taken
  e.set(t);
  settle();
  TEST_ASSERT_EQUAL(2, e.voiceSounding());
  TEST_ASSERT_EQUAL_UINT32(4, e.presses());
  e.setVoiceNotes(0);  // (let go one a block)
  settle();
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

// a finger `deg` degrees round a knob's middle (0: to its right, clockwise on the screen), `out` pixels from it
static Finger roundKnob(const rings::Item& k, float deg, float out = 24, uint8_t id = 0) {
  const float a = deg / 57.2957795f;
  return Finger{id, static_cast<int16_t>(k.x + out * std::cos(a)), static_cast<int16_t>(k.y + out * std::sin(a)), 30};
}

// The sound corner: three knobs and two buttons, none touching another, all on the screen. A finger crossing a
// knob leaves it be; one resting on it grabs it, and turning round its middle turns it, wherever the finger goes
void test_the_sound_ring_has_knobs_a_crossing_finger_leaves_be() {
  static R r;
  rings::Pick p;
  Finger f{0, 20, 470, 30};
  ringStep(r, &f, 1, 0, p);
  ringStep(r, &f, 1, 1000, p);
  TEST_ASSERT_TRUE(r.open() == rings::Corner::Sound);
  TEST_ASSERT_EQUAL_INT(6, r.count());
  for (int i = 0; i < rings::SOUND_KNOBS; ++i) TEST_ASSERT_TRUE(r.items()[i].knob);
  TEST_ASSERT_EQUAL_STRING("speed", r.items()[static_cast<int>(rings::Sound::Speed)].label);
  TEST_ASSERT_EQUAL_STRING("midi", r.items()[static_cast<int>(rings::Sound::Midi)].label);
  const rings::Item about = r.items()[static_cast<int>(rings::Sound::About)];
  TEST_ASSERT_EQUAL_STRING("about", about.label);
  TEST_ASSERT_TRUE(about.x - about.r >= 0 && about.y - about.r >= 0 && !about.knob);
  const rings::Item vol = r.items()[static_cast<int>(rings::Sound::Volume)];
  const rings::Item light = r.items()[static_cast<int>(rings::Sound::Light)];
  // crossing the volume knob on the way to the light's: untouched
  Finger cross{0, vol.x, vol.y, 30};
  ringStep(r, &cross, 1, 1050, p);
  TEST_ASSERT_EQUAL_INT(-1, p.knob);
  // resting on the light's: grabbed, then turned a quarter round clockwise
  Finger rest = roundKnob(light, 0);
  ringStep(r, &rest, 1, 1100, p);
  TEST_ASSERT_EQUAL_INT(-1, p.knob);
  ringStep(r, &rest, 1, 1300, p);
  TEST_ASSERT_EQUAL_INT(static_cast<int>(rings::Sound::Light), p.knob);
  float turned = 0;
  for (int deg = 10; deg <= 90; deg += 10) {
    Finger t = roundKnob(light, static_cast<float>(deg), 60);  // far out of it: still the light's
    ringStep(r, &t, 1, 1300 + deg, p);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(rings::Sound::Light), p.knob);
    turned += p.delta;
  }
  TEST_ASSERT_FLOAT_WITHIN(0.01f, 90.0f / R::KNOB_SWEEP, turned);
  // and back, anticlockwise
  Finger back = roundKnob(light, 45, 60);
  ringStep(r, &back, 1, 1500, p);
  TEST_ASSERT_FLOAT_WITHIN(0.01f, -45.0f / R::KNOB_SWEEP, p.delta);
  ringStep(r, nullptr, 0, 1600, p);
  TEST_ASSERT_TRUE(p.corner == rings::Corner::None || p.index < 0);  // a knob's lift picks nothing
  // lingering: a finger landing on the volume knob grabs it at once
  Finger land = roundKnob(vol, 180, 20, 3);
  ringStep(r, &land, 1, 1900, p);
  TEST_ASSERT_EQUAL_INT(static_cast<int>(rings::Sound::Volume), p.knob);
  for (int i = 0; i < r.count(); ++i) {
    const rings::Item& a = r.items()[i];
    TEST_ASSERT_TRUE(a.x - a.r >= 0 && a.x + a.r <= 480 && a.y - a.r >= 0 && a.y + a.r <= 480);
    for (int k = 0; k < i; ++k) {
      const rings::Item& b = r.items()[k];
      const float d = std::hypot(static_cast<float>(a.x - b.x), static_cast<float>(a.y - b.y));
      TEST_ASSERT_TRUE(d > a.r + b.r + 2 * R::HIT);
    }
  }
}

// The voice corner and the scale corner: knobs and buttons, all on the screen, none touching another
void test_the_voice_and_scale_corners_have_knobs_and_buttons() {
  struct {
    int x, y;
    rings::Corner c;
    int count, knobsFrom, knobs;
  } corners[] = {{10, 10, rings::Corner::Voice, rings::VOICE_KNOBS + rings::MOODS, 0, rings::VOICE_KNOBS},
                 {470, 10, rings::Corner::Scale, rings::SCALES + rings::DRUM_KNOBS + 1, rings::SCALES, rings::DRUM_KNOBS + 1}};
  for (const auto& c : corners) {
    static R r;
    r = R{};
    rings::Pick p;
    Finger f{0, static_cast<int16_t>(c.x), static_cast<int16_t>(c.y), 30};
    ringStep(r, &f, 1, 0, p);
    ringStep(r, &f, 1, 1000, p);
    TEST_ASSERT_TRUE(r.open() == c.c);
    TEST_ASSERT_EQUAL_INT(c.count, r.count());
    for (int i = 0; i < r.count(); ++i) {
      const rings::Item& a = r.items()[i];
      TEST_ASSERT_EQUAL(i >= c.knobsFrom && i < c.knobsFrom + c.knobs, a.knob);
      TEST_ASSERT_TRUE(a.x - a.r >= 0 && a.x + a.r <= 480 && a.y - a.r >= 0 && a.y + a.r <= 480);
      const float fromCorner = std::hypot(static_cast<float>(a.x - (c.x > 240 ? 480 : 0)), static_cast<float>(a.y));
      TEST_ASSERT_TRUE(fromCorner - a.r > R::ZONE);  // clear of the finger that opened it
      for (int k = 0; k < i; ++k) {
        const rings::Item& b = r.items()[k];
        TEST_ASSERT_TRUE(std::hypot(static_cast<float>(a.x - b.x), static_cast<float>(a.y - b.y)) > a.r + b.r + 2 * R::HIT);
      }
    }
  }
  static R r;
  r = R{};
  rings::Pick p;
  Finger f{0, 10, 10, 30};
  ringStep(r, &f, 1, 0, p);
  ringStep(r, &f, 1, 1000, p);
  TEST_ASSERT_EQUAL_STRING("life", r.items()[static_cast<int>(rings::Macro::Life)].label);
  const rings::Item& g = r.items()[static_cast<int>(rings::Macro::Glow)];
  Finger on = roundKnob(g, 90);
  ringStep(r, &on, 1, 1100, p);
  ringStep(r, &on, 1, 1300, p);
  TEST_ASSERT_EQUAL_INT(static_cast<int>(rings::Macro::Glow), p.knob);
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
  const int at[1][2] = {{240, 240}};
  hand(in, 1000, 400, 1, at);  // a hold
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
// Steady taps of `beat` ms at (x, y) from t until the rhythm is evident and the drums start (12 at most); the
// landing of the tap that started them
static uint32_t drumsAt(Inst& in, uint32_t t, uint32_t beat, int x, int y) {
  for (int i = 0; i < 12 && !in.drumming; ++i, t += beat) tapAt(in, t, x, y);
  TEST_ASSERT_TRUE(in.drumming);
  return t - beat;
}
// The strike rung at the cell under (x, y)
static perc::Strike hitAt(const Events& e, int x, int y) {
  const int c = (y / Inst::CELL) * COLS + x / Inst::CELL;
  for (int h = 0; h < e.hits; ++h)
    if (e.hit[h].cell == c) return e.hit[h];
  TEST_FAIL_MESSAGE("no strike there");
  return {};
}
static int tilesOf(const Inst& in) {
  int n = 0;
  for (int i = 0; i < CELLS; ++i) n += in.tileOf[i] != 0;
  return n;
}
static const perc::Strike* drumIn(const Events& e) {
  for (int h = 0; h < e.hits; ++h)
    if (e.hit[h].finger) return &e.hit[h];
  return nullptr;
}

// Drums play while drumming and while a loop goes on (the dream waits for both), not once the loops are let go
void test_drums_play_while_drumming_and_while_loops_go_on() {
  static Inst in;
  in.begin(1, 0);
  in.percussion = false;
  TEST_ASSERT_FALSE(in.drumsPlaying());
  uint32_t t = drumsAt(in, 1000, 500, 100, 380);
  for (int i = 0; i < 4; ++i) tapAt(in, t += 500, 100, 380);
  TEST_ASSERT_TRUE(in.drumsPlaying());
  for (uint32_t end = t + 6000; t < end; t += 10) in.update(nullptr, 0, t);
  TEST_ASSERT_FALSE(in.drumming);
  TEST_ASSERT_TRUE(in.drumsPlaying());  // the loop plays on
  in.loopLevel = 0;                     // faded at rest
  TEST_ASSERT_FALSE(in.drumsPlaying());
}

// Taps that are evidently a rhythm start the drums: tap-rhythm locked on them (a steady beat by its 6th or 7th tap,
// here moving about the bottom left), the field on its beat
void test_steady_taps_start_the_drums() {
  static Inst in;
  in.begin(1, 0);
  in.percussion = false;  // the scan line's own strikes aside
  static const int X[] = {100, 120, 90, 110, 100, 120, 95, 105};
  uint32_t t = 1000;
  Events e = tapAt(in, t, X[0], 380);
  TEST_ASSERT_NOT_NULL(drumIn(e));  // a drum from the first tap
  int taps = 1;
  for (; taps < 8 && !in.drumming; ++taps) e = tapAt(in, t += 500 + (taps % 2 ? 5 : -5), X[taps], 380 + 10 * (taps % 3));
  TEST_ASSERT_TRUE(in.drumming);
  TEST_ASSERT_TRUE(taps >= 5 && taps <= 8);
  TEST_ASSERT_TRUE(in.did == Did::Drums || in.did == Did::Lock);  // (a steady beat has come round: locked in at once)
  TEST_ASSERT_EQUAL_INT(alive(in), tilesOf(in));  // nothing melodic planted, its cluster alone
  TEST_ASSERT_UINT32_WITHIN(5, 500, in.beatMs);
  TEST_ASSERT_UINT32_WITHIN(5, 500, in.generationMs);  // the field follows the beat
  const perc::Strike* s = drumIn(e);
  TEST_ASSERT_NOT_NULL(s);
  TEST_ASSERT_EQUAL_INT(36, s->gm);  // bottom left: the kick
}

// Uneven taps are drums, each heard, and no rhythm yet
void test_uneven_taps_sound_but_start_nothing() {
  static Inst in;
  in.begin(1, 0);
  in.percussion = false;
  int hits = 0;
  hits += tapAt(in, 1000, 100, 380).hits;
  hits += tapAt(in, 1300, 300, 380).hits;
  hits += tapAt(in, 1900, 300, 100).hits;  // gaps 300 and 600
  TEST_ASSERT_EQUAL_INT(3, hits);
  TEST_ASSERT_FALSE(in.drumming);
  TEST_ASSERT_EQUAL_INT(0, alive(in));
}

void test_a_drum_hit_blends_the_corners_by_where_it_lands() {
  static Inst in;
  in.begin(1, 0);
  in.percussion = false;
  uint32_t t = drumsAt(in, 1000, 400, 240, 240);
  // far apart, a beat each: no part plays a character yet
  const perc::Strike kick = hitAt(tapAt(in, t += 400, 10, 470), 10, 470), snare = hitAt(tapAt(in, t += 400, 470, 470), 470, 470);
  const perc::Strike hat = hitAt(tapAt(in, t += 400, 10, 10), 10, 10), body = hitAt(tapAt(in, t += 400, 470, 10), 470, 10);
  // (the steady part that started them plays on meanwhile: each one's hit is the one at its finger)
  TEST_ASSERT_EQUAL_INT(36, kick.gm);
  TEST_ASSERT_EQUAL_INT(38, snare.gm);
  TEST_ASSERT_EQUAL_INT(42, hat.gm);
  TEST_ASSERT_EQUAL_INT(0, body.gm);  // the mood's body, tuned: its pitch goes out
  TEST_ASSERT_TRUE(kick.pitch < 40 && kick.shape.noise < 0.03f && kick.shape.drop > 0.5f);
  TEST_ASSERT_TRUE(snare.shape.noise > 0.25f);
  TEST_ASSERT_TRUE(hat.pitch > 75);
  // the middle: a blend of all four, pitched between
  const perc::Strike mid = hitAt(tapAt(in, t += 400, 240, 240), 240, 240);
  const auto& m = mid;
  TEST_ASSERT_TRUE(m.pitch > kick.pitch && m.pitch < hat.pitch);
  TEST_ASSERT_TRUE(m.shape.noise > 0.1f && m.shape.drop > 0.1f);
  TEST_ASSERT_EQUAL_INT(alive(in), tilesOf(in));  // no seeds: only the stopped part's tiles
  // each corner and the middle ring and fall silent
  for (const perc::Strike* e : {&kick, &snare, &hat, &body, &mid}) {
    perc::Perc<2> p;
    p.add(*e);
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
  uint32_t t = drumsAt(in, 1000, 500, 240, 240);  // a beat of 0.5 s
  // slow and steady in the top right (where the mood's body sits): heavy, a kick's note
  Events slow;
  for (int i = 0; i < 5; ++i) slow = tapAt(in, t += 1000, 400, 80);
  const perc::Strike slowHit = hitAt(slow, 400, 80);  // (the finger's: the first part's cluster plays on beside it)
  TEST_ASSERT_EQUAL_INT(36, slowHit.gm);
  const float slowDecay = slowHit.shape.mode[0].decayS;
  // fast and varied in the bottom left (where the kick sits): light, a hat's note
  static const int gaps[] = {120, 180, 110, 200, 130, 170, 120};
  Events fast;
  t += 600;
  for (int g : gaps) fast = tapAt(in, t += g, 60, 420);
  // (the slow part plays on as a loop meanwhile: the hit here is the one struck at the finger)
  const int here = (420 / Inst::CELL) * COLS + 60 / Inst::CELL;
  int h = 0;
  while (h < fast.hits - 1 && fast.hit[h].cell != here) ++h;
  TEST_ASSERT_EQUAL_INT(here, fast.hit[h].cell);
  TEST_ASSERT_TRUE(fast.hit[h].gm == 42 || fast.hit[h].gm == 46);
  TEST_ASSERT_TRUE(fast.hit[h].level < slowHit.level);
  TEST_ASSERT_TRUE(fast.hit[h].shape.mode[0].decayS < slowDecay);
}

void test_hits_pull_the_beat_and_drumming_ends() {
  static Inst in;
  in.begin(1, 0);
  uint32_t t = drumsAt(in, 1000, 500, 240, 240);
  for (int i = 0; i < 12; ++i) tapAt(in, t += 540, 60, 420);  // a little slower
  TEST_ASSERT_TRUE(in.beatMs > 520 && in.beatMs <= 540);
  // two bars of quiet end it
  for (uint32_t q = 0; q <= 8 * 540 + 100; q += 50) in.update(nullptr, 0, t + 100 + q);
  TEST_ASSERT_FALSE(in.drumming);
  // a drawing beside them leaves them be
  const uint32_t t1 = drumsAt(in, 30000, 500, 240, 240);
  paint(in, t1 + 100, 100, 100, 220, 400);
  TEST_ASSERT_TRUE(in.drumming);
  TEST_ASSERT_TRUE(alive(in) > 0);  // the drag drew
}

// From t0 to t1 in 10 ms loops, a finger tapping (60 ms down) at each of `taps` (ms, at x, y): the drum
// strikes rung that no finger struck (the loops' and clusters'; a tap sounds as it lifts), their times into `at` (n
// of them at most); returns how many
static int loopHits(Inst& in, uint32_t t0, uint32_t t1, const uint32_t* taps, int count, int x, int y, uint32_t* at = nullptr, int n = 0) {
  int found = 0, next = 0;
  uint32_t down = 0;
  bool was = false;
  for (uint32_t t = t0; t < t1; t += 10) {
    while (next < count && taps[next] < t) ++next;
    Finger f{0, static_cast<int16_t>(x), static_cast<int16_t>(y), 30};
    bool touching = false;
    if (next < count && taps[next] == t) down = t;
    if (down && t - down < 60) touching = true;
    else down = 0;
    const bool lifting = was && !touching;
    was = touching;
    in.update(touching ? &f : nullptr, touching ? 1 : 0, t);
    const Events e = in.takeEvents();
    for (int h = 0; h < e.hits; ++h)
      if (e.hit[h].finger && !lifting) {
        if (at && found < n) at[found] = t;
        ++found;
      }
  }
  return found;
}

// From t0 to t1 in 10 ms loops, a finger tapping (60 ms down) at each of `taps` at (x, y): every drum strike rung
// near (x, y), its time into `at`; returns how many
static int hitsNear(Inst& in, uint32_t t0, uint32_t t1, const uint32_t* taps, int count, int x, int y, uint32_t* at, int n) {
  int found = 0, next = 0;
  uint32_t down = 0;
  for (uint32_t t = t0; t < t1; t += 10) {
    while (next < count && taps[next] < t) ++next;
    if (next < count && taps[next] == t) down = t;
    const bool touching = down && t - down < 60;
    if (!touching) down = 0;
    Finger f{0, static_cast<int16_t>(x), static_cast<int16_t>(y), 30};
    in.update(touching ? &f : nullptr, touching ? 1 : 0, t);
    const Events e = in.takeEvents();
    for (int h = 0; h < e.hits; ++h) {
      const int c = e.hit[h].cell, cx = (c % COLS) * Inst::CELL, cy = (c / COLS) * Inst::CELL;
      if (!e.hit[h].finger || std::abs(cx - x) > 60 || std::abs(cy - y) > 60) continue;
      if (found < n) at[found] = t;
      ++found;
    }
  }
  return found;
}

// A pattern keeps playing the moment the player stops: each step it is sure of on time, the rest as it was played;
// while played, every hit sounds once (a step the part played ahead of the finger is that finger's hit)
void test_a_played_pattern_plays_on_the_moment_you_stop() {
  static Inst in;
  in.begin(1, 0);
  in.percussion = false;
  in.drumKnob[4] = 0;  // evolve: none, the loop as played
  in.frozen = true;    // (the field still: the clusters' gliders stay where they were played)
  const uint32_t from = drumsAt(in, 1000, 500, 60, 60) + 500;  // the drums started by a steady hat (which plays on)
  uint32_t taps[16];
  int n = 0;
  for (int k : {0, 6, 16, 22, 32, 38, 48, 54, 64, 70}) taps[n++] = from + 125 * k;  // a lub-dub (16ths at 120), five rounds
  uint32_t at[24];
  const int heard = hitsNear(in, from - 100, from + 125 * 74, taps, n, 60, 420, at, 24);
  TEST_ASSERT_EQUAL_INT(n, heard);
  for (int i = 0; i < n; ++i) TEST_ASSERT_UINT32_WITHIN(70, taps[i] + 35, at[i]);  // on its step, or as the tap lifts
  // stopped: steps 80, 86, 96, 102, 112, 118 as they were played
  const int played = hitsNear(in, from + 125 * 74, from + 125 * 122, nullptr, 0, 60, 420, at, 24);
  TEST_ASSERT_EQUAL_INT(6, played);
  static const int STEPS[] = {80, 86, 96, 102, 112, 118};
  TEST_ASSERT_UINT32_WITHIN(60, from + 125 * 80, at[0]);
  for (int i = 1; i < 6; ++i) TEST_ASSERT_UINT32_WITHIN(25, from + 125 * STEPS[i], at[i]);
}

// The loop is what the predictors trust: a hit played once, never repeated, doesn't play on
void test_an_unrepeated_hit_is_left_out_of_the_loop() {
  static Inst in;
  in.begin(1, 0);
  in.percussion = false;
  in.drumKnob[4] = 0;
  const uint32_t from = drumsAt(in, 1000, 500, 60, 420) + 4000;
  uint32_t taps[16];
  int n = 0;
  for (int k : {0, 6, 10, 16, 22, 32, 38, 48, 54, 64, 70}) taps[n++] = from + 125 * k;  // step 10 once
  loopHits(in, from - 1000, from + 125 * 80, taps, n, 60, 420);
  uint32_t at[16];
  const int played = loopHits(in, from + 125 * 80, from + 125 * 128, nullptr, 0, 60, 420, at, 16);
  TEST_ASSERT_TRUE(played >= 5);
  for (int i = 0; i < played && i < 16; ++i) {
    const int step = static_cast<int>((at[i] - from + 40) / 125) % 16;
    TEST_ASSERT_TRUE(step == 0 || step == 6);
  }
}

// The dream zooms on without a jump: the screen just before a level ends and just after the next begins agree
struct Canvas {
  uint16_t p[480 * 480] = {};
  void fillRect(int x, int y, int w, int h, uint16_t c) {
    for (int j = y; j < y + h; ++j)
      for (int i = x; i < x + w; ++i) p[j * 480 + i] = c;
  }
};
void test_the_dream_zooms_on_without_a_jump() {
  static mc::screen::dream::Dream d;
  d.seed(7);
  static Canvas a, b;
  d.update(8999.0f, true);  // (speed rises over the first second: a long step lands near the level's end)
  while (d.f < 0.995f && d.depth == 0) d.update(5.0f, true);
  TEST_ASSERT_EQUAL_UINT32(0, d.depth);
  d.paint(a, 0, 0, 480, 480, 480, 1.0f, 0x0B0D12);
  while (d.depth == 0) d.update(5.0f, true);
  d.paint(b, 0, 0, 480, 480, 480, 1.0f, 0x0B0D12);
  long same = 0;
  for (int i = 0; i < 480 * 480; ++i) same += a.p[i] == b.p[i];
  TEST_ASSERT_TRUE(same > 480 * 480 * 9 / 10);
  // a touch: it slows to a stop where it is
  for (int k = 0; k < 200; ++k) d.update(20.0f, false);
  const float f = d.f;
  d.update(20.0f, false);
  TEST_ASSERT_EQUAL_FLOAT(f, d.f);
}

// A steady four on the floor, tapped by a hand (late and loose: 20 ms behind, 18 ms either way), stopped: the loop
// goes on at the beat, no pause and no double hit, and none while it was played either
void test_a_loose_steady_kick_plays_on_in_time() {
  for (int beat : {350, 500, 1000}) {
    static Inst in;
    in = Inst{};
    in.begin(1, 0);
    in.percussion = false;
    in.drumKnob[4] = 0;
    const uint32_t t0 = drumsAt(in, 1000, beat, 60, 420);
    uint32_t rng = 12345, taps[24];
    for (int k = 0; k < 24; ++k) {
      rng = rng * 1664525u + 1013904223u;
      const int jitter = static_cast<int>(rng >> 16) % 37 - 18;
      taps[k] = static_cast<uint32_t>(static_cast<int>(t0) + beat * (k + 1) + 20 + jitter) / 10 * 10;
    }
    int sounded = 0;
    for (uint32_t t = t0 + 70; t < taps[23] + 100; t += 10) {
      bool touching = false;
      for (uint32_t tap : taps) touching |= t >= tap && t < tap + 60;
      Finger f{0, 60, 420, 30};
      in.update(touching ? &f : nullptr, touching ? 1 : 0, t);
      const Events e = in.takeEvents();
      for (int h = 0; h < e.hits; ++h) sounded += e.hit[h].finger;
    }
    TEST_ASSERT_EQUAL_INT(24, sounded);
    uint32_t at[16];
    const int n = loopHits(in, taps[23] + 100, taps[23] + 100 + 6 * beat, nullptr, 0, 60, 420, at, 16);
    TEST_ASSERT_EQUAL_INT(6, n);
    TEST_ASSERT_UINT32_WITHIN(40, static_cast<uint32_t>(beat), at[0] - taps[23]);
    for (int i = 1; i < n; ++i) TEST_ASSERT_UINT32_WITHIN(25, static_cast<uint32_t>(beat), at[i] - at[i - 1]);
  }
}

// A steady beat stopped mid-bar plays on, on the beat
void test_a_beat_stopped_mid_bar_plays_on() {
  static Inst in;
  in.begin(1, 0);
  in.percussion = false;
  in.drumKnob[4] = 0;
  const uint32_t bar0 = drumsAt(in, 1000, 500, 420, 420);
  uint32_t taps[16];
  int n = 0;
  for (int k = 1; k <= 5; ++k) taps[n++] = bar0 + 500 * k;  // five more beats, then nothing
  loopHits(in, bar0 + 70, bar0 + 2900, taps, n, 420, 420);
  uint32_t at[8];
  const int played = loopHits(in, bar0 + 2900, bar0 + 5000, nullptr, 0, 420, 420, at, 8);
  TEST_ASSERT_TRUE(played >= 4);
  TEST_ASSERT_UINT32_WITHIN(70, bar0 + 3000, at[0]);
  TEST_ASSERT_UINT32_WITHIN(20, 500, at[2] - at[1]);
}

// A tapped rhythm, stopped, becomes a cluster of rhythm cells where it was played (a glider), playing its pattern;
// Locked in: once a played pattern comes round, its cluster is dropped at once, held while the player goes on
// (it pulses with the playing and sounds nothing of its own), and it plays on by itself once they stop
void test_a_repeated_pattern_drops_its_cluster_while_you_play() {
  static Inst in;
  in.begin(1, 0);
  in.percussion = false;
  in.drumKnob[4] = 0;
  in.frozen = true;
  // dum-da on each beat pair, 16ths at 120, for four bars, then nothing
  uint32_t taps[32];
  int n = 0;
  const uint32_t from = 1000;
  for (int bar = 0; bar < 4; ++bar)
    for (int k : {0, 6, 8, 14}) taps[n++] = from + 125 * (16 * bar + k);
  int held = -1, next = 0, lockedAt = -1;
  bool pulsed = false;
  uint32_t down = 0;
  const uint32_t stop = taps[n - 1] + 125;
  for (uint32_t t = from - 100; t < stop; t += 10) {
    if (next < n && taps[next] == t) down = t, ++next;
    const bool touching = down && t - down < 60;
    Finger f{0, 240, 240, 30};
    in.update(touching ? &f : nullptr, touching ? 1 : 0, t);
    in.takeEvents();
    for (int c = 0; c < Inst::CLUSTERS; ++c)
      if (held < 0 && in.clusters[c].used && in.clusters[c].held) held = c, lockedAt = next;
    for (int i = 0; i < CELLS; ++i) pulsed |= held >= 0 && in.tileOf[i] && in.flash[i] > 200;
  }
  TEST_ASSERT_TRUE(held >= 0);  // dropped while the playing went on
  TEST_ASSERT_TRUE(lockedAt <= 8);  // in its second bar: as soon as the drums start
  TEST_ASSERT_TRUE(in.clusters[held].held);
  TEST_ASSERT_TRUE(pulsed);  // its cells pulsing with the playing
  TEST_ASSERT_TRUE(tilesOf(in) >= 4);
  // stopped: the same cluster plays by itself
  const int after = loopHits(in, stop, stop + 4000, nullptr, 0, 0, 0);
  TEST_ASSERT_TRUE(in.clusters[held].used);
  TEST_ASSERT_FALSE(in.clusters[held].held);
  TEST_ASSERT_TRUE(after >= 6);
}
// its cells live under the field's rule, pulse as it plays, and its rhythm goes with them
void test_a_tapped_rhythm_becomes_a_cluster_of_rhythm_cells() {
  static Inst in;
  in.begin(1, 0);
  in.percussion = false;
  in.drumKnob[4] = 0;
  const uint32_t from = drumsAt(in, 1000, 500, 240, 240) + 500;
  uint32_t taps[16];
  int n = 0;
  for (int k : {0, 6, 8, 14, 16, 22, 24, 30}) taps[n++] = from + 125 * k;  // dum-da on each beat pair, 16ths at 120
  loopHits(in, from - 100, from + 125 * 34, taps, n, 240, 240);
  int k = -1;
  for (int c = 0; c < Inst::CLUSTERS; ++c)
    if (in.clusters[c].used) k = c;
  uint32_t at[16];
  const int played = loopHits(in, from + 125 * 34, from + 125 * 66, nullptr, 0, 0, 0, at, 16);
  for (int c = 0; c < Inst::CLUSTERS; ++c)
    if (in.clusters[c].used) k = c;
  TEST_ASSERT_TRUE(k >= 0);
  TEST_ASSERT_TRUE(played >= 6);
  // its body: a glider of rhythm cells about where it was played, nothing else planted
  TEST_ASSERT_EQUAL_INT(alive(in), tilesOf(in));
  TEST_ASSERT_TRUE(tilesOf(in) >= 4 && tilesOf(in) <= 6);
  // the same rule as every cell: the glider walks on, its newborn joining the cluster, and the rhythm with it
  uint8_t was[CELLS];
  std::memcpy(was, in.life.state, sizeof(was));
  uint32_t t = from + 125 * 66;
  bool pulsed = false;
  int heard = 0;
  for (uint32_t end = t + 8000; t < end; t += 10) {
    in.update(nullptr, 0, t);
    heard += in.takeEvents().hits;
    for (int i = 0; i < CELLS; ++i) pulsed |= in.flash[i] > 200;
  }
  TEST_ASSERT_TRUE(std::memcmp(was, in.life.state, sizeof(was)) != 0);
  TEST_ASSERT_EQUAL_INT(5, tilesOf(in));
  TEST_ASSERT_EQUAL_INT(5, alive(in));
  TEST_ASSERT_TRUE(pulsed);
  TEST_ASSERT_TRUE(heard >= 12);  // two hits a beat, 16 beats
  TEST_ASSERT_TRUE(in.drumsPlaying());
  // cleared, the rhythm goes with its cells
  for (int i = 0; i < CELLS; ++i) in.life.state[i] = 0;
  in.update(nullptr, 0, t += 1000);
  in.takeEvents();
  int after = 0;
  for (uint32_t end = t + 2000; t < end; t += 10) {
    in.update(nullptr, 0, t);
    after += in.takeEvents().hits;
  }
  TEST_ASSERT_EQUAL_INT(0, after);
  TEST_ASSERT_FALSE(in.drumsPlaying());
}

// A cell born of rhythm cells joins their cluster: most of its parents' kind
void test_a_cell_born_of_rhythm_cells_joins_their_cluster() {
  static Inst in;
  in.begin(1, 0);
  in.percussion = false;
  in.clusters[2].used = true, in.clusters[2].period = 4, in.clusters[2].step = 125;
  // a blinker of two rhythm cells and a melodic one: its births (two rhythm parents of three) are rhythm cells
  in.place(10, 12, 1), in.place(11, 12, 1), in.place(12, 12, 1);
  in.tileOf[12 * COLS + 10] = 3, in.tileOf[12 * COLS + 11] = 3;
  in.update(nullptr, 0, 1000);
  in.update(nullptr, 0, 1000 + Inst::GENERATION_MS + 10);
  TEST_ASSERT_TRUE(in.life.state[11 * COLS + 11] && in.life.state[13 * COLS + 11]);
  TEST_ASSERT_EQUAL_UINT8(3, in.tileOf[11 * COLS + 11]);
  TEST_ASSERT_EQUAL_UINT8(3, in.tileOf[13 * COLS + 11]);
  TEST_ASSERT_EQUAL_UINT8(3, in.tileOf[12 * COLS + 11]);  // the middle survives as it was
  TEST_ASSERT_EQUAL_INT(0, sounding(in));  // the pads leave rhythm cells to their pattern
}

// Evolve: the cluster's tiles play as likely as they were played; a swipe twice clears the clusters with the field
void test_evolve_varies_a_cluster_and_a_double_swipe_clears_it() {
  static Inst in;
  in.begin(1, 0);
  in.percussion = false;
  in.drumKnob[4] = 1;
  const uint32_t bar0 = drumsAt(in, 1000, 500, 60, 420);
  uint32_t taps[16];
  int n = 0;
  for (int pass = 1; pass <= 2; ++pass)
    for (int k : {0, 4, 8, 12, 16, 20, 24, 28}) taps[n++] = bar0 + 4000 * pass + 125 * k;
  loopHits(in, bar0 + 3000, bar0 + 11900, taps, n, 60, 420);
  int per[6] = {};
  for (int pass = 0; pass < 6; ++pass) per[pass] = loopHits(in, bar0 + 12000 + 4000 * pass, bar0 + 16000 + 4000 * pass, nullptr, 0, 0, 0);
  bool varied = false;
  for (int pass = 1; pass < 6; ++pass) varied |= per[pass] != per[0];
  TEST_ASSERT_TRUE(varied);
  TEST_ASSERT_TRUE(per[0] > 3);
  TEST_ASSERT_TRUE(tilesOf(in) > 0);
  const int at[3][2] = {{200, 160}, {240, 160}, {280, 160}};
  hand(in, bar0 + 40000, 300, 3, at, 0, 200);
  hand(in, bar0 + 40500, 300, 3, at, 0, 200);  // and again soon: cleared
  TEST_ASSERT_EQUAL_INT(0, tilesOf(in));
  TEST_ASSERT_FALSE(in.drumsPlaying());
}


// Every gesture is named twice over: its gesture and its effect, both words, as the screen captions them
void test_every_doing_has_a_gesture_and_an_effect() {
  for (int d = 1; d < DIDS; ++d) {
    TEST_ASSERT_TRUE(std::strlen(DID_NAMES[d].gesture) > 0);
    TEST_ASSERT_TRUE(std::strlen(DID_NAMES[d].effect) > 0);
    TEST_ASSERT_TRUE(DID_NAMES[d].gesture[0] >= 'A' && DID_NAMES[d].gesture[0] <= 'Z');  // Title Case
  }
  static Inst in;
  in.begin(1, 0);
  paint(in, 3000, 100, 100, 220);
  TEST_ASSERT_TRUE(in.did == Did::Draw);
}

// Moss settles into a still maze: there a spawn blasts a hole for its glider
void test_moss_lets_a_spawn_blast() {
  static Inst in;
  in.begin(1, 0);
  for (int m = 0; m < MOOD_COUNT; ++m)
    if (std::strcmp(MOODS[m].name, "moss") == 0) in.setMood(m);
  TEST_ASSERT_TRUE(in.mood().carve);
  for (int i = 0; i < CELLS; ++i) in.life.state[i] = 1;  // a full field
  // a hold lifted in the middle: a 7 x 7 hole, a glider in it
  const int mid[1][2] = {{240, 240}};
  hand(in, 1000, 400, 1, mid);
  int empty = 0;
  for (int dy = -3; dy <= 3; ++dy)
    for (int dx = -3; dx <= 3; ++dx) empty += in.life.state[(12 + dy) * COLS + 12 + dx] ? 0 : 1;
  TEST_ASSERT_EQUAL_INT(49 - 5, empty);
}

// Untouched for REST_MS, the device winds down: the field dissolves, the loops fade and are let go; a touch wakes it
void test_left_alone_the_field_dissolves_and_the_loops_fade() {
  static Inst in;
  in.begin(1, 0);
  in.percussion = false;
  in.drumKnob[4] = 0;
  const uint32_t bar0 = drumsAt(in, 1000, 500, 60, 420);
  uint32_t taps[16];
  int n = 0;
  for (int k : {0, 6, 16, 22, 32, 38, 48}) taps[n++] = bar0 + 4000 + 125 * k;
  loopHits(in, bar0 + 3000, bar0 + 4000 + 125 * 54, taps, n, 60, 420);
  for (int b = 0; b < 4; ++b)  // still lifes: blocks, far apart
    for (int c : {0, 1, COLS, COLS + 1}) in.life.state[(4 + 5 * b) * COLS + 4 + c] = 1;
  const uint32_t last = bar0 + 4000 + 125 * 48 + 60, rest = last + Inst::REST_MS;
  TEST_ASSERT_TRUE(loopHits(in, bar0 + 4000 + 125 * 54, rest - 10, nullptr, 0, 60, 420) > 0);  // the loop plays on
  TEST_ASSERT_TRUE(alive(in) > 0);
  TEST_ASSERT_FALSE(in.resting);
  const uint32_t gone = rest + Inst::LOOP_FADE_MS + 100;
  loopHits(in, rest - 10, gone, nullptr, 0, 60, 420);
  TEST_ASSERT_TRUE(in.resting);
  TEST_ASSERT_EQUAL_FLOAT(0, in.loopLevel);
  TEST_ASSERT_EQUAL_INT(0, loopHits(in, gone, gone + 10000, nullptr, 0, 60, 420));  // the loops let go
  TEST_ASSERT_EQUAL_INT(0, alive(in));  // the field gone (its breaths: well within the fade and after)
  tapAt(in, gone + 10000, 240, 240);  // a touch wakes it
  TEST_ASSERT_FALSE(in.resting);
  TEST_ASSERT_EQUAL_FLOAT(1, in.loopLevel);
}

// The room a drum hears (room.h): open air rings long (a late, wide tail), a wall alone answers once from its side,
// two walls facing each other bounce it side to side
void test_the_room_answers_from_the_walls() {
  static uint8_t field[24 * 24];
  const auto solid = [](int x, int y) { return field[y * 24 + x] != 0; };
  std::memset(field, 0, sizeof(field));
  room::Room open = room::hear(12.5f, 12.5f, 24, 24, solid);
  TEST_ASSERT_EQUAL_FLOAT(1.0f, open.open);
  TEST_ASSERT_EQUAL_INT(0, open.walls);
  TEST_ASSERT_EQUAL_INT(4, open.echoes);
  TEST_ASSERT_TRUE(open.echo[3].delayMs > 600 && open.decay > 1.2f);
  TEST_ASSERT_TRUE(open.echo[0].pan * open.echo[1].pan < 0);  // wide
  // a wall five cells to the right: its echo 2 x 4.5 cells x 3 m at 343 m/s later, from the right
  for (int y = 0; y < 24; ++y) field[y * 24 + 17] = 1;
  room::Room one = room::hear(12.5f, 12.5f, 24, 24, solid);
  TEST_ASSERT_TRUE(one.walls >= 1);
  TEST_ASSERT_FLOAT_WITHIN(1.0f, 0.0f, std::fmod(one.wall[0].angle + 180.0f, 360.0f) - 180.0f);
  TEST_ASSERT_FLOAT_WITHIN(0.1f, 4.5f, one.wall[0].dist);
  TEST_ASSERT_UINT32_WITHIN(3, 79, one.echo[0].delayMs);
  TEST_ASSERT_TRUE(one.echo[0].pan > 0.5f && one.echo[0].gain > 0.2f);
  TEST_ASSERT_TRUE(one.decay < open.decay);
  // and one four cells to the left: a ping-pong, each bounce later, the sides taking turns
  for (int y = 0; y < 24; ++y) field[y * 24 + 8] = 1;
  room::Room two = room::hear(12.5f, 12.5f, 24, 24, solid);
  TEST_ASSERT_TRUE(two.echoes >= 6);
  int lefts = 0, rights = 0;
  for (int k = 0; k < 6; ++k) lefts += two.echo[k].pan < 0, rights += two.echo[k].pan > 0;
  TEST_ASSERT_EQUAL_INT(3, lefts);
  TEST_ASSERT_EQUAL_INT(3, rights);
  TEST_ASSERT_UINT32_WITHIN(4, 64, two.echo[0].delayMs);  // 2 x 3.5 cells (rays a quarter cell a step): the left wall first
  TEST_ASSERT_TRUE(two.echo[0].pan < 0 && two.echo[1].pan > 0);
  TEST_ASSERT_TRUE(two.echo[4].delayMs > two.echo[2].delayMs && two.echo[4].gain < two.echo[2].gain);
}

// A drum struck in the field carries its room's echoes; the engine sounds each later, from its side
void test_a_drum_rings_its_echoes_later() {
  static Inst in;
  in.begin(1, 0);
  in.percussion = false;
  for (int y = 0; y < ROWS; ++y) in.life.state[y * COLS + 17] = 1;  // a wall to the right
  Finger f{0, 250, 250, 30};
  in.update(&f, 1, 1000);
  in.update(nullptr, 0, 1060);
  const Events e = in.takeEvents();
  TEST_ASSERT_EQUAL_INT(1, e.hits);
  TEST_ASSERT_TRUE(e.hit[0].echoes >= 1);
  perc::Perc<4> p;
  const perc::Strike echo = perc::echoOf(e.hit[0], e.hit[0].echo[0]);
  TEST_ASSERT_TRUE(echo.level < e.hit[0].level && echo.pan > 0.5f);
  p.later(echo, 2400);  // 0.1 s at 24 kHz
  static float half[128];
  for (int b = 0; b < 2400 / 64 - 1; ++b) {
    std::memset(half, 0, sizeof(half));
    p.render(half, 64);
    for (float v : half) TEST_ASSERT_EQUAL_FLOAT(0, v);
  }
  float right = 0, left = 0;
  for (int b = 0; b < 8; ++b) {
    std::memset(half, 0, sizeof(half));
    p.render(half, 64);
    for (int i = 0; i < 64; ++i) left = std::fmax(left, std::fabs(half[2 * i])), right = std::fmax(right, std::fabs(half[2 * i + 1]));
  }
  TEST_ASSERT_TRUE(right > 0.01f && right > 2 * left);
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_a_quick_tap_sounds_its_place_and_plants_nothing);
  RUN_TEST(test_a_drag_paints_its_path_in_one_colour);
  RUN_TEST(test_the_heaviest_notes_get_the_twelve_voices);
  RUN_TEST(test_a_gone_note_frees_its_voice_after_fading);
  RUN_TEST(test_the_engine_plays_the_targets);
  RUN_TEST(test_the_melody_level_quiets_the_field);
  RUN_TEST(test_a_hold_lifted_spawns_a_glider);
  RUN_TEST(test_a_hold_is_taken_back_from_the_rhythm);
  RUN_TEST(test_a_pinch_sets_the_rate_and_a_turn_the_key);
  RUN_TEST(test_two_fingers_dragged_move_the_cells);
  RUN_TEST(test_three_fingers_swiped_exhale_the_field);
  RUN_TEST(test_two_swipes_clear_the_field);
  RUN_TEST(test_a_pinch_bends_and_springs_back);
  RUN_TEST(test_a_drag_hurries_the_pulse);
  RUN_TEST(test_a_palm_held_freezes_the_field);
  RUN_TEST(test_a_mood_sets_the_rule_and_its_sound);
  RUN_TEST(test_a_scene_comes_back_as_it_was_kept);
  RUN_TEST(test_a_scale_change_keeps_each_cell_in_the_scale);
  RUN_TEST(test_a_corner_held_opens_its_ring_and_a_lift_picks);
  RUN_TEST(test_a_touch_away_from_a_lingering_ring_closes_it);
  RUN_TEST(test_a_quick_corner_touch_reaches_the_field_as_a_tap);
  RUN_TEST(test_resting_on_a_scene_slot_keeps_the_field_there);
  RUN_TEST(test_births_ring_as_grains_eight_at_most);
  RUN_TEST(test_the_breath_thumps_on_its_first_generation_when_busy);
  RUN_TEST(test_a_midi_note_plants_its_colour_in_its_register);
  RUN_TEST(test_cc1_sets_the_rate_on_a_log_scale);
  RUN_TEST(test_the_shimmer_rings_on_and_falls_silent);
  RUN_TEST(test_the_grain_pool_drops_the_quietest);
  RUN_TEST(test_the_sound_ring_has_knobs_a_crossing_finger_leaves_be);
  RUN_TEST(test_a_fader_sets_the_rate_as_cc1_does);
  RUN_TEST(test_gestures_say_what_they_did);
  RUN_TEST(test_the_voice_takes_the_loudest_notes);
  RUN_TEST(test_the_voice_and_scale_corners_have_knobs_and_buttons);
  RUN_TEST(test_the_field_moves_the_macros);
  RUN_TEST(test_the_scan_line_strikes_births_and_thumps);
  RUN_TEST(test_every_body_rings_and_falls_silent);
  RUN_TEST(test_steady_taps_start_the_drums);
  RUN_TEST(test_drums_play_while_drumming_and_while_loops_go_on);
  RUN_TEST(test_uneven_taps_sound_but_start_nothing);
  RUN_TEST(test_a_drum_hit_blends_the_corners_by_where_it_lands);
  RUN_TEST(test_how_a_part_is_played_gives_its_role);
  RUN_TEST(test_hits_pull_the_beat_and_drumming_ends);
  RUN_TEST(test_every_doing_has_a_gesture_and_an_effect);
  RUN_TEST(test_moss_lets_a_spawn_blast);
  RUN_TEST(test_left_alone_the_field_dissolves_and_the_loops_fade);
  RUN_TEST(test_a_played_pattern_plays_on_the_moment_you_stop);
  RUN_TEST(test_an_unrepeated_hit_is_left_out_of_the_loop);
  RUN_TEST(test_a_beat_stopped_mid_bar_plays_on);
  RUN_TEST(test_a_loose_steady_kick_plays_on_in_time);
  RUN_TEST(test_the_dream_zooms_on_without_a_jump);
  RUN_TEST(test_a_repeated_pattern_drops_its_cluster_while_you_play);
  RUN_TEST(test_a_tapped_rhythm_becomes_a_cluster_of_rhythm_cells);
  RUN_TEST(test_a_cell_born_of_rhythm_cells_joins_their_cluster);
  RUN_TEST(test_evolve_varies_a_cluster_and_a_double_swipe_clears_it);
  RUN_TEST(test_the_room_answers_from_the_walls);
  RUN_TEST(test_a_drum_rings_its_echoes_later);
  return UNITY_END();
}
