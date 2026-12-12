// Renders every ChipCell preset and kit to a WAV file, on the computer, with the same engine the
// firmware runs: hear a change before flashing it.
//
//   g++ -std=c++17 -O2 -I ../../lib/microcell_core/src tools/render_demos.cpp -o /tmp/render_demos
//   /tmp/render_demos out/          (from devices/chipcell)
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "../src/controls.h"

using namespace chipcell;

static void writeWav(const std::string& path, const std::vector<int16_t>& s) {
  FILE* f = std::fopen(path.c_str(), "wb");
  if (!f) { std::perror(path.c_str()); return; }
  const uint32_t rate = SAMPLE_RATE, bytes = static_cast<uint32_t>(s.size() * 2);
  auto u32 = [&](uint32_t v) { std::fwrite(&v, 4, 1, f); };
  auto u16 = [&](uint16_t v) { std::fwrite(&v, 2, 1, f); };
  std::fwrite("RIFF", 1, 4, f); u32(36 + bytes); std::fwrite("WAVEfmt ", 1, 8, f);
  u32(16); u16(1); u16(1); u32(rate); u32(rate * 2); u16(2); u16(16);
  std::fwrite("data", 1, 4, f); u32(bytes);
  std::fwrite(s.data(), 2, s.size(), f);
  std::fclose(f);
}

// A timeline of events on one chip, rendered between them.
struct Event { double t; int kind; uint8_t a, b; }; // kind 0 note on, 1 note off, 2 hit, 3 tone, 4 motion

static std::vector<int16_t> play(Chip& c, std::vector<Event> ev, double seconds) {
  std::vector<int16_t> out(static_cast<size_t>(seconds * SAMPLE_RATE));
  size_t pos = 0;
  std::sort(ev.begin(), ev.end(), [](const Event& x, const Event& y) { return x.t < y.t; });
  for (const Event& e : ev) {
    const size_t at = std::min(out.size(), static_cast<size_t>(e.t * SAMPLE_RATE));
    if (at > pos) { c.render(out.data() + pos, at - pos); pos = at; }
    switch (e.kind) {
      case 0: c.noteOn(e.a, e.b); break;
      case 1: c.noteOff(e.a); break;
      case 2: c.hit(e.a, e.b); break;
      case 3: c.setTone(e.a / 63.5f - 1.0f); break;
      case 4: c.setMotion(e.a / 127.0f); break;
    }
  }
  if (pos < out.size()) c.render(out.data() + pos, out.size() - pos);
  return out;
}

// An original phrase in C minor: a line, then a held chord, then the line again with the macros moving.
static std::vector<Event> melodyPhrase(int shift) {
  std::vector<Event> ev;
  const uint8_t line[] = {60, 63, 67, 70, 68, 67, 63, 65};
  double t = 0.1;
  for (uint8_t n : line) { ev.push_back({t, 0, static_cast<uint8_t>(n + shift), 110}); ev.push_back({t + 0.22, 1, static_cast<uint8_t>(n + shift), 0}); t += 0.25; }
  for (uint8_t n : {60, 63, 67}) ev.push_back({t, 0, static_cast<uint8_t>(n + shift), 100});
  for (uint8_t n : {60, 63, 67}) ev.push_back({t + 1.4, 1, static_cast<uint8_t>(n + shift), 0});
  t += 1.6;
  ev.push_back({t, 4, 100, 0});
  for (int k = 0; k < 8; ++k) {
    const uint8_t n = static_cast<uint8_t>(line[7 - k] + shift);
    ev.push_back({t, 3, static_cast<uint8_t>(16 + k * 13), 0});
    ev.push_back({t, 0, n, 100});
    ev.push_back({t + 0.22, 1, n, 0});
    t += 0.25;
  }
  ev.push_back({t, 0, static_cast<uint8_t>(48 + shift + 12), 110});
  ev.push_back({t + 1.0, 1, static_cast<uint8_t>(48 + shift + 12), 0});
  return ev;
}

