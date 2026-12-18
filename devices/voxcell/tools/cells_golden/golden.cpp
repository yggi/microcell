// cells' saw bass, one key, rendered by src/cells_note.h and compared with cells' own render (ref.mjs):
// the difference's RMS under the reference's, in dB. Passes at -80 dB or lower.
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

#include "../../src/cells_note.h"

using namespace voxcell::cellsport;

int main(int argc, char** argv) {
  const std::string dir = argc > 1 ? argv[1] : ".";
  FILE* f = std::fopen((dir + "/note.txt").c_str(), "r");
  if (!f) return std::printf("no note.txt in %s\n", dir.c_str()), 2;
  double frames, t0, gate, freq, level, a, d, s, r;
  EnvTrack lpf;
  float lpq;
  if (std::fscanf(f, "%lf %lf %lf %lf %lf %lf %lf %lf %lf %f %f %f %f %f %f %f", &frames, &t0, &gate, &freq, &level, &a, &d, &s,
                  &r, &lpf.from, &lpf.peak, &lpf.attack, &lpf.decay, &lpf.sustain, &lpf.release, &lpq) != 16)
    return std::printf("note.txt unreadable\n"), 2;
  std::fclose(f);
  const int n = static_cast<int>(frames);
  std::vector<float> ref(n);
  f = std::fopen((dir + "/ref.f32").c_str(), "rb");
  if (!f || std::fread(ref.data(), 4, n, f) != static_cast<size_t>(n)) return std::printf("ref.f32 unreadable\n"), 2;
  std::fclose(f);

  static float tables[LEVELS * TABLE];
  static double scratch[2 * TABLE];
  Wave saw;
  saw.build(Builtin::Sawtooth, tables, scratch);
  Voice<4> v;
  v.wave = &saw;
  v.lpq = lpq;
  Note& note = v.press(t0, static_cast<float>(freq), static_cast<float>(level), a, d, s, r);
  schedule(v.lpf, lpf, t0, 600);  // held, as a key pressed lays it (realize.ts HELD)
  std::vector<float> out(n, 0.0f);
  const int gateFrame = static_cast<int>(std::lround(gate * 48000));
  v.render(out.data(), gateFrame);
  v.letGo(note, gate, &lpf);
  v.render(out.data() + gateFrame, n - gateFrame);

  double e2 = 0, r2 = 0, worst = 0;
  for (int i = 0; i < n; ++i) {
    const double e = static_cast<double>(out[i]) - ref[i];
    e2 += e * e, r2 += static_cast<double>(ref[i]) * ref[i];
    worst = std::fmax(worst, std::fabs(e));
  }
  const double db = 10 * std::log10(e2 / r2);
  std::printf("cells_note vs cells: difference %.1f dB under the reference, worst sample %.2g\n", db, worst);
  return db <= -80 ? 0 : 1;
}
