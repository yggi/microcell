#include <unity.h>

#include <cmath>
#include <cstdlib>
#include <vector>

#include <microcell/chip/chip.h>
#include <microcell/chip/macro.h>

using namespace mc::chip;

static std::vector<int16_t> render(Chip& c, size_t n) {
  std::vector<int16_t> out(n);
  c.render(out.data(), n);
  return out;
}

// Rising zero crossings over a buffer: a pitch counter.
static int risingCrossings(const std::vector<int16_t>& b) {
  int n = 0;
  for (size_t i = 1; i < b.size(); ++i) if (b[i - 1] < 0 && b[i] >= 0) ++n;
  return n;
}

void setUp() {}
void tearDown() {}

void test_silence_is_exact_zero() {
  Chip c;
  auto b = render(c, 4000);
  for (int16_t s : b) TEST_ASSERT_EQUAL_INT16(0, s);
}

void test_a440_pulse_is_in_tune() {
  Chip c;
  c.setMelodyParam(MP_DUTY, 0.5f);
  c.setMelodyParam(MP_SUSTAIN, 15);
  c.noteOn(69, 127);
  auto b = render(c, SAMPLE_RATE);
  TEST_ASSERT_INT_WITHIN(1, 440, risingCrossings(b));
}

void test_every_wave_sounds_and_stays_in_range() {
  for (uint8_t w = 0; w < WAVE_COUNT; ++w) {
    Chip c;
    c.setMelodyParam(MP_WAVE, w);
    c.setMelodyParam(MP_SUSTAIN, 15);
    c.noteOn(60, 127);
    auto b = render(c, 8000);
    int peak = 0;
    for (int16_t s : b) peak = std::max(peak, std::abs(static_cast<int>(s)));
    TEST_ASSERT_TRUE_MESSAGE(peak > 1000, "wave is silent");
  }
}

void test_noise_registers_have_their_periods() {
  uint16_t r = 0x7FFF;
  int n = 0;
  do { r = lfsrStep(r, true); ++n; } while (r != 0x7FFF && n < 40000);
  TEST_ASSERT_EQUAL_INT(93, n);
  r = 1; n = 0;
  do { r = lfsrStep(r, false); ++n; } while (r != 1 && n < 40000);
  TEST_ASSERT_EQUAL_INT(32767, n);
}

void test_frame_clock_counts_60_and_50_a_second() {
  Chip c;
  render(c, SAMPLE_RATE);
  TEST_ASSERT_EQUAL_UINT32(60, c.frames());
  Chip d;
  d.setFrameClock(CLOCK_50);
  render(d, SAMPLE_RATE * 2);
  TEST_ASSERT_EQUAL_UINT32(100, d.frames());
}

void test_midi_clock_steps_frames_and_falls_back_when_it_stops() {
  Chip c;
  c.setFrameClock(CLOCK_MIDI);
  for (int i = 0; i < 5; ++i) { c.clockPulse(); render(c, 100); }
  TEST_ASSERT_EQUAL_UINT32(5, c.frames());
  render(c, SAMPLE_RATE / 4 + SAMPLE_RATE);  // no pulses: a quarter second, then 60 Hz again
  TEST_ASSERT_UINT32_WITHIN(2, 5 + 60, c.frames());
}

void test_arp_steps_a_major_chord_at_frame_speed() {
  Chip c;
  c.setMelodyParam(MP_ARP, 3);       // major
  c.setMelodyParam(MP_ARP_SPEED, 1);
  c.setMelodyParam(MP_SUSTAIN, 15);
  c.noteOn(60, 127);
  const uint32_t frame = SAMPLE_RATE / 60;
  std::vector<int> seen;
  for (int f = 0; f < 6; ++f) {
    render(c, frame);
    seen.push_back(static_cast<int>(std::lround(c.voicePitch(0))));
  }
  // one step a frame through 0, 4, 7
  for (size_t i = 1; i < seen.size(); ++i) TEST_ASSERT_NOT_EQUAL(seen[i - 1], seen[i]);
  for (int p : seen) TEST_ASSERT_TRUE(p == 60 || p == 64 || p == 67);
}

