// vox-cell's instrument on the computer: a scripted minute of touches played through the field and
// the engine, written as a WAV, with the field as PPM frames at a few moments, to hear and see the
// mapping before it is flashed.
//   g++ -std=c++17 -O2 -I src -I ../../lib/microcell_core/src tools/play_session.cpp -o /tmp/play_session
//   /tmp/play_session out/   (session.wav, field-<s>.ppm)
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

#include "engine.h"
#include "look.h"

using namespace voxcell;
using Inst = instrument::Instrument<480>;

namespace {

// The script: what a finger does when (seconds)
struct Move {
  float from, to;
  int x0, y0, x1, y1;  // a tap when it doesn't move
};
const Move SCRIPT[] = {
    {4.0f, 4.15f, 120, 400, 120, 400},   // a tap low left
    {8.0f, 8.15f, 360, 140, 360, 140},   // a tap high right
    {12.0f, 15.0f, 40, 300, 440, 260},   // a slow stroke across the middle
    {20.0f, 20.15f, 240, 60, 240, 60},   // a tap at the top
    {26.0f, 26.6f, 60, 460, 420, 340},   // a fast stroke low
    {34.0f, 34.15f, 200, 220, 200, 220},  // taps
    {35.0f, 35.15f, 280, 260, 280, 260},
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
      const uint32_t c = inner ? pal.at(in, i) : look::GROUND;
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
  in.begin(20261219);
  pal.build(in);
  engine.begin();
  const float seconds = 60;
  const size_t total = static_cast<size_t>(48000 * seconds), block = 64;
  std::vector<int16_t> pcm(total * 2);
  float buf[block * 2];
  const int shots[] = {0, 5, 15, 30, 59};
  size_t nextShot = 0;
  uint32_t lastLoop = 0;
  for (size_t f = 0; f < total; f += block) {
    const uint32_t ms = static_cast<uint32_t>(f * 1000 / 48000);
    if (ms - lastLoop >= 20 || f == 0) {  // the device's loop, 50 a second
      lastLoop = ms;
      const float t = ms / 1000.0f;
      instrument::Finger fingers[1];
      int n = 0;
      for (const Move& m : SCRIPT)
        if (t >= m.from && t < m.to) {
          const float k = (t - m.from) / (m.to - m.from);
          fingers[0] = {0, static_cast<int16_t>(m.x0 + (m.x1 - m.x0) * k), static_cast<int16_t>(m.y0 + (m.y1 - m.y0) * k), 40};
          n = 1;
        }
      if (in.update(fingers, n, ms)) engine.set(in.voices());
      in.life.fade(36);
      if (nextShot < sizeof(shots) / sizeof(shots[0]) && t >= shots[nextShot]) {
        ppm(dir + "/field-" + std::to_string(shots[nextShot]) + ".ppm", in, pal);
        ++nextShot;
      }
    }
    engine.render(buf, block);
    bench::toPcm(buf, pcm.data() + f * 2, block, 0.9f);
  }
  FILE* out = std::fopen((dir + "/session.wav").c_str(), "wb");
  if (!out) return 1;
  const uint32_t dataBytes = static_cast<uint32_t>(pcm.size() * 2), rate = 48000;
  auto u32 = [&](uint32_t v) { std::fwrite(&v, 4, 1, out); };
  auto u16 = [&](uint16_t v) { std::fwrite(&v, 2, 1, out); };
  std::fwrite("RIFF", 1, 4, out), u32(36 + dataBytes), std::fwrite("WAVEfmt ", 1, 8, out);
  u32(16), u16(1), u16(2), u32(rate), u32(rate * 4), u16(4), u16(16);
  std::fwrite("data", 1, 4, out), u32(dataBytes);
  std::fwrite(pcm.data(), 2, pcm.size(), out);
  std::fclose(out);
  std::printf("%s/session.wav: %.0f s, %d generations\n", dir.c_str(), seconds, in.generations);
  return 0;
}
