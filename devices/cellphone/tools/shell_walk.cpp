// The shell on the desktop: the handset's own code (src/shell/shell.h, src/band.h) driven by a
// scripted finger at 30 frames a second, with the band playing. Each frame is pushed through
// Ppu::flush() into a frame buffer as the panel gets it and checked against a full render (a
// difference is a bug); the mix is written as a WAV, so what is seen and heard is the firmware's.
//
//   g++ -std=c++17 -O2 -I ../../lib/microcell_core/src -I src tools/shell_walk.cpp -o /tmp/shell_walk
//   mkdir -p /tmp/shell && /tmp/shell_walk /tmp/shell
//
// writes frame-NNNN.ppm (every frame), groove.wav, and prints each frame's pushed cells.
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "shell/shell.h"

using namespace cellphone;

namespace {

class FakeHost : public Host {
public:
  bool slots[groove::SIM_SLOTS] = {true, false, false, false};
  uint8_t bytes[groove::SIM_SLOTS][groove::SIM_BYTES];
  int keeps = 0;
  FakeHost() { groove::pack(groove::freshSim(), bytes[0]); }
  bool loadSim(int slot, groove::Sim& out) override { return slots[slot] && groove::unpack(bytes[slot], out); }
  bool saveSim(int slot, const groove::Sim& s) override {
    groove::pack(s, bytes[slot]);
    return slots[slot] = true;
  }
  void keep(const groove::Sim&, int) override { ++keeps; }
  void runTest() override { printf("  (the hardware test would start here)\n"); }
  int load() override { return 38; }
  const char* about(int line) override {
    static const char* const L[] = {"CELL-PHONE 0.0.0-DESK", "", "BOARD  CYD (DESKTOP)", "PANEL  NONE", "AUDIO  32 KHZ, 6 CHIPS",
                                    "VOICES 13", "LOAD   38% (MAX 41%)", "HEAP   -", nullptr};
    return line < 9 ? L[line] : nullptr;
  }
};

uint16_t frameBuf[SCREEN_W * SCREEN_H], fullBuf[SCREEN_W * SCREEN_H];

void writePpm(const std::string& path) {
  FILE* f = fopen(path.c_str(), "wb");
  fprintf(f, "P6\n%d %d\n255\n", SCREEN_W, SCREEN_H);
  for (int i = 0; i < SCREEN_W * SCREEN_H; ++i) {
    const uint16_t v = frameBuf[i];
    const uint8_t rgb[3] = {uint8_t((v >> 11) << 3 | (v >> 13)), uint8_t(((v >> 5) & 63) << 2 | ((v >> 9) & 3)), uint8_t((v & 31) << 3 | ((v >> 2) & 7))};
    fwrite(rgb, 1, 3, f);
  }
  fclose(f);
}

void writeWav(const std::string& path, const std::vector<int16_t>& s, uint32_t rate) {
  FILE* f = fopen(path.c_str(), "wb");
  const uint32_t data = uint32_t(s.size() * 2);
  auto u32 = [&](uint32_t v) { fwrite(&v, 4, 1, f); };
  auto u16 = [&](uint16_t v) { fwrite(&v, 2, 1, f); };
  fwrite("RIFF", 1, 4, f), u32(36 + data), fwrite("WAVEfmt ", 1, 8, f), u32(16), u16(1), u16(1), u32(rate), u32(rate * 2), u16(2), u16(16);
  fwrite("data", 1, 4, f), u32(data), fwrite(s.data(), 2, s.size(), f);
  fclose(f);
}

// The finger's script: from frame `at` to `until` it is down at (x, y), moving to (x2, y2).
struct Touch {
  int at, until, x, y, x2, y2;
  const char* what;
};
// Cells: a home card's centre, an app screen's step, a soft key.
constexpr int cardCx(int i) { return (1 + (i % 3) * 10) * 8 + 36; }
constexpr int cardCy(int i) { return (7 + (i / 3) * 10) * 8 + 40; }
const Touch SCRIPT[] = {
    {45, 48, cardCx(2), cardCy(2), cardCx(2), cardCy(2), "tap LAB"},
    {75, 77, (7 + 2) * 8 + 4, 12 * 8 + 4, 0, 0, "a hat on step 3"},
    {85, 87, (7 + 6 + 1) * 8 + 4, 8 * 8 + 4, 0, 0, "a kick on step 7"},
    {100, 102, 15 * 8, 26 * 8 + 4, 0, 0, "sound 2"},
    {125, 127, 2 * 8, 39 * 8 + 4, 0, 0, "BACK"},
    {150, 172, cardCx(0), cardCy(0), cardCx(0), cardCy(0), "long press PHONE: muted"},
    {190, 205, cardCx(3), cardCy(3), cardCx(3), cardCy(3) - 40, "drag DANCE up: louder"},
    {225, 227, cardCx(6), cardCy(6), cardCx(6), cardCy(6), "tap OPTIONS"},
    {250, 272, 200, 7 * 8 + 4, 200, 7 * 8 + 4, "hold TEMPO +"},
    {285, 287, 40, 28 * 8 + 4, 0, 0, "select SIM"},
    {295, 297, 200, 28 * 8 + 4, 0, 0, "SIM + : slot 2, empty"},
    {305, 307, 220, 39 * 8 + 4, 0, 0, "SAVE"},
    {330, 332, 40, 31 * 8 + 4, 0, 0, "ABOUT + TEST"},
    {365, 367, 14 * 8 + 4, 39 * 8 + 4, 0, 0, "home key"},
};
constexpr int FRAMES = 400;

}  // namespace

