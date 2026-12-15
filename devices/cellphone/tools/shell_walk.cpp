// The shell on the desktop: the handset's own code (src/shell/shell.h, src/band.h) driven by a
// scripted finger at 30 frames a second, with the band playing. Each frame is pushed through
// Ppu::flush() into a frame buffer as the panel gets it and checked against a full render (a
// difference is a bug); the mix is written as a WAV, so what is seen and heard is the firmware's.
//
//   g++ -std=c++17 -O2 -I ../../lib/microcell_core/src -I src tools/shell_walk.cpp -o /tmp/shell_walk
//   mkdir -p /tmp/shell && /tmp/shell_walk /tmp/shell
//
// writes frame-NNNN.ppm (every other frame of the script, then one a second), groove.wav, and prints each frame's pushed cells.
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
  int still = 0;  // frames held still before it moves
};
// Cells: a home card's centre, an app screen's step, a soft key.
constexpr int cardCx(int i) { return (1 + (i % 3) * 10) * 8 + 36; }
constexpr int cardCy(int i) { return (7 + (i / 3) * 10) * 8 + 40; }
// The phone's keys, its soft keys under the LCD, and the bar's three buttons.
constexpr int keyCx(int k) { return (2 + (k % 3) * 9 + 4) * 8; }
constexpr int keyCy(int k) { return (15 + (k / 3) * 5 + 2) * 8; }
constexpr int SOFT_Y = 13 * 8 + 4, SOFT_NUMBER = 40, SOFT_DIALTONE = 120, SOFT_STORE = 192;
constexpr int BAR_Y = 38 * 8 + 4, BAR_LEFT = 36, BAR_MID = 120, BAR_RIGHT = 210;
const Touch SCRIPT[] = {
    {40, 43, 120, 200, 120, 200, "push the start screen"},
    {75, 78, cardCx(0), cardCy(0), cardCx(0), cardCy(0), "tap PHONE"},
    {100, 103, keyCx(0), keyCy(0), 0, 0, "dial 1"},
    {108, 111, keyCx(9), keyCy(9), 0, 0, "dial * (accent)"},
    {116, 119, keyCx(4), keyCy(4), 0, 0, "dial 5"},
    {124, 127, keyCx(11), keyCy(11), 0, 0, "dial # (slide)"},
    {132, 135, keyCx(10), keyCy(10), 0, 0, "dial 0 (rest)"},
    {140, 143, keyCx(2), keyCy(2), 0, 0, "dial 3"},
    {148, 151, keyCx(7), keyCy(7), 0, 0, "dial 8"},
    {156, 159, keyCx(9), keyCy(9), 0, 0, "dial * (accent)"},
    {175, 178, BAR_RIGHT, BAR_Y, 0, 0, "CALL"},
    {215, 218, SOFT_STORE, SOFT_Y, 0, 0, "STORE"},
    {230, 233, keyCx(6), keyCy(6), 0, 0, "on 7: AUNT"},
    {270, 300, keyCx(1), keyCy(1), 0, 0, "hold 2: speed dial PIZZA"},
    {330, 360, 80, 50, 80, 50, "hold the LCD: a crack (stutter)"},
    {380, 420, 180, 60, 150, 40, "hold the LCD right: a crack (low-pass), dragged", 20},
    {440, 470, 172, 54, 160, 70, "hold it again: wider, shifted", 10},
    {490, 520, 220, 90, 220, 40, "turn the contrast wheel up"},
    {540, 543, SOFT_DIALTONE, SOFT_Y, 0, 0, "DIALTONE"},
    {570, 620, 30, 180, 100, 140, "drag TONE: cutoff and resonance up"},
    {640, 690, 200, 140, 150, 180, "drag RING: shorter, less envelope"},
    {705, 708, 120, 240, 0, 0, "LINE 2"},
    {740, 743, BAR_MID, BAR_Y, 0, 0, "FIX SCREEN"},
    {760, 763, SOFT_NUMBER, SOFT_Y, 0, 0, "NUMBER"},
    {790, 793, BAR_MID, BAR_Y, 0, 0, "HOME"},
    {820, 823, cardCx(2), cardCy(2), cardCx(2), cardCy(2), "tap LAB"},
    {850, 852, (7 + 6 + 1) * 8 + 4, 8 * 8 + 4, 0, 0, "a kick on step 7"},
    {870, 872, BAR_LEFT, BAR_Y, 0, 0, "BACK"},
    {900, 915, cardCx(3), cardCy(3), cardCx(3), cardCy(3) - 40, "drag DANCE up: louder"},
    {935, 975, 60, 28, 90, 20, "hold the top block: a crack on home", 20},
    {990, 993, cardCx(6), cardCy(6), cardCx(6), cardCy(6), "tap OPTIONS"},
    {1020, 1023, BAR_MID, BAR_Y, 0, 0, "HOME"},
    {1050, 1052, BAR_MID, BAR_Y, 0, 0, "FIX SCREEN"},
    {1070, 1072, BAR_RIGHT, BAR_Y, 0, 0, "SLEEP: a cadence, then every app asleep"},
};
constexpr int SCRIPT_END = 1300;
constexpr int FRAMES = SCRIPT_END + 30 * 3;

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
      const int k = f - t.at - t.still < 0 ? 0 : f - t.at - t.still, n = t.until - t.at - t.still;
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
    if ((f < SCRIPT_END && f % 2 == 0) || f % 30 == 0) {
      char name[32];
      snprintf(name, sizeof name, "/frame-%04d.ppm", f);
      writePpm(out + name);
    }
  }
  writeWav(out + "/groove.wav", audio, cellphone::Band::RATE);
  printf("%d frames: %ld cells pushed on average (%ld%%), %d at most after the first; %d frames wrong; groove kept %d times\n", FRAMES,
         cellsTotal / FRAMES, cellsTotal * 100 / FRAMES / (COLS * ROWS), cellsMax, bad, host.keeps);
  printf("bass pattern %02x %02x %02x %02x, cutoff %d, decay %d\n", band.sim.tracks[0].pattern[0], band.sim.tracks[0].pattern[1],
         band.sim.tracks[0].pattern[2], band.sim.tracks[0].pattern[3], band.sim.tracks[0].knob[0], band.sim.tracks[0].knob[3]);
  printf("contacts used %d%d%d%d%d%d%d%d%d\n", band.sim.book[0].used, band.sim.book[1].used, band.sim.book[2].used, band.sim.book[3].used,
         band.sim.book[4].used, band.sim.book[5].used, band.sim.book[6].used, band.sim.book[7].used, band.sim.book[8].used);
  printf("tempo now %d, DANCE level %d, LAB step 3 %d, cracks %d, apps closed at the end %d %d %d %d %d %d\n", band.sim.settings.bpm,
         band.sim.tracks[3].level, band.sim.tracks[2].pattern[2], shell.cracks(), band.closed(0), band.closed(1), band.closed(2),
         band.closed(3), band.closed(4), band.closed(5));
  return bad ? 1 : 0;
}
