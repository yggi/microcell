#pragma once
// The Sets screen, in place of the face while it is open: save the set playing (under its name or a
// new one), load one from the card, or go back. Drawn whole when it opens or changes; the face is drawn
// again when it closes.
#include <M5Unified.h>
#include <string>
#include <vector>

#include <microcell/ui/face.h>

#include "screen.h"

namespace fifth {

class SetsView {
public:
  enum class Ask : uint8_t { None, Save, SaveNew, Load, Back };

  void setBounds(mc::ui::Rect r) { bounds = r; }

  // What it shows: the sets on the card, the one playing, whether the card is there, the last word.
  void show(std::vector<std::string> names, const std::string& playing, bool cardReady, const std::string& note) {
    sets = std::move(names);
    current = playing;
    ready = cardReady;
    message = note;
    if (page * PER_PAGE >= sets.size()) page = 0;
    dirty = true;
  }
  void say(const std::string& note) {
    message = note;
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
    d.drawString("Sets", bounds.x + 24, bounds.y + 40);
    d.setFont(&fonts::DejaVu18);
    d.setTextColor(pal::MUTED, pal::BG);
    std::string line = current.empty() ? std::string("Playing an unsaved set") : "Playing " + current;
    d.drawString(line.c_str(), bounds.x + 160, bounds.y + 30);
    d.setTextColor(ready ? pal::MUTED : pal::AMBER, pal::BG);
    d.drawString(message.c_str(), bounds.x + 160, bounds.y + 56);
    for (uint8_t b = 0; b < BUTTONS; ++b) {
      const auto r = button(b);
      const bool off = !ready && b != 2;
      d.fillRoundRect(r.x, r.y, r.w, r.h, 10, b == 0 && ready ? pal::CYAN : pal::DIM);
      d.setTextDatum(middle_center);
      d.setTextColor(off ? pal::MUTED : (b == 0 && ready ? pal::BG : pal::TEXT), b == 0 && ready ? pal::CYAN : pal::DIM);
      d.drawString(LABELS[b], r.x + r.w / 2, r.y + r.h / 2);
    }
    d.setFont(&fonts::DejaVu24);
    const size_t first = page * PER_PAGE;
    for (size_t i = first; i < sets.size() && i < first + PER_PAGE; ++i) {
      const auto r = cell(i - first);
      const bool on = sets[i] == current;
      d.fillRoundRect(r.x, r.y, r.w, r.h, 10, on ? pal::CYAN : pal::SURFACE);
      d.drawRoundRect(r.x, r.y, r.w, r.h, 10, pal::BORDER);
      d.setTextDatum(middle_left);
      d.setTextColor(on ? pal::BG : pal::TEXT, on ? pal::CYAN : pal::SURFACE);
      d.drawString(sets[i].c_str(), r.x + 18, r.y + r.h / 2);
    }
    if (ready && sets.empty()) {
      d.setTextDatum(middle_center);
      d.setTextColor(pal::MUTED, pal::BG);
      d.drawString("No sets on the card yet: Save keeps the one playing.", bounds.x + bounds.w / 2, bounds.y + bounds.h / 2);
    }
    if (sets.size() > PER_PAGE) {
      d.setFont(&fonts::DejaVu18);
      d.setTextDatum(bottom_right);
      d.setTextColor(pal::MUTED, pal::BG);
      char p[48];
      std::snprintf(p, sizeof(p), "page %u of %u: tap here for more", static_cast<unsigned>(page + 1),
                    static_cast<unsigned>((sets.size() + PER_PAGE - 1) / PER_PAGE));
      d.drawString(p, bounds.x + bounds.w - 24, bounds.y + bounds.h - 8);
    }
    return true;
  }

  const mc::ui::Rect& area() const { return bounds; }

  // A tap: what it asks (Load fills `name`).
  Ask tap(int x, int y, std::string& name) {
    for (uint8_t b = 0; b < BUTTONS; ++b)
      if (button(b).contains(x, y)) {
        if (b == 2) return Ask::Back;
        if (!ready) return Ask::None;
        if (b == 0) return current.empty() ? Ask::SaveNew : Ask::Save;
        return Ask::SaveNew;
      }
    const size_t first = page * PER_PAGE;
    for (size_t i = first; i < sets.size() && i < first + PER_PAGE; ++i)
      if (cell(i - first).contains(x, y)) {
        name = sets[i];
        return Ask::Load;
      }
    if (sets.size() > PER_PAGE && y > bounds.y + bounds.h - 40) {
      page = (page + 1) * PER_PAGE < sets.size() ? page + 1 : 0;
      dirty = true;
    }
    return Ask::None;
  }

private:
  static constexpr uint8_t BUTTONS = 3, COLS = 3, ROWS = 6;
  static constexpr size_t PER_PAGE = COLS * ROWS;
  static constexpr const char* LABELS[BUTTONS] = {"Save", "Save as new", "Back"};

  mc::ui::Rect bounds{0, 0, W, H};
  std::vector<std::string> sets;
  std::string current, message;
  bool ready = false, dirty = true;
  size_t page = 0;

  mc::ui::Rect button(uint8_t b) const {
    const int w = 200, h = 64, gap = 12;
    return mc::ui::Rect{bounds.x + bounds.w - (BUTTONS - b) * (w + gap) - 12, bounds.y + 12, w, h};
  }
  mc::ui::Rect cell(size_t i) const {
    const int top = bounds.y + 100, gap = 12;
    const int w = (bounds.w - 48 - (COLS - 1) * gap) / COLS, h = (bounds.h - 100 - 48 - (ROWS - 1) * gap) / ROWS;
    const int c = static_cast<int>(i % COLS), r = static_cast<int>(i / COLS);
    return mc::ui::Rect{bounds.x + 24 + c * (w + gap), top + r * (h + gap), w, h};
  }
};

}  // namespace fifth
