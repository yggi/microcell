// cells' own renders of struck resonators (bodies.ts) against instrument.h's: the same keys at the same frames, the
// loudness of the two fitted by one number for all cases (a device's level is its own), the rest held to a limit.
//   bodies <folder of bodies.ts>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <sstream>
#include <string>
#include <vector>

#include "microcell/cells/instrument.h"

namespace {
constexpr double RATE = 48000, LIMIT_DB = -70;
constexpr size_t BLOCK = 64;
std::string slurp(const std::string& path) {
  std::ifstream f(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(f), {}};
}
}  // namespace

int main(int argc, char** argv) {
  if (argc < 2) return 2;
  const std::string dir = argv[1];
  std::ifstream cases(dir + "/cases.txt");
  std::string line;
  int bad = 0, count = 0;
  double level = 0;
  while (std::getline(cases, line)) {
    std::istringstream in(line);
    std::string id;
    struct Event {
      size_t frame;
      int note;
      std::string knob;
      float value;
    };
    std::vector<Event> events;
    size_t n = 0;
    double gain = 1;
    in >> id >> gain >> n;
    for (size_t i = 0; i < n; i++) {
      Event e{0, 0, "", 0};
      double at;
      in >> e.note >> at, e.frame = static_cast<size_t>(std::lround(at * RATE)), events.push_back(e);
    }
    in >> n;
    for (size_t i = 0; i < n; i++) {
      Event e{0, 0, "", 0};
      double at;
      in >> e.knob >> at >> e.value, e.frame = static_cast<size_t>(std::lround(at * RATE)), events.push_back(e);
    }
    const std::string code = slurp(dir + "/" + id + ".bin"), raw = slurp(dir + "/" + id + ".f32");
    std::vector<float> want(raw.size() / 4), got(want.size());
    for (size_t i = 0; i < want.size(); i++) std::memcpy(&want[i], raw.data() + 4 * i, 4);
    mc::cells::Instrument inst;
    count++;
    if (!inst.begin(reinterpret_cast<const uint8_t*>(code.data()), code.size(), RATE)) {
      std::printf("%s: %s\n", id.c_str(), inst.why().c_str()), bad++;
      continue;
    }
    for (size_t at = 0; at < got.size();) {
      size_t m = std::min(BLOCK, got.size() - at);
      for (const Event& e : events) {
        if (e.frame > at) m = std::min(m, e.frame - at);
        if (e.frame != at) continue;
        mc::cells::Instrument::Key key;
        if (e.knob.empty()) inst.press(e.note, 1, &key);
        for (int k = 0; k < inst.knobs(); k++)
          if (e.knob == inst.knobName(k)) inst.turn(k, e.value);
      }
      inst.render(got.data() + at, m), at += m;
    }
    double gg = 0, gw = 0, ww = 0;
    for (size_t i = 0; i < got.size(); i++) gg += double(got[i]) * got[i], gw += double(got[i]) * want[i], ww += double(want[i]) * want[i];
    if (!level) level = gg > 0 ? gain * gw / gg : 1;
    double off = 0;
    for (size_t i = 0; i < got.size(); i++) off += std::pow(level / gain * got[i] - want[i], 2);
    const double db = 10 * std::log10(off / ww + 1e-30);
    std::printf("%s: %.1f dB of cells' (level %.4f)\n", id.c_str(), db, gain * gw / gg);
    if (!(db < LIMIT_DB)) bad++;
  }
  std::printf("%d of %d resonators as cells renders them\n", count - bad, count);
  return bad || !count ? 1 : 0;
}
