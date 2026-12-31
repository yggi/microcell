#pragma once
// The Songs screen, in place of the face while it is open. On the left the song playing (kept by itself on the card as
// it changes, never lost to a restart), the songs saved on the card, and after them the sets saved before there were
// songs; a tap chooses one and its details show on the right: when it was saved, its tempo and key, how long it is, each
// track's sound and how many clips it plays. Load plays the chosen one (a set as a song of one scene), Save over it
// keeps the song playing under the chosen one's name, Save as new under a new name typed on the screen. What cannot be
// undone asks first (brain_mode.h asks). Drawn whole when it opens or changes; the face is drawn again when it closes.
#include <M5Unified.h>
#include <algorithm>
#include <cstdio>
#include <string>
#include <vector>

#include <microcell/brain/song.h>
#include <microcell/gear/gm.h>
#include <microcell/ui/face.h>

#include "screen.h"
#include "screens.h"
#include "songs_list.h"

namespace fifth {

// What a song holds, a line each, for the details beside the list.
inline std::vector<std::string> describeSong(const mc::brain::Song& s) {
  std::vector<std::string> out;
  auto ctl = [&](const char* id, float none) {
    for (const auto& c : s.controls)
      if (c.first == id) return c.second;
    return none;
  };
  char line[96];
  if (!s.saved.empty()) {
    std::string when = s.saved;
    if (when.size() >= 16) when = when.substr(0, 10) + " " + when.substr(11, 5);
    std::snprintf(line, sizeof(line), "Saved %s%s%s", when.c_str(), s.firmware.empty() ? "" : "   firmware ", s.firmware.c_str());
    out.push_back(line);
  }
  static constexpr const char* NOTES[12] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
  static constexpr const char* SCALES[] = {"chromatic", "major", "minor", "dorian", "mixolydian", "pentatonic"};
  const int root = static_cast<int>(ctl("keys.root", 48)), scale = static_cast<int>(ctl("keys.scale", 1));
  std::snprintf(line, sizeof(line), "%d bpm   swing %d%%   %s %s", static_cast<int>(ctl("clock.bpm", 120)),
                static_cast<int>(ctl("clock.swing", 50)), NOTES[((root % 12) + 12) % 12], SCALES[scale >= 0 && scale < 6 ? scale : 1]);
  out.push_back(line);
  uint32_t bars = 0;
  for (const auto& e : s.order) bars += static_cast<uint32_t>(e.times) * s.scenes[e.scene].bars;
  const unsigned scenes = static_cast<unsigned>(s.scenes.size());
  if (s.laps) std::snprintf(line, sizeof(line), "%u scene%s   %u bars, %u time%s", scenes, scenes == 1 ? "" : "s", static_cast<unsigned>(bars), s.laps, s.laps == 1 ? "" : "s");
  else std::snprintf(line, sizeof(line), "%u scene%s   %u bars, round and round", scenes, scenes == 1 ? "" : "s", static_cast<unsigned>(bars));
  out.push_back(line);
  static constexpr const char* ROUTES[7] = {"SAM", "L6M", "EXT", "A+C", "D", "CEL", "CHP"};
  for (int t = 0; t < 8; ++t) {
    char id[24];
    auto tc = [&](const char* what, float none) {
      std::snprintf(id, sizeof(id), "t%d.%s", t + 1, what);
      return static_cast<int>(ctl(id, none));
    };
    const int kept = tc("route", t < 4 ? 0 : 2), route = kept >= 0 && kept < 7 ? kept : 0, ch = tc("channel", t + 1), prog = tc("program", 0) & 127;
    char sound[40];
    if ((route == 0 || route == 3) && ch == 10) std::snprintf(sound, sizeof(sound), "%s", mc::gm::drumKitName(static_cast<uint8_t>(prog)));
    else if (route == 0 || route == 3) std::snprintf(sound, sizeof(sound), "%03d %s", prog, mc::gm::PATCH_NAMES[prog]);
    else std::snprintf(sound, sizeof(sound), "ch %d prog %d", ch, prog);
    for (const auto& in : s.instruments)
      if (mc::brain::trackOfName(in.first) == t && route == 5) std::snprintf(sound, sizeof(sound), "%s", in.second.c_str());
    std::vector<uint16_t> clips;
    for (const auto& scene : s.scenes)
      for (const auto& p : scene.play)
        if (mc::brain::trackOfName(s.tracks[p.track]) == t && std::find(clips.begin(), clips.end(), p.clip) == clips.end()) clips.push_back(p.clip);
    char what[32] = "-";
    if (!clips.empty()) std::snprintf(what, sizeof(what), "%u clip%s", static_cast<unsigned>(clips.size()), clips.size() == 1 ? "" : "s");
    std::snprintf(line, sizeof(line), "T%d %s %s|%s", t + 1, ROUTES[route], sound, what);
    out.push_back(line);
  }
  return out;
}

class SongsView {
public:
  enum class Ask : uint8_t { None, Choose, Load, SaveOver, SaveNew, Back };