void test_held_chord_arpeggiates_on_one_voice() {
  Chip c;
  c.setMelodyParam(MP_PLAY_MODE, PLAY_CHORD_ARP);
  c.setMelodyParam(MP_ARP_SPEED, 1);
  c.setMelodyParam(MP_SUSTAIN, 15);
  c.noteOn(60, 127);
  c.noteOn(63, 127);
  c.noteOn(67, 127);
  bool seen[3] = {false, false, false};
  for (int f = 0; f < 6; ++f) {
    render(c, SAMPLE_RATE / 60);
    const int p = static_cast<int>(std::lround(c.voicePitch(0)));
    if (p == 60) seen[0] = true;
    if (p == 63) seen[1] = true;
    if (p == 67) seen[2] = true;
    TEST_ASSERT_FALSE(c.voiceAt(1).m.active);
  }
  TEST_ASSERT_TRUE(seen[0] && seen[1] && seen[2]);
}

void test_envelope_steps_and_releases_in_frames() {
  Chip c;
  c.setMelodyParam(MP_ATTACK, 0);
  c.setMelodyParam(MP_SUSTAIN, 15);
  c.setMelodyParam(MP_RELEASE, 10);
  c.noteOn(60, 127);
  render(c, 64);
  TEST_ASSERT_EQUAL_INT(15, c.voiceLevel(0));
  c.noteOff(60);
  render(c, SAMPLE_RATE / 60 * 5);
  TEST_ASSERT_TRUE(c.voiceAt(0).m.active);
  render(c, SAMPLE_RATE / 60 * 7);
  TEST_ASSERT_FALSE(c.voiceAt(0).m.active);
}

void test_poly_steals_the_oldest_of_its_voices() {
  Chip c;
  c.setMelodyVoices(3);
  c.setMelodyParam(MP_SUSTAIN, 15);
  c.noteOn(60, 100);
  c.noteOn(62, 100);
  c.noteOn(64, 100);
  c.noteOn(65, 100);
  TEST_ASSERT_EQUAL_UINT8(65, c.voiceAt(0).m.note);
  TEST_ASSERT_FALSE(c.voiceAt(3).m.active);  // the rhythm's voice stays free
}

void test_hit_borrows_a_melody_voice_and_the_music_resumes() {
  Chip c;
  c.setMelodyVoices(4);
  c.setSteal(STEAL_LAST);
  c.setMelodyParam(MP_SUSTAIN, 15);
  for (uint8_t n : {60, 64, 67, 71}) c.noteOn(n, 100);
  c.hit(42, 127);  // closed hat: a few frames
  TEST_ASSERT_TRUE(c.voiceAt(3).h.active);
  render(c, 64);
  TEST_ASSERT_TRUE(c.voiceAt(3).rhythmBus);
  render(c, SAMPLE_RATE / 2);
  TEST_ASSERT_FALSE(c.voiceAt(3).h.active);
  TEST_ASSERT_TRUE(c.voiceAt(3).m.active);
  TEST_ASSERT_FALSE(c.voiceAt(3).rhythmBus);
}

void test_own_voices_only_never_touches_the_melody() {
  Chip c;
  c.setMelodyVoices(4);
  c.setSteal(STEAL_OWN);
  c.noteOn(60, 100);
  c.hit(36, 127);
  for (uint8_t i = 0; i < VOICES; ++i) TEST_ASSERT_FALSE(c.voiceAt(i).h.active);
}

void test_echo_plays_the_note_again_frames_later() {
  Chip c;
  c.setMelodyParam(MP_PLAY_MODE, PLAY_ECHO);
  c.setMelodyParam(MP_ECHO_DELAY, 6);
  c.setMelodyParam(MP_SUSTAIN, 15);
  c.noteOn(72, 127);
  render(c, SAMPLE_RATE / 60 * 4);
  TEST_ASSERT_FALSE(c.voiceAt(1).m.active);
  render(c, SAMPLE_RATE / 60 * 4);
  TEST_ASSERT_TRUE(c.voiceAt(1).m.active);
  TEST_ASSERT_EQUAL_UINT8(72, c.voiceAt(1).m.note);
  TEST_ASSERT_TRUE(c.voiceAt(1).m.echo);
}

