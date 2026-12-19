// The handset's screenshots for its page on the homepage (web/site): the shell's own code
// (src/shell/shell.h, src/band.h) on the desktop, the start screen pushed, then each app opened
// from home and left to play for two seconds before its picture is taken, as the panel gets it.
//
//   g++ -std=c++17 -O2 -I ../../lib/microcell_core/src -I src tools/shots.cpp -o /tmp/shots
//   mkdir -p /tmp/shots && /tmp/shots /tmp/shots
//
// writes home.ppm and one <app>.ppm for each app (phone.ppm, arcade.ppm ...).
#include <cctype>
#include <cstdio>
#include <cstring>
#include <string>

#include "shell/shell.h"

using namespace cellphone;

namespace {

class DeskHost : public Host {
public:
  uint8_t bytes[groove::SIM_SLOTS][groove::SIM_BYTES];
  bool slots[groove::SIM_SLOTS] = {true, false, false, false};
  DeskHost() { groove::pack(groove::freshSim(), bytes[0]); }
  bool loadSim(int slot, groove::Sim& out) override { return slots[slot] && groove::unpack(bytes[slot], out); }
  bool saveSim(int slot, const groove::Sim& s) override {
    groove::pack(s, bytes[slot]);
    return slots[slot] = true;
  }
  void keep(const groove::Sim&, int) override {}
  void runTest() override {}
  int load() override { return 38; }
  const char* about(int) override { return nullptr; }
};

uint16_t frameBuf[SCREEN_W * SCREEN_H];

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

// A home card's centre, as shell_walk.cpp taps it; BACK is the bar's first soft key.
constexpr int cardCx(int i) { return (1 + (i % 3) * 10) * 8 + 36; }
constexpr int cardCy(int i) { return (7 + (i / 3) * 10) * 8 + 40; }
constexpr int BACKX = 36, BACKY = 38 * 8 + 4;

}  // namespace

int main(int argc, char** argv) {
  const std::string out = argc > 1 ? argv[1] : ".";
  static tiles::Chr chr;
  tiles::ink(chr);
  static Ppu ppu;
  static cellphone::Band band;
  DeskHost host;
  // every track's demo, so each app's screen has its part playing
  for (int r = 0; r < groove::ROLE_COUNT; ++r) groove::demoPattern(groove::Role(r), band.sim.tracks[r].pattern);
  band.begin();
  static Shell shell(ppu, chr, band, host);
  shell.begin(0);

  int16_t block[cellphone::Band::BLOCK];
  int f = 0;
  uint64_t samples = 0;
  // `frames` frames, the finger down at (x, y) for the first three when `tap`
  auto run = [&](int frames, bool tap = false, int x = 0, int y = 0) {
    for (int i = 0; i < frames; ++i, ++f) {
      const uint32_t ms = uint32_t(f * 1000 / 30);
      for (uint64_t until = uint64_t(f + 1) * cellphone::Band::RATE / 30; samples < until;) {
        const size_t n = size_t(until - samples < cellphone::Band::BLOCK ? until - samples : cellphone::Band::BLOCK);
        band.render(block, n);
        samples += n;
      }
      shell.touch(tap && i < 3, x, y, ms);
      shell.frame(ms);
      ppu.flush([](int x0, int y0, int w, int h, const uint16_t* px) {
        for (int j = 0; j < h; ++j) memcpy(frameBuf + (y0 + j) * SCREEN_W + x0, px + j * w, size_t(w) * 2);
      });
    }
  };
  run(40);
  run(60, true, 120, 200);  // push the start screen
  writePpm(out + "/home.ppm");
  for (int a = 0; a < APP_COUNT; ++a) {
    run(60, true, cardCx(a), cardCy(a));
    std::string name = APPS[a].name;
    for (char& c : name) c = char(std::tolower(static_cast<unsigned char>(c)));
    writePpm(out + "/" + name + ".ppm");
    printf("%s.ppm\n", name.c_str());
    run(30, true, BACKX, BACKY);
  }
  return 0;
}