int main(int argc, char** argv) {
  const std::string out = argc > 1 ? argv[1] : ".";
  static tiles::Chr chr;
  tiles::ink(chr);
  static Ppu ppu;
  static cellphone::Band band;
  FakeHost host;
  band.begin();
  static Shell shell(ppu, chr, band, host);
  shell.begin(0);

  std::vector<int16_t> audio;
  int16_t block[cellphone::Band::BLOCK];
  uint64_t samples = 0;
  long cellsTotal = 0;
  int cellsMax = 0, bad = 0;
  for (int f = 0; f < FRAMES; ++f) {
    const uint32_t ms = uint32_t(f * 1000 / 30);
    // the audio of this frame
    const uint64_t until = uint64_t(f + 1) * cellphone::Band::RATE / 30;
    while (samples < until) {
      const size_t n = size_t(until - samples < cellphone::Band::BLOCK ? until - samples : cellphone::Band::BLOCK);
      band.render(block, n);
      audio.insert(audio.end(), block, block + n);
      samples += n;
    }
    // the finger
    bool down = false;
    int x = 0, y = 0;
    for (const Touch& t : SCRIPT) {
      if (f < t.at || f >= t.until) continue;
      down = true;
      const int x2 = t.x2 || t.y2 ? t.x2 : t.x, y2 = t.x2 || t.y2 ? t.y2 : t.y;
      const int k = f - t.at, n = t.until - t.at;
      x = t.x + (x2 - t.x) * k / n, y = t.y + (y2 - t.y) * k / n;
      if (f == t.at) printf("frame %d: %s\n", f, t.what);
    }
    shell.touch(down, x, y, ms);
    shell.frame(ms);
    const int cells = ppu.flush([](int x0, int y0, int w, int h, const uint16_t* px) {
      for (int j = 0; j < h; ++j) memcpy(frameBuf + (y0 + j) * SCREEN_W + x0, px + j * w, size_t(w) * 2);
    });
    for (int yy = 0; yy < SCREEN_H; ++yy) ppu.renderLine(yy, 0, SCREEN_W, fullBuf + yy * SCREEN_W);
    int diff = 0;
    for (int i = 0; i < SCREEN_W * SCREEN_H; ++i) diff += frameBuf[i] != fullBuf[i];
    if (diff) ++bad, fprintf(stderr, "frame %d: %d pixels differ from a full render\n", f, diff);
    cellsTotal += cells;
    if (f > 0 && cells > cellsMax) cellsMax = cells;
    char name[32];
    snprintf(name, sizeof name, "/frame-%04d.ppm", f);
    writePpm(out + name);
  }
  writeWav(out + "/groove.wav", audio, cellphone::Band::RATE);
  printf("%d frames: %ld cells pushed on average (%ld%%), %d at most after the first; %d frames wrong; groove kept %d times\n", FRAMES,
         cellsTotal / FRAMES, cellsTotal * 100 / FRAMES / (COLS * ROWS), cellsMax, bad, host.keeps);
  printf("tempo now %d, PHONE muted %d, DANCE level %d, LAB step 3 %d, slot %d\n", band.sim.settings.bpm, band.sim.tracks[0].mute,
         band.sim.tracks[3].level, band.sim.tracks[2].pattern[2], shell.slot());
  return bad ? 1 : 0;
}
