// vox-cell's instrument on the computer: a scripted minute of touches played through the field and
// the engine (its last six seconds finger drums), written as a WAV, with the field as PPM frames at a few moments, to hear and see the
// mapping before it is flashed.
//   g++ -std=c++17 -O2 -I src -I ../../lib/microcell_core/src tools/play_session.cpp -o /tmp/play_session
//   /tmp/play_session out/ [mood] [voice notes, 0-8]   (session.wav or session-<mood>.wav, field-<s>.ppm; mood a name of
//   instrument::MOODS, garden by default) [macros "bloom,air,glow,weight,grit" in percent: session-<mood>-<macros>.wav]
#include <chrono>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

#include "engine.h"
#include "look.h"

using namespace voxcell;
using Inst = instrument::Instrument<480>;

namespace {

// The script: what the fingers do when (seconds). One finger moves from (x0, y0) to (x1, y1) (a
// tap when quick, a hold when it lasts, a drawing when it holds `still` and then moves); two or more stand on a line through the point,
// `span` apart from first to last, turned `turn0` to `turn1` degrees, spread `span0` to `span1`.
struct Move {
  float from, to;
  int fingers;
  int x0, y0, x1, y1;
  float span0 = 0, span1 = 0, turn0 = 0, turn1 = 0;
  uint16_t size0 = 30, size1 = 30;  // contact size: pressing harder grows it
  float still = 0;                   // seconds it stays where it landed before it moves (a hold, then a drag)
};
const Move SCRIPT[] = {
    {4.0f, 4.15f, 1, 120, 400, 120, 400},                 // a tap low left: a soundcheck (its drum and note)
    {8.0f, 8.5f, 1, 360, 140, 360, 140},                  // a hold high right, let go: a glider
    {12.0f, 15.0f, 1, 40, 300, 440, 260, 0, 0, 0, 0, 30, 30, 0.4f},  // held, then a slow stroke across the middle
    {18.0f, 18.5f, 1, 240, 330, 240, 330},                // a hold in the middle: a glider
    {26.0f, 27.0f, 1, 60, 460, 420, 340, 0, 0, 0, 0, 30, 30, 0.4f},  // held, then a fast stroke low
    {30.0f, 32.0f, 2, 240, 240, 240, 240, 120, 240},      // two fingers spread: slower
    {36.0f, 38.0f, 2, 240, 240, 240, 240, 160, 160, 0, 30},  // turned: a fifth up
    {44.0f, 44.12f, 1, 200, 220, 200, 220},               // taps: soundchecks
    {45.0f, 45.15f, 1, 280, 260, 280, 260},
    {52.0f, 52.4f, 3, 240, 160, 240, 360, 200, 200},      // three fingers swiped down: the exhale
    {53.0f, 53.1f, 1, 120, 360, 120, 360},                // taps on a beat of 0.5 s: the beat, then patterns
    {53.5f, 53.6f, 1, 120, 360, 120, 360},
    {54.0f, 54.1f, 1, 120, 360, 120, 360},
    {54.5f, 54.6f, 1, 120, 360, 120, 360},
    {55.0f, 55.1f, 1, 120, 360, 120, 360},
#define VOX_DRUM_BAR(t)                                                                               \
  {t, t + 0.1f, 1, 80, 400, 80, 400}, {t + 0.25f, t + 0.35f, 1, 120, 120, 120, 120},                 \
      {t + 0.5f, t + 0.6f, 1, 400, 400, 400, 400}, {t + 0.75f, t + 0.85f, 1, 120, 120, 120, 120},      \
      {t + 1.0f, t + 1.1f, 1, 80, 400, 80, 400}, {t + 1.125f, t + 1.2f, 1, 230, 250, 230, 250},          \
      {t + 1.25f, t + 1.35f, 1, 20, 20, 20, 20}, {t + 1.5f, t + 1.6f, 1, 400, 400, 400, 400},          \
      {t + 1.75f, t + 1.85f, 1, 400, 80, 400, 80}
    VOX_DRUM_BAR(55.5f), VOX_DRUM_BAR(57.5f),             // low, high, low right, high; a soft low, a high corner, the middle
#undef VOX_DRUM_BAR
    // stopped: each part's pattern a cluster of tiles, playing on; then two fingers push the low-left one right
    {64.0f, 65.5f, 2, 70, 400, 230, 400, 30, 30},
};
// MIDI in: notes (seeds in their colour and register) and CC 1 (the rate), when (seconds)
struct Midi {
  float at;
  int note, velocity, cc1;  // cc1 < 0: a note
};
const Midi MIDI[] = {
    {40.0f, 62, 90, -1}, {40.5f, 69, 70, -1}, {41.0f, 74, 100, -1}, {41.5f, 81, 60, -1},  // D A D A, rising
    {42.0f, 0, 0, 90},                                                                   // CC 1 up: faster
    {48.0f, 0, 0, 68},                                                                   // and back
};

void ppm(const std::string& path, const Inst& in, const look::Palette<Inst>& pal) {
  FILE* f = std::fopen(path.c_str(), "wb");
  if (!f) return;
  std::fprintf(f, "P6 480 480 255\n");
  static unsigned char row[480 * 3];
  for (int y = 0; y < 480; ++y) {
    for (int x = 0; x < 480; ++x) {
      const int cx = x / Inst::CELL, cy = y / Inst::CELL, i = cy * instrument::COLS + cx;
      const bool inner = x % Inst::CELL >= 1 && x % Inst::CELL < Inst::CELL - 1 && y % Inst::CELL >= 1 && y % Inst::CELL < Inst::CELL - 1;
      // a rhythm cell: a square's rim (filled as its cluster strikes)
      const bool rim = x % Inst::CELL < 3 || x % Inst::CELL >= Inst::CELL - 3 || y % Inst::CELL < 3 || y % Inst::CELL >= Inst::CELL - 3;
      const uint32_t c = !inner ? look::GROUND : in.tileOf[i] && !rim && in.flash[i] < 128 ? look::GROUND : pal.at(in, i);
      row[3 * x] = static_cast<unsigned char>(c >> 16), row[3 * x + 1] = static_cast<unsigned char>(c >> 8), row[3 * x + 2] = static_cast<unsigned char>(c);
    }
    std::fwrite(row, 1, sizeof(row), f);
  }
  std::fclose(f);
}

}  // namespace