  void setBounds(mc::ui::Rect r) { bounds = r; }

  // What it shows: what is on the card, the song playing (what it came from, whether changed since saved or
  // loaded), whether the card is there, the last word.
  void show(std::vector<songs::Kept> kept, const songs::Kept& playing, bool changed, bool cardReady, const std::string& note) {
    all = std::move(kept);
    current = playing;
    modified = changed;
    ready = cardReady;
    message = note;
    if (chosen >= static_cast<int>(all.size())) chosen = -1;
    if (page * PER_PAGE >= all.size() + 1) page = 0;
    dirty = true;
  }
  void say(const std::string& note) {
    message = note;
    dirty = true;
  }
  // the chosen one's details (describeSong), or why there are none
  void details(std::vector<std::string> lines) {
    info = std::move(lines);
    dirty = true;
  }
  void redraw() { dirty = true; }

  // -1: the song playing; else the saved one's index
  int choice() const { return chosen; }
  songs::Kept chosenOne() const { return chosen >= 0 && chosen < static_cast<int>(all.size()) ? all[chosen] : songs::Kept{}; }
  void choose(const songs::Kept& one) {
    chosen = -1;
    for (size_t i = 0; i < all.size(); ++i)
      if (all[i] == one) chosen = static_cast<int>(i);
    dirty = true;
  }

  // Draws on `d` (the face's back buffer); true when it drew, so the caller shows `area()`.
  bool draw(lgfx::LovyanGFX& d) {
    if (!dirty) return false;
    dirty = false;
    d.fillRect(bounds.x, bounds.y, bounds.w, bounds.h, pal::BG);
    d.setFont(&fonts::DejaVu40);
    d.setTextDatum(middle_left);
    d.setTextColor(pal::TEXT, pal::BG);
    d.drawString("Songs", bounds.x + 24, bounds.y + 38);
    d.setFont(&fonts::DejaVu18);
    d.setTextColor(ready ? pal::MUTED : pal::AMBER, pal::BG);
    d.drawString(message.c_str(), bounds.x + 180, bounds.y + 40);
    // the list: the song playing first, then the card's
    for (size_t row = 0; row < PER_PAGE; ++row) {
      const int i = static_cast<int>(page * PER_PAGE + row) - 1;  // -1: the song playing
      if (i >= static_cast<int>(all.size())) break;
      const auto r = cell(row);
      const bool on = i == chosen;
      const uint16_t fill = on ? pal::CYAN : pal::SURFACE, ink = on ? pal::BG : pal::TEXT;
      d.fillRoundRect(r.x, r.y, r.w, r.h, 10, fill);
      if (!on) d.drawRoundRect(r.x, r.y, r.w, r.h, 10, i < 0 ? pal::CYAN : pal::BORDER);
      d.setTextDatum(middle_left);
      if (i < 0) {
        d.setFont(&fonts::DejaVu18);
        d.setTextColor(on ? pal::BG : pal::CYAN, fill);
        d.drawString("Playing now", r.x + 18, r.y + 18);
        d.setFont(&fonts::DejaVu24);
        d.setTextColor(ink, fill);
        std::string line = current.name.empty() ? std::string("a new song") : current.name;
        if (modified) line += current.name.empty() ? "" : ", changed";
        d.drawString(line.c_str(), r.x + 18, r.y + r.h - 22);
      } else {
        d.setFont(&fonts::DejaVu24);
        d.setTextColor(ink, fill);
        d.drawString(all[i].name.c_str(), r.x + 18, r.y + r.h / 2);
        if (all[i] == current || all[i].set) {
          d.setFont(&fonts::DejaVu18);
          d.setTextDatum(middle_right);
          d.setTextColor(on ? pal::BG : all[i] == current ? pal::CYAN : pal::MUTED, fill);
          d.drawString(all[i] == current ? "playing" : "set", r.x + r.w - 16, r.y + r.h / 2);
        }
      }
    }
    if (all.size() + 1 > PER_PAGE) ui::key(d, pageKey(), "More");
    if (ready && all.empty()) {
      d.setFont(&fonts::DejaVu18);
      d.setTextDatum(top_left);
      d.setTextColor(pal::MUTED, pal::BG);
      d.drawString("No songs on the card yet.", cell(1).x + 8, cell(1).y + 10);
    }
    // the details of the chosen one
    const mc::ui::Rect p = detailsArea();
    d.fillRoundRect(p.x, p.y, p.w, p.h, 12, pal::SURFACE);
    d.setFont(&fonts::DejaVu24);
    d.setTextDatum(top_left);
    d.setTextColor(pal::TEXT, pal::SURFACE);
    const std::string title = chosen < 0 ? (current.name.empty() ? std::string("Playing now") : "Playing now: " + current.name) : all[chosen].name;
    d.drawString(title.c_str(), p.x + 20, p.y + 16);
    d.setFont(&fonts::DejaVu18);
    int y = p.y + 56;
    for (const auto& l : info) {
      const auto bar = l.find('|');
      d.setTextDatum(top_left);
      d.setTextColor(l[0] == 'T' && bar != std::string::npos ? pal::TEXT : pal::MUTED, pal::SURFACE);
      d.drawString(l.substr(0, bar).c_str(), p.x + 20, y);
      if (bar != std::string::npos) {
        d.setTextDatum(top_right);
        d.setTextColor(pal::MUTED, pal::SURFACE);
        d.drawString(l.substr(bar + 1).c_str(), p.x + p.w - 20, y);
      }
      y += l[0] == 'T' ? 30 : 34;
    }
    // what can be done with it
    const bool saved = chosen >= 0;
    ui::key(d, button(0), "Load", ready && saved ? ui::Look::Main : ui::Look::Off);
    ui::key(d, button(1), "Save over it", ready && saved && !all[chosen].set ? ui::Look::Plain : ui::Look::Off);
    ui::key(d, button(2), "Save as new", ready ? ui::Look::Plain : ui::Look::Off);
    ui::key(d, button(3), "Back");
    return true;
  }

