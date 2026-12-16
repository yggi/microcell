// The bench's pad and reverb rendered on the computer, to hear what the hardware test times:
//   g++ -std=c++17 -O2 -I src tools/render_bench.cpp -o /tmp/render_bench && /tmp/render_bench pad.wav [voices]
// 20 s at 48 kHz, stereo: the chord swells in for 12 s, then rings out through the reverb.
#include <cstdio>
#include <cstdlib>
#include <vector>

#include "bench.h"

using namespace voxcell::bench;

int main(int argc, char** argv) {
  const char* path = argc > 1 ? argv[1] : "pad.wav";
  const int voices = argc > 2 ? std::atoi(argv[2]) : 12;
  static Pad<24> pad;
  pad.start(voices, 1234);
  const size_t total = static_cast<size_t>(RATE) * 20, block = 64;
  std::vector<int16_t> pcm(total * 2);
  float buf[block * 2];
  for (size_t f = 0; f < total; f += block) {
    if (f == static_cast<size_t>(RATE) * 12) pad.releaseAll();
    // the filter breathes, as a finger moving up would open it
    const float t = static_cast<float>(f) / RATE;
    for (int v = 0; v < pad.count; ++v) pad.voice[v].setFilter(0.45f + 0.2f * std::sin(t * 0.4f + v), 0.3f);
    pad.render(buf, block);
    toPcm(buf, pcm.data() + f * 2, block, 0.9f);
  }
  FILE* out = std::fopen(path, "wb");
  if (!out) return 1;
  const uint32_t dataBytes = static_cast<uint32_t>(pcm.size() * 2), rate = static_cast<uint32_t>(RATE);
  const uint32_t riff = 36 + dataBytes, fmtLen = 16, byteRate = rate * 4;
  const uint16_t pcmFmt = 1, ch = 2, align = 4, bits = 16;
  std::fwrite("RIFF", 1, 4, out), std::fwrite(&riff, 4, 1, out), std::fwrite("WAVEfmt ", 1, 8, out);
  std::fwrite(&fmtLen, 4, 1, out), std::fwrite(&pcmFmt, 2, 1, out), std::fwrite(&ch, 2, 1, out);
  std::fwrite(&rate, 4, 1, out), std::fwrite(&byteRate, 4, 1, out), std::fwrite(&align, 2, 1, out);
  std::fwrite(&bits, 2, 1, out), std::fwrite("data", 1, 4, out), std::fwrite(&dataBytes, 4, 1, out);
  std::fwrite(pcm.data(), 2, pcm.size(), out);
  std::fclose(out);
  std::printf("%s: %d voices, 20 s\n", path, pad.count);
  return 0;
}