int main(int argc, char** argv) {
  const std::string dir = argc > 1 ? argv[1] : ".";
  static Inst in;
  static Engine engine;
  static look::Palette<Inst> pal;
  std::string mood = argc > 2 ? argv[2] : "garden";
  in.begin(20261219);
  for (int m = 0; m < instrument::MOOD_COUNT; ++m)
    if (mood == instrument::MOODS[m].name) in.setMood(m);
  pal.build(in);
  const char* why = nullptr;
  if (!engine.begin(&why)) std::fprintf(stderr, "no voice: %s\n", why);
  if (argc > 3) engine.setVoiceNotes(std::atoi(argv[3]));
  static Engine::Meter meter("sound", 1333, [] { return static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now().time_since_epoch()).count()); });
  engine.useMeter(meter);
  const uint64_t began = meter.now();
  engine.mood(in.mood());
  static living::Macros macros;  // the voice's, moved by the field as on the board
  if (argc > 4) {  // the macros' settings, "bloom,air,glow,weight,grit" in percent
    float v[living::MACROS];
    if (std::sscanf(argv[4], "%f,%f,%f,%f,%f", &v[0], &v[1], &v[2], &v[3], &v[4]) == living::MACROS)
      for (int i = 0; i < living::MACROS; ++i) macros.set[i] = macros.now[i] = v[i] / 100.0f;
  }
  uint32_t fieldSeen = 0;
  size_t nextMidi = 0;
  int grains = 0, pulses = 0, hits = 0;
  const float seconds = 70;
  const size_t total = static_cast<size_t>(48000 * seconds), block = 64;
  std::vector<int16_t> pcm(total * 2);
  float buf[block * 2];
  const int shots[] = {9, 16, 24, 40, 58, 63, 67};
  size_t nextShot = 0;
  uint32_t lastLoop = 0;
  for (size_t f = 0; f < total; f += block) {
    const uint32_t ms = static_cast<uint32_t>(f * 1000 / 48000);
    if (ms - lastLoop >= 20 || f == 0) {  // the device's loop, 50 a second
      lastLoop = ms;
      const float t = ms / 1000.0f;
      instrument::Finger fingers[5];
      int n = 0;
      for (const Move& m : SCRIPT)
        if (t >= m.from && t < m.to) {
          const float k = std::max(0.0f, (t - m.from - m.still) / (m.to - m.from - m.still));
          const float x = m.x0 + (m.x1 - m.x0) * k, y = m.y0 + (m.y1 - m.y0) * k;
          const float span = m.span0 + (m.span1 - m.span0) * k, turn = (m.turn0 + (m.turn1 - m.turn0) * k) / 57.2957795f;
          const uint16_t size = static_cast<uint16_t>(m.size0 + (m.size1 - m.size0) * k);
          n = m.fingers;
          for (int i = 0; i < n; ++i) {
            const float along = n > 1 ? span * (static_cast<float>(i) / (n - 1) - 0.5f) : 0;
            fingers[i] = {static_cast<uint8_t>(i), static_cast<int16_t>(x + along * std::cos(turn)),
                          static_cast<int16_t>(y + along * std::sin(turn)), size};
          }
        }
      const int key = in.keyVersion;
      for (; nextMidi < sizeof(MIDI) / sizeof(MIDI[0]) && t >= MIDI[nextMidi].at; ++nextMidi)
        if (MIDI[nextMidi].cc1 < 0) in.noteIn(MIDI[nextMidi].note, MIDI[nextMidi].velocity);
        else in.rateIn(MIDI[nextMidi].cc1);
      if (in.update(fingers, n, ms)) engine.set(in.voices());
      const instrument::Events e = in.takeEvents();
      grains += e.grains, pulses += e.pulse > 0 ? 1 : 0, hits += e.hits;
      engine.ring(e);
      if (in.keyVersion != key) pal.build(in);
      in.life.fade(36);
      if (in.fieldVersion != fieldSeen) fieldSeen = in.fieldVersion, macros.field(in.field, instrument::CELLS);
      macros.update(20, static_cast<float>(in.generationMs) * Inst::BREATH, in.breath(ms));
      Engine::Macros em;
      em.bloom = macros.now[0], em.air = macros.now[1], em.glow = macros.now[2], em.weight = macros.now[3], em.grit = macros.now[4];
      engine.macros(em);
      if (nextShot < sizeof(shots) / sizeof(shots[0]) && t >= shots[nextShot]) {
        ppm(dir + "/field-" + std::to_string(shots[nextShot]) + ".ppm", in, pal);
        ++nextShot;
      }
    }
    meter.blockStart();
    engine.render(buf, block);
    meter.blockEnd();
    bench::toPcm(buf, pcm.data() + f * 2, block, 0.9f);
  }
  const double took = static_cast<double>(meter.now() - began);
  const mc::rt::Report r = meter.takeNow();
  const double voiceUs = static_cast<double>(r.section[r.find("voice")].sumUs);
  std::printf("%s: %u voice notes pressed (%d at most), the voice %.1f%% of the sound's time on this computer (%.1f ms a second of sound)\n", mood.c_str(),
              static_cast<unsigned>(engine.presses()), engine.notesOfVoice(), 100.0 * voiceUs / took, took / 1000.0 / seconds);
  const std::string wav = dir + (argc > 4 ? "/session-" + mood + "-" + argv[4] + ".wav" : argc > 2 ? "/session-" + mood + ".wav" : "/session.wav");
  FILE* out = std::fopen(wav.c_str(), "wb");
  if (!out) return 1;
  const uint32_t dataBytes = static_cast<uint32_t>(pcm.size() * 2), rate = 48000;
  auto u32 = [&](uint32_t v) { std::fwrite(&v, 4, 1, out); };
  auto u16 = [&](uint16_t v) { std::fwrite(&v, 2, 1, out); };
  std::fwrite("RIFF", 1, 4, out), u32(36 + dataBytes), std::fwrite("WAVEfmt ", 1, 8, out);
  u32(16), u16(1), u16(2), u32(rate), u32(rate * 4), u16(4), u16(16);
  std::fwrite("data", 1, 4, out), u32(dataBytes);
  std::fwrite(pcm.data(), 2, pcm.size(), out);
  std::fclose(out);
  std::printf("%s: %s, %.0f s, %d generations, %d grains, %d pulses, %d strikes, %u ms a generation, key %d\n", wav.c_str(), mood.c_str(), seconds,
              in.generations, grains, pulses, hits, static_cast<unsigned>(in.generationMs), in.key);
  return 0;
}