void test_every_kit_and_effect_sounds_then_ends() {
  for (uint8_t k = 0; k < KIT_COUNT; ++k) {
    for (uint8_t note : {36, 38, 39, 42, 46, 45, 48, 49, 60, 61, 62, 63, 64, 65, 66, 67, 68, 69, 70, 71}) {
      Chip c;
      c.setRhythmParam(RP_KIT, k);
      c.hit(note, 127);
      auto b = render(c, SAMPLE_RATE * 4);
      int peak = 0;
      for (int16_t s : b) peak = std::max(peak, std::abs(static_cast<int>(s)));
      TEST_ASSERT_TRUE_MESSAGE(peak > 500, "hit is silent");
      for (uint8_t i = 0; i < VOICES; ++i) TEST_ASSERT_FALSE_MESSAGE(c.voiceAt(i).h.active, "hit never ends");
    }
  }
}

void test_render_is_deterministic() {
  auto play = [] {
    Chip c;
    c.setMelodyParam(MP_WAVE, NOISE);
    c.setMelodyParam(MP_FILTER, FILTER_LP);
    c.noteOn(60, 100);
    c.hit(38, 100);
    return render(c, 20000);
  };
  TEST_ASSERT_TRUE(play() == play());
}

void test_worst_case_stays_in_range() {
  Chip c;
  c.setMelodyVoices(4);
  c.setVolume(1);
  c.setMelodyParam(MP_FILTER, FILTER_BP);
  c.setMelodyParam(MP_RESONANCE, 1);
  c.setMelodyParam(MP_LEVEL, 1);
  c.setMelodyParam(MP_SUSTAIN, 15);
  c.setMelodyParam(MP_WAVE, SAW);
  for (uint8_t n : {24, 36, 48, 60}) c.noteOn(n, 127);
  c.setOutput(OUT_PIEZO_BRIDGED);
  auto b = render(c, SAMPLE_RATE);
  int peak = 0;
  for (int16_t s : b) peak = std::max(peak, std::abs(static_cast<int>(s)));
  TEST_ASSERT_TRUE(peak <= 32767 && peak > 10000);
}

// One voice at its default level: the line out near -14 dBFS RMS, a piezo near -6 dBFS.
static double rmsOf(uint8_t output) {
  Chip c;
  c.setOutput(output);
  c.noteOn(69, 127);
  auto b = render(c, SAMPLE_RATE / 2);
  double sum = 0;
  for (int16_t s : b) sum += static_cast<double>(s) * s;
  return std::sqrt(sum / b.size()) / 32767.0;
}

void test_piezo_is_driven_harder_than_the_line_out() {
  const double line = rmsOf(OUT_LINE), piezo = rmsOf(OUT_PIEZO);
  TEST_ASSERT_TRUE_MESSAGE(line > 0.15, "line out too quiet");
  TEST_ASSERT_TRUE_MESSAGE(piezo > line * 1.8, "piezo not louder than line");
}

void test_one_bit_crush_has_three_states() {
  Chip c;
  c.setCrush(1, 1);
  c.setMelodyParam(MP_WAVE, TRIANGLE);
  c.setMelodyParam(MP_SUSTAIN, 15);
  c.noteOn(60, 127);
  auto b = render(c, 8000);
  for (int16_t s : b) TEST_ASSERT_TRUE(s == 0 || s == 32767 || s == -32767);
}

void test_play_mode_change_silences_held_notes() {
  Chip c;
  c.setMelodyParam(MP_SUSTAIN, 15);
  c.setMelodyParam(MP_RELEASE, 0);
  c.noteOn(60, 100);
  c.setMelodyParam(MP_PLAY_MODE, PLAY_MONO);
  TEST_ASSERT_FALSE(c.voiceAt(0).m.active);
}

