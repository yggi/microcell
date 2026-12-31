#pragma once
// The Sets screen, in place of the face while it is open. On the left the set playing (kept by itself
// on the card as it changes, never lost to a restart) and the sets saved on the card; a tap chooses one
// and its details show on the right: when it was saved, its tempo and key, each track's sound and how
// many steps and lanes it plays. Load plays the chosen set, Save over it keeps the set playing under
// the chosen one's name, Save as new under a new name typed on the screen. What cannot be undone asks
// first (brain_mode.h asks). Drawn whole when it opens or changes; the face is drawn again when it closes.
#include <M5Unified.h>
#include <cstdio>
#include <string>
#include <vector>

#include <microcell/brain/set.h>
#include <microcell/gear/gm.h>
#include <microcell/ui/face.h>

#include "screen.h"
#include "screens.h"

namespace fifth {

// What a set holds, a line each, for the details beside the list.
inline std::vector<std::string> describeSet(const mc::brain::Set& s) {
  std::vector<std::string> out;
  auto ctl = [&](const char* id, float none) {
    const float* v = s.control(id);
    return v ? *v : none;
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
    int steps = 0;
    for (const auto& st : s.tracks[t].steps) steps += st.active;
    const int lanes = static_cast<int>(s.tracks[t].lanes.size());
    char what[32] = "";
    if (steps && lanes) std::snprintf(what, sizeof(what), "%d steps, %d lanes", steps, lanes);
    else if (steps) std::snprintf(what, sizeof(what), "%d steps", steps);
    else if (lanes) std::snprintf(what, sizeof(what), "%d lanes", lanes);
    else std::snprintf(what, sizeof(what), "-");
    std::snprintf(line, sizeof(line), "T%d %s %s|%s", t + 1, ROUTES[route], sound, what);
    out.push_back(line);
  }
  return out;
}

class SetsView {
public:
  enum class Ask : uint8_t { None, Choose, Load, SaveOver, SaveNew, Back };

  void setBounds(mc::ui::Rect r) { bounds = r; }

  // What it shows: the sets on the card, the one playing (its name, whether changed since saved or
  // loaded), whether the card is there, the last word.
  void show(std::vector<std::string> names, const std::string& playing, bool changed, bool cardReady, const std::string& note) {
    sets = std::move(names);
    current = playing;
    modified = changed;
    ready = cardReady;
    message = note;
    if (chosen >= static_cast<int>(sets.size())) chosen = -1;
    if (page * PER_PAGE >= sets.size() + 1) page = 0;
    dirty = true;
  }
  void say(const std::string& note) {
    message = note;
    dirty = true;
  }
  // the chosen one's details (describeSet), or why there are none
  void details(std::vector<std::string> lines) {
    info = std::move(lines);
    dirty = true;
  }
  void redraw() { dirty = true; }

  // -1: the set playing; else the saved set's index
  int choice() const { return chosen; }
  std::string chosenName() const { return chosen >= 0 && chosen < static_cast<int>(sets.size()) ? sets[chosen] : std::string(); }
  void choose(const std::string& name) {
    chosen = -1;
    for (size_t i = 0; i < sets.size(); ++i)
      if (sets[i] == name) chosen = static_cast<int>(i);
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
    d.drawString("Sets", bounds.x + 24, bounds.y + 38);
    d.setFont(&fonts::DejaVu18);
    d.setTextColor(ready ? pal::MUTED : pal::AMBER, pal::BG);
    d.drawString(message.c_str(), bounds.x + 160, bounds.y + 40);
    // the list: the set playing first, then the card's
    for (size_t row = 0; row < PER_PAGE; ++row) {
      const int i = static_cast<int>(page * PER_PAGE + row) - 1;  // -1: the set playing
      if (i >= static_cast<int>(sets.size())) break;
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
        std::string line = current.empty() ? std::string("a new set") : current;
        if (modified) line += current.empty() ? "" : ", changed";
        d.drawString(line.c_str(), r.x + 18, r.y + r.h - 22);
      } else {
        d.setFont(&fonts::DejaVu24);
        d.setTextColor(ink, fill);
        d.drawString(sets[i].c_str(), r.x + 18, r.y + r.h / 2);
        if (sets[i] == current) {
          d.setFont(&fonts::DejaVu18);
          d.setTextDatum(middle_right);
          d.setTextColor(on ? pal::BG : pal::CYAN, fill);
          d.drawString("playing", r.x + r.w - 16, r.y + r.h / 2);
        }
      }
    }
    if (sets.size() + 1 > PER_PAGE) ui::key(d, pageKey(), "More");
    if (ready && sets.empty()) {
      d.setFont(&fonts::DejaVu18);
      d.setTextDatum(top_left);
      d.setTextColor(pal::MUTED, pal::BG);
      d.drawString("No sets on the card yet.", cell(1).x + 8, cell(1).y + 10);
    }
    // the details of the chosen one
    const mc::ui::Rect p = detailsArea();
    d.fillRoundRect(p.x, p.y, p.w, p.h, 12, pal::SURFACE);
    d.setFont(&fonts::DejaVu24);
    d.setTextDatum(top_left);
    d.setTextColor(pal::TEXT, pal::SURFACE);
    const std::string title = chosen < 0 ? (current.empty() ? std::string("Playing now") : "Playing now: " + current) : sets[chosen];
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
    ui::key(d, button(1), "Save over it", ready && saved ? ui::Look::Plain : ui::Look::Off);
    ui::key(d, button(2), "Save as new", ready ? ui::Look::Plain : ui::Look::Off);
    ui::key(d, button(3), "Back");
    return true;
  }

  const mc::ui::Rect& area() const { return bounds; }

  // A tap: what it asks (Choose: a set was chosen, its details are wanted).
  Ask tap(int x, int y) {
    for (uint8_t b = 0; b < BUTTONS; ++b)
      if (ui::hit(button(b), x, y)) {
        if (b == 3) return Ask::Back;
        if (!ready) return Ask::None;
        if (b == 2) return Ask::SaveNew;
        if (chosen < 0) return Ask::None;
        return b == 0 ? Ask::Load : Ask::SaveOver;
      }
    for (size_t row = 0; row < PER_PAGE; ++row) {
      const int i = static_cast<int>(page * PER_PAGE + row) - 1;
      if (i >= static_cast<int>(sets.size())) break;
      if (ui::hit(cell(row), x, y)) {
        chosen = i;
        dirty = true;
        return Ask::Choose;
      }
    }
    if (sets.size() + 1 > PER_PAGE && ui::hit(pageKey(), x, y)) {
      page = (page + 1) * PER_PAGE < sets.size() + 1 ? page + 1 : 0;
      dirty = true;
    }
    return Ask::None;
  }

private:
  static constexpr uint8_t BUTTONS = 4;
  static constexpr size_t PER_PAGE = 6;

  mc::ui::Rect bounds{0, 0, W, H};
  std::vector<std::string> sets, info;
  std::string current, message;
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