  const mc::ui::Rect& area() const { return bounds; }

  // A tap: what it asks (Choose: one was chosen, its details are wanted).
  Ask tap(int x, int y) {
    for (uint8_t b = 0; b < BUTTONS; ++b)
      if (ui::hit(button(b), x, y)) {
        if (b == 3) return Ask::Back;
        if (!ready) return Ask::None;
        if (b == 2) return Ask::SaveNew;
        if (chosen < 0) return Ask::None;
        if (b == 0) return Ask::Load;
        return all[chosen].set ? Ask::None : Ask::SaveOver;  // (a set is left as it is)
      }
    for (size_t row = 0; row < PER_PAGE; ++row) {
      const int i = static_cast<int>(page * PER_PAGE + row) - 1;
      if (i >= static_cast<int>(all.size())) break;
      if (ui::hit(cell(row), x, y)) {
        chosen = i;
        dirty = true;
        return Ask::Choose;
      }
    }
    if (all.size() + 1 > PER_PAGE && ui::hit(pageKey(), x, y)) {
      page = (page + 1) * PER_PAGE < all.size() + 1 ? page + 1 : 0;
      dirty = true;
    }
    return Ask::None;
  }

private:
  static constexpr uint8_t BUTTONS = 4;
  static constexpr size_t PER_PAGE = 6;

  mc::ui::Rect bounds{0, 0, W, H};
  std::vector<songs::Kept> all;
  std::vector<std::string> info;
  songs::Kept current;
  std::string message;
  bool ready = false, modified = false, dirty = true;
  int chosen = -1;
  size_t page = 0;

  static constexpr int LIST_W = 470, TOP = 84;
  mc::ui::Rect cell(size_t row) const {
    const int gap = 10, h = (bounds.h - TOP - 16 - 78 - 7 * gap) / static_cast<int>(PER_PAGE);
    return {bounds.x + 24, bounds.y + TOP + static_cast<int>(row) * (h + gap), LIST_W, h};
  }
  mc::ui::Rect pageKey() const { return {bounds.x + 24, bounds.y + bounds.h - 16 - 72, LIST_W, 72}; }
  mc::ui::Rect detailsArea() const {
    const int x = bounds.x + 24 + LIST_W + 24;
    return {x, bounds.y + TOP, bounds.x + bounds.w - 24 - x, bounds.h - TOP - 16 - 72 - 14};
  }
  mc::ui::Rect button(uint8_t b) const {
    const auto p = detailsArea();
    const int gap = 12, w = (p.w - 3 * gap) / 4;
    return {p.x + b * (w + gap), bounds.y + bounds.h - 16 - 72, w, 72};
  }
};

}  // namespace fifth
