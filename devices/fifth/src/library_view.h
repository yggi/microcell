#pragma once
// The Library, one screen for everything fifth keeps, opened by its key in the header (and by *Patterns* and *Patches* on
// the face's pages): a tab a kind, and for each the same list, the chosen one's details beside it and the same keys: New,
// Load, Put back, Save over it, Save as new. What each kind has in its list and does on a key is a row of its own in
// brain_mode.h (KINDS); this view knows no kind. Drawn whole when it opens or changes.
#include <M5Unified.h>
#include <algorithm>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include <microcell/ui/face.h>

#include "library_details.h"
#include "screen.h"
#include "screens.h"

namespace fifth::library {

// One in the list: `mark` a word at its end; `own`: kept on the card by that name, so it can be saved over.
struct Item {
  std::string name, mark;
  bool own = true;
};

enum class Key : uint8_t { New, Load, PutBack, SaveOver, SaveNew, COUNT };
static constexpr uint8_t KEYS = static_cast<uint8_t>(Key::COUNT);

class View {
public:
  // Key: `key()` says which.
  enum class Ask : uint8_t { None, Tab, Choose, Key, Close };

  void setBounds(mc::ui::Rect r) { bounds = r; }
  void tabs(std::vector<std::string> names) { tabNames = std::move(names); }

  // A kind's list, and in a line what New and Save are about: what plays now. The choice stays by its name.
  void show(uint8_t which, std::vector<Item> all, const std::string& now) {
    const std::string was = which == tab_ && chosen_ >= 0 ? items[static_cast<size_t>(chosen_)].name : "";
    if (which != tab_) page = 0;
    tab_ = which;
    items = std::move(all);
    line = now;
    chosen_ = items.empty() ? -1 : 0;
    if (!was.empty()) choose(was);
    if (page * PER_PAGE >= items.size()) page = 0;
    dirty = true;
  }
  void now(const std::string& text) {
    line = text;
    dirty = true;
  }
  void choose(const std::string& name, bool ownOnly = false) {
    for (size_t i = 0; i < items.size(); ++i)
      if (items[i].name == name && (items[i].own || !ownOnly)) {
        chosen_ = static_cast<int>(i);
        page = i / PER_PAGE;
        break;
      }
    dirty = true;
  }
  void chooseAt(size_t i) {
    if (i < items.size()) chosen_ = static_cast<int>(i), page = i / PER_PAGE, dirty = true;
  }
  void say(const std::string& note, bool wrong = false) {
    message = note;
    bad = wrong;
    dirty = true;
  }
  const std::string& said() const { return message; }
  bool wrong() const { return bad; }
  void details(Details d) {
    shown = std::move(d);
    dirty = true;
  }
  // A key's words and whether it does anything now
  void key(Key k, const std::string& label, bool on) {
    auto& one = keys[static_cast<uint8_t>(k)];
    if (one.first != label || one.second != on) one = {label, on}, dirty = true;
  }
  void redraw() { dirty = true; }

  uint8_t tab() const { return tab_; }
  int chosen() const { return chosen_; }
  const Item* item() const { return chosen_ < 0 ? nullptr : &items[static_cast<size_t>(chosen_)]; }
  Key asked() const { return asked_; }

  // Draws on `d` (the face's back buffer); true when it drew, so the caller shows it.
  bool draw(lgfx::LovyanGFX& d) {
    if (!dirty) return false;
    dirty = false;
    d.fillRect(bounds.x, bounds.y, bounds.w, bounds.h, pal::BG);
    for (size_t i = 0; i < tabNames.size(); ++i) {
      const auto r = tabKey(i);
      const bool on = i == tab_;
      d.fillRoundRect(r.x, r.y, r.w, r.h, 10, on ? pal::CYAN : pal::SURFACE);
      d.setFont(&fonts::DejaVu24);
      d.setTextDatum(middle_center);
      d.setTextColor(on ? pal::BG : pal::TEXT, on ? pal::CYAN : pal::SURFACE);
      d.drawString(tabNames[i].c_str(), r.x + r.w / 2, r.y + r.h / 2);
    }
    ui::key(d, closeKey(), "Close");
    d.setFont(&fonts::DejaVu18);
    d.setTextDatum(middle_left);
    d.setTextColor(pal::TEXT, pal::BG);
    d.drawString(line.c_str(), bounds.x + 28, bounds.y + LINE);
    d.setTextDatum(middle_right);
    d.setTextColor(bad ? pal::AMBER : pal::GREEN, pal::BG);
    d.drawString(message.c_str(), bounds.x + bounds.w - 28, bounds.y + LINE);
    for (size_t row = 0; row < PER_PAGE; ++row) {
      const size_t i = page * PER_PAGE + row;
      if (i >= items.size()) break;
      const auto r = cell(row);
      const bool on = static_cast<int>(i) == chosen_;
      const uint16_t fill = on ? pal::CYAN : pal::SURFACE;
      d.fillRoundRect(r.x, r.y, r.w, r.h, 10, fill);
      if (!on) d.drawRoundRect(r.x, r.y, r.w, r.h, 10, pal::BORDER);
      d.setFont(&fonts::DejaVu24);
      d.setTextDatum(middle_left);
      d.setTextColor(on ? pal::BG : pal::TEXT, fill);
      d.drawString(items[i].name.c_str(), r.x + 18, r.y + r.h / 2);
      d.setFont(&fonts::DejaVu18);
      d.setTextDatum(middle_right);
      d.setTextColor(on ? pal::BG : pal::MUTED, fill);
      d.drawString(items[i].mark.c_str(), r.x + r.w - 16, r.y + r.h / 2);
    }
    if (items.empty()) {
      d.setFont(&fonts::DejaVu18);
      d.setTextDatum(top_left);
      d.setTextColor(pal::MUTED, pal::BG);
      d.drawString("None kept yet.", cell(0).x + 8, cell(0).y + 14);
    }
    drawKey(d, Key::New);
    ui::key(d, moreKey(), "More", items.size() > PER_PAGE ? ui::Look::Plain : ui::Look::Off);
    const auto p = detailsArea();
    d.fillRoundRect(p.x, p.y, p.w, p.h, 12, pal::SURFACE);
    if (chosen_ >= 0) drawDetails(d, {p.x + 20, p.y + 14, p.w - 40, p.h - 26}, item()->name, shown);
    for (uint8_t k = 1; k < KEYS; ++k) drawKey(d, static_cast<Key>(k));
    return true;
  }