static std::vector<Event> beatAndEffects() {
  std::vector<Event> ev;
  const double step = 60.0 / 120 / 4;
  for (int s = 0; s < 32; ++s) {
    const double t = 0.1 + s * step;
    if (s % 8 == 0 || s % 16 == 10) ev.push_back({t, 2, 36, 120});
    if (s % 8 == 4) ev.push_back({t, 2, 38, 115});
    if (s % 2 == 0) ev.push_back({t, 2, static_cast<uint8_t>(s % 16 == 14 ? 46 : 42), 90});
    if (s == 28) ev.push_back({t, 2, 45, 110});
    if (s == 30) ev.push_back({t, 2, 48, 110});
  }
  ev.push_back({0.1 + 32 * step, 2, 49, 120});
  double t = 0.1 + 32 * step + 1.2;
  for (uint8_t n = 60; n < 72; ++n) { ev.push_back({t, 2, n, 120}); t += 0.7; }
  return ev;
}

static std::string slug(const char* name) {
  std::string s;
  for (const char* p = name; *p; ++p) {
    const char ch = *p;
    if ((ch >= 'a' && ch <= 'z') || (ch >= '0' && ch <= '9')) s += ch;
    else if (ch >= 'A' && ch <= 'Z') s += static_cast<char>(ch - 'A' + 'a');
    else if (!s.empty() && s.back() != '-') s += '-';
  }
  return s;
}

int main(int argc, char** argv) {
  const std::string dir = argc > 1 ? argv[1] : ".";
  for (uint8_t p = 0; p < MELODY_PRESET_COUNT; ++p) {
    Chip c;
    applyMelodyPreset(c, p);
    const bool bass = std::strstr(MELODY_PRESETS[p].name, "Bass") != nullptr;
    auto s = play(c, melodyPhrase(bass ? -24 : 0), 7.5);
    char name[96];
    std::snprintf(name, sizeof(name), "%s/melody-%02d-%s.wav", dir.c_str(), p + 1, slug(MELODY_PRESETS[p].name).c_str());
    writeWav(name, s);
    std::printf("%s\n", name);
  }
  for (uint8_t k = 0; k < RHYTHM_PRESET_COUNT; ++k) {
    Chip c;
    c.setMelodyVoices(1);
    applyRhythmPreset(c, k);
    auto s = play(c, beatAndEffects(), 14.0);
    char name[96];
    std::snprintf(name, sizeof(name), "%s/rhythm-%02d-%s.wav", dir.c_str(), k + 1, slug(RHYTHM_PRESETS[k].name).c_str());
    writeWav(name, s);
    std::printf("%s\n", name);
  }
  // Both engines on one chip: a bass and a lead taking turns over the NES kit, voices borrowed.
  {
    Chip c;
    applyMelodyPreset(c, 4);  // C64 chord arp
    applyRhythmPreset(c, 0);
    std::vector<Event> ev;
    const double beat = 60.0 / 125;  // 125 BPM: the PAL frame rate's tempo
    const uint8_t chords[4][3] = {{60, 63, 67}, {56, 60, 63}, {58, 62, 65}, {55, 59, 62}};
    for (int bar = 0; bar < 8; ++bar) {
      const double t0 = 0.1 + bar * 4 * beat;
      for (uint8_t n : chords[bar % 4]) { ev.push_back({t0, 0, n, 100}); ev.push_back({t0 + 4 * beat - 0.05, 1, n, 0}); }
      for (int s = 0; s < 16; ++s) {
        const double t = t0 + s * beat / 4;
        if (s % 8 == 0 || s == 10) ev.push_back({t, 2, 36, 120});
        if (s % 8 == 4) ev.push_back({t, 2, 38, 115});
        if (s % 2 == 0) ev.push_back({t, 2, 42, 80});
      }
      if (bar == 7) ev.push_back({t0 + 3.5 * beat, 2, 64, 120});
    }
    c.setFrameClock(CLOCK_50);
    auto s = play(c, ev, 8 * 4 * beat + 1.5);
    writeWav(dir + "/jam-c64-arp-over-nes-kit.wav", s);
    std::printf("%s/jam-c64-arp-over-nes-kit.wav\n", dir.c_str());
  }
  return 0;
}