// Macros turn several parameters from the preset's values, add up on one parameter, stay in range
// and round stepped parameters.
void test_macros_turn_a_patch() {
  using namespace mc::chip;
  static const Preset base = {"Base", {{MP_CUTOFF, 0.5f}, {MP_DECAY, 20}}};
  static const Macro knob = {"KNOB", true, {{MP_CUTOFF, 0.4f}, {MP_DECAY, 20}}};
  static const Macro hand = {"HAND", false, {{MP_CUTOFF, 0.4f}, {MP_PLAY_MODE, 1.4f}, {T_BEND, 12}, {T_MOTION, 1}}};
  Patch p;
  Chip c;
  p.setPreset(&base, false);
  p.setMacro(0, &knob);
  p.setMacro(1, &hand);
  TEST_ASSERT_TRUE(p.apply(c));
  TEST_ASSERT_FLOAT_WITHIN(1e-4f, 0.5f, c.melodyParam(MP_CUTOFF));  // as built: the knob centred, no hand
  TEST_ASSERT_FALSE(p.apply(c));                                    // nothing changed: nothing written
  p.setAmount(0, 1.0f);
  p.apply(c);
  TEST_ASSERT_FLOAT_WITHIN(1e-4f, 0.9f, c.melodyParam(MP_CUTOFF));
  TEST_ASSERT_FLOAT_WITHIN(1e-4f, 40.0f, c.melodyParam(MP_DECAY));
  p.setAmount(1, 1.0f);  // both on the cutoff: added, then held in range
  p.apply(c);
  TEST_ASSERT_FLOAT_WITHIN(1e-4f, 1.0f, c.melodyParam(MP_CUTOFF));
  TEST_ASSERT_EQUAL_FLOAT(1.0f, c.melodyParam(MP_PLAY_MODE));  // 1.4 rounded: mono
  TEST_ASSERT_FLOAT_WITHIN(1e-4f, 1.0f, c.motionMacro());
  TEST_ASSERT_EQUAL_FLOAT(12.0f, c.melodyParam(MP_BEND_RANGE));
  p.setAmount(0, 0.0f), p.setAmount(1, 0.0f);
  p.apply(c);
  TEST_ASSERT_FLOAT_WITHIN(1e-4f, 0.1f, c.melodyParam(MP_CUTOFF));
  TEST_ASSERT_FLOAT_WITHIN(1e-4f, 0.0f, c.melodyParam(MP_DECAY));
  TEST_ASSERT_EQUAL_FLOAT(0.0f, c.melodyParam(MP_PLAY_MODE));
  // a rhythm patch: its parameters, the melody's left alone
  static const Preset kit = {"Kit", {{RP_KIT, 2}}};
  static const Macro coil = {"COIL", true, {{RHYTHM_TARGET + RP_PITCH, 12}, {T_PUNCH, 1}}};
  Patch r;
  r.setPreset(&kit, true);
  r.setMacro(0, &coil);
  r.setAmount(0, 0.75f);
  r.apply(c);
  TEST_ASSERT_EQUAL_FLOAT(2.0f, c.rhythmParam(RP_KIT));
  TEST_ASSERT_FLOAT_WITHIN(1e-4f, 6.0f, c.rhythmParam(RP_PITCH));
  TEST_ASSERT_FLOAT_WITHIN(1e-4f, 0.5f, c.punchMacro());
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_silence_is_exact_zero);
  RUN_TEST(test_a440_pulse_is_in_tune);
  RUN_TEST(test_every_wave_sounds_and_stays_in_range);
  RUN_TEST(test_noise_registers_have_their_periods);
  RUN_TEST(test_frame_clock_counts_60_and_50_a_second);
  RUN_TEST(test_midi_clock_steps_frames_and_falls_back_when_it_stops);
  RUN_TEST(test_arp_steps_a_major_chord_at_frame_speed);
  RUN_TEST(test_held_chord_arpeggiates_on_one_voice);
  RUN_TEST(test_envelope_steps_and_releases_in_frames);
  RUN_TEST(test_poly_steals_the_oldest_of_its_voices);
  RUN_TEST(test_hit_borrows_a_melody_voice_and_the_music_resumes);
  RUN_TEST(test_own_voices_only_never_touches_the_melody);
  RUN_TEST(test_echo_plays_the_note_again_frames_later);
  RUN_TEST(test_every_kit_and_effect_sounds_then_ends);
  RUN_TEST(test_render_is_deterministic);
  RUN_TEST(test_worst_case_stays_in_range);
  RUN_TEST(test_piezo_is_driven_harder_than_the_line_out);
  RUN_TEST(test_one_bit_crush_has_three_states);
  RUN_TEST(test_play_mode_change_silences_held_notes);
  RUN_TEST(test_macros_turn_a_patch);
  return UNITY_END();
}