  Ask tap(int x, int y) {
    if (ui::hit(closeKey(), x, y)) return Ask::Close;
    for (size_t i = 0; i < tabNames.size(); ++i)
      if (ui::hit(tabKey(i), x, y)) return i == tab_ ? Ask::None : (tapped_ = static_cast<uint8_t>(i), Ask::Tab);
    for (uint8_t k = 0; k < KEYS; ++k)
      if (ui::hit(place(static_cast<Key>(k)), x, y)) return keys[k].second ? (asked_ = static_cast<Key>(k), Ask::Key) : Ask::None;
    for (size_t row = 0; row < PER_PAGE; ++row) {
      const size_t i = page * PER_PAGE + row;
      if (i >= items.size()) break;
      if (!ui::hit(cell(row), x, y)) continue;
      chosen_ = static_cast<int>(i);
      dirty = true;
      return Ask::Choose;
    }
    if (items.size() > PER_PAGE && ui::hit(moreKey(), x, y)) {
      page = (page + 1) * PER_PAGE < items.size() ? page + 1 : 0;
      dirty = true;
    }
    return Ask::None;
  }
  uint8_t tapped() const { return tapped_; }  // the tab a tap asked for

private:
  static constexpr size_t PER_PAGE = 6;
  static constexpr int LIST_W = 440, LINE = 88, TOP = 108, KEY_H = 72, GAP = 10;

  mc::ui::Rect bounds{0, 0, W, H};
  std::vector<std::string> tabNames;
  std::vector<Item> items;
  std::string line, message;
  Details shown;
  std::pair<std::string, bool> keys[KEYS];
  uint8_t tab_ = 0, tapped_ = 0;
  Key asked_ = Key::New;
  int chosen_ = -1;
  size_t page = 0;
  bool bad = false, dirty = true;

  mc::ui::Rect tabKey(size_t i) const { return {bounds.x + 24 + static_cast<int>(i) * 200, bounds.y + 8, 192, 60}; }
  mc::ui::Rect closeKey() const { return {bounds.x + bounds.w - 24 - 184, bounds.y + 8, 184, 60}; }
  int keysY() const { return bounds.y + bounds.h - 16 - KEY_H; }
  mc::ui::Rect cell(size_t row) const {
    const int h = (keysY() - 14 - bounds.y - TOP - (static_cast<int>(PER_PAGE) - 1) * GAP) / static_cast<int>(PER_PAGE);
    return {bounds.x + 24, bounds.y + TOP + static_cast<int>(row) * (h + GAP), LIST_W, h};
  }
  mc::ui::Rect moreKey() const { return {bounds.x + 24 + (LIST_W + 12) / 2, keysY(), (LIST_W - 12) / 2, KEY_H}; }
  mc::ui::Rect detailsArea() const {
    const int x = bounds.x + 24 + LIST_W + 24;
    return {x, bounds.y + TOP, bounds.x + bounds.w - 24 - x, keysY() - 14 - bounds.y - TOP};
  }
  // New under the list, the others under the details
  mc::ui::Rect place(Key k) const {
    if (k == Key::New) return {bounds.x + 24, keysY(), (LIST_W - 12) / 2, KEY_H};
    const auto p = detailsArea();
    const int n = KEYS - 1, w = (p.w - (n - 1) * 12) / n;
    return {p.x + (static_cast<int>(k) - 1) * (w + 12), keysY(), w, KEY_H};
  }
  void drawKey(lgfx::LovyanGFX& d, Key k) const {
    const auto& [label, on] = keys[static_cast<uint8_t>(k)];
    if (!label.empty()) ui::key(d, place(k), label.c_str(), !on ? ui::Look::Off : k == Key::Load ? ui::Look::Main : ui::Look::Plain);
  }
};

}  // namespace fifth::library
