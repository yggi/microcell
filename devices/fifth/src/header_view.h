#pragma once
// The line over every screen of the brain's: what is connected, the song playing and whether it changed since it was saved
// or loaded, and the keys Library and Settings.
#include <M5Unified.h>
#include <cstdio>
#include <string>

#include "screen.h"

namespace fifth::header {

static constexpr int HEIGHT = 56, KEY_W = 150;
static constexpr int SETTINGS_X = W - KEY_W - 8, LIBRARY_X = SETTINGS_X - KEY_W - 12;

struct Shown {
  std::string controller;  // "" none
  bool computer = false;
  std::string version, song;  // the song by its name, "" for one never saved
  bool changed = false, library = false, settings = false;
};

inline void draw(lgfx::LovyanGFX& d, const Shown& s) {
  d.fillRect(0, 0, W, HEIGHT, pal::SURFACE);
  const int mid = HEIGHT / 2;
  auto words = [&](const char* text, int x, uint16_t ink) {
    d.setTextColor(ink, pal::SURFACE);
    d.drawString(text, x, mid);
  };
  d.setTextDatum(middle_left);
  d.setFont(&fonts::DejaVu24);
  words("fifth", 24, pal::TEXT);
  d.setFont(&fonts::DejaVu18);
  char line[96];
  std::snprintf(line, sizeof(line), "USB-A %s", s.controller.empty() ? "no controller" : s.controller.c_str());
  words(line, 110, s.controller.empty() ? pal::AMBER : pal::GREEN);
  std::snprintf(line, sizeof(line), "USB-C %s", s.computer ? "connected" : "-");
  words(line, 350, s.computer ? pal::GREEN : pal::MUTED);
  words(s.version.c_str(), 530, pal::MUTED);
  // (cut where the keys begin)
  std::string song = s.song.empty() ? "a new song" : s.song;
  const int x = 690, room = LIBRARY_X - 16 - x - (s.changed ? d.textWidth("changed") + 12 : 0);
  if (static_cast<int>(d.textWidth(song.c_str())) > room) {
    while (!song.empty() && static_cast<int>(d.textWidth((song + "...").c_str())) > room) song.pop_back();
    song += "...";
  }
  words(song.c_str(), x, pal::TEXT);
  if (s.changed) words("changed", x + 12 + d.textWidth(song.c_str()), pal::AMBER);
  auto key = [&](const char* label, int at, bool on) {
    d.fillRoundRect(at, 4, KEY_W, HEIGHT - 8, 8, on ? pal::CYAN : pal::DIM);
    d.setTextDatum(middle_center);
    d.setTextColor(on ? pal::BG : pal::TEXT, on ? pal::CYAN : pal::DIM);
    d.drawString(label, at + KEY_W / 2, mid);
  };
  key("Library", LIBRARY_X, s.library);
  key("Settings", SETTINGS_X, s.settings);
}

enum class Tap : uint8_t { None, Library, Settings };
inline Tap tapped(int x) { return x >= SETTINGS_X - 6 ? Tap::Settings : x >= LIBRARY_X - 6 ? Tap::Library : Tap::None; }

}  // namespace fifth::header
