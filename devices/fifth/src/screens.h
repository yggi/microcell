#pragma once
// What fifth's own screens (Sets, Patterns, Settings) share: a key drawn alike, a question asked over
// the screen (Dialog) and an on-screen keyboard for a name (TextEntry). Each draws whole into the face's
// back buffer when it changed and answers a tap; the screen under a dialog is drawn again when it goes.
#include <M5Unified.h>
#include <cstdio>
#include <string>
#include <vector>

#include <microcell/ui/face.h>

#include "screen.h"

namespace fifth {
namespace ui {

enum class Look : uint8_t { Plain, Main, Danger, Off };

// Whether a finger at (x, y) means the key: on it, or in its half of the gap beside it.
inline bool hit(const mc::ui::Rect& r, int x, int y) { return mc::ui::distance2(r, x, y) <= 5 * 5; }

// A key: plain, the main one (cyan), one that cannot be undone (red), one that does nothing now.
inline void key(lgfx::LovyanGFX& d, const mc::ui::Rect& r, const char* label, Look look = Look::Plain) {
  const uint16_t fill = look == Look::Main ? pal::CYAN : look == Look::Danger ? pal::RED : pal::DIM;
  const uint16_t ink = look == Look::Main || look == Look::Danger ? pal::BG : look == Look::Off ? pal::MUTED : pal::TEXT;
  d.fillRoundRect(r.x, r.y, r.w, r.h, 10, look == Look::Off ? pal::SURFACE : fill);
  if (look == Look::Off) d.drawRoundRect(r.x, r.y, r.w, r.h, 10, pal::BORDER);
  d.setFont(&fonts::DejaVu24);
  if (static_cast<int>(d.textWidth(label)) > r.w - 16) d.setFont(&fonts::DejaVu18);
  d.setTextDatum(middle_center);
  d.setTextColor(ink, look == Look::Off ? pal::SURFACE : fill);
  d.drawString(label, r.x + r.w / 2, r.y + r.h / 2);
}

// A question over the screen: a title, a few lines, up to three answers (the first the one asked for,
// red when it cannot be undone). tap() says which answer, -1 for none.
class Dialog {
public:
  void ask(const std::string& title, std::vector<std::string> lines, std::vector<std::string> answers, bool danger = false) {
    title_ = title;
    lines_ = std::move(lines);
    answers_ = std::move(answers);
    danger_ = danger;
    open_ = dirty_ = true;
  }
  void close() { open_ = false; }
  bool open() const { return open_; }
  void redraw() { dirty_ = true; }
  void setBounds(mc::ui::Rect r) { bounds_ = r; }

  bool draw(lgfx::LovyanGFX& d) {
    if (!open_ || !dirty_) return false;
    dirty_ = false;
    const auto p = panel();
    // the screen under it darkened a little at its edge, the panel over it
    d.fillRoundRect(p.x - 6, p.y - 6, p.w + 12, p.h + 12, 22, pal::BG);
    d.fillRoundRect(p.x, p.y, p.w, p.h, 18, pal::SURFACE);
    d.drawRoundRect(p.x, p.y, p.w, p.h, 18, danger_ ? pal::RED : pal::CYAN);
    d.drawRoundRect(p.x + 1, p.y + 1, p.w - 2, p.h - 2, 17, danger_ ? pal::RED : pal::CYAN);
    d.setFont(&fonts::DejaVu24);
    d.setTextDatum(top_left);
    d.setTextColor(pal::TEXT, pal::SURFACE);
    d.drawString(title_.c_str(), p.x + 32, p.y + 28);
    d.setFont(&fonts::DejaVu18);
    d.setTextColor(pal::MUTED, pal::SURFACE);
    for (size_t i = 0; i < lines_.size() && i < 4; ++i) d.drawString(lines_[i].c_str(), p.x + 32, p.y + 76 + static_cast<int>(i) * 30);
    for (size_t i = 0; i < answers_.size(); ++i)
      key(d, answer(i), answers_[i].c_str(), i == 0 ? (danger_ ? Look::Danger : Look::Main) : Look::Plain);
    return true;
  }
  mc::ui::Rect area() const {
    const auto p = panel();
    return {p.x - 6, p.y - 6, p.w + 12, p.h + 12};
  }

  int tap(int x, int y) const {
    for (size_t i = 0; i < answers_.size(); ++i)
      if (hit(answer(i), x, y)) return static_cast<int>(i);
    return -1;
  }

private:
  std::string title_;
  std::vector<std::string> lines_, answers_;
  bool danger_ = false, open_ = false, dirty_ = false;
  mc::ui::Rect bounds_{0, 0, W, H};

  mc::ui::Rect panel() const {
    const int w = 760, h = 330;
    return {bounds_.x + (bounds_.w - w) / 2, bounds_.y + (bounds_.h - h) / 2, w, h};
  }
  mc::ui::Rect answer(size_t i) const {
    const auto p = panel();
    const int n = static_cast<int>(answers_.size()), gap = 14, w = (p.w - 64 - (n - 1) * gap) / (n ? n : 1), h = 76;
    return {p.x + 32 + static_cast<int>(i) * (w + gap), p.y + p.h - h - 28, w, h};
  }
};

// An on-screen keyboard for a name: digits, letters (Shift for capitals), space, '-', '_' and '.', the
// characters a name on the card may hold; Done and Cancel.
class TextEntry {
public:
  enum class Ask : uint8_t { None, Done, Cancel };
  static constexpr size_t MAX = 40;

  void begin(const std::string& title, const std::string& text) {
    title_ = title;
    text_ = text.substr(0, MAX);
    shift_ = false;
    open_ = dirty_ = true;
  }
  void close() { open_ = false; }
  bool open() const { return open_; }
  const std::string& text() const { return text_; }
  void setBounds(mc::ui::Rect r) { bounds_ = r; }

  bool draw(lgfx::LovyanGFX& d) {
    if (!open_ || !dirty_) return false;
    dirty_ = false;
    d.fillRect(bounds_.x, bounds_.y, bounds_.w, bounds_.h, pal::BG);
    d.setFont(&fonts::DejaVu24);
    d.setTextDatum(middle_left);
    d.setTextColor(pal::MUTED, pal::BG);
    d.drawString(title_.c_str(), bounds_.x + 24, bounds_.y + 30);
    // the name as typed, a cursor after it
    const mc::ui::Rect f{bounds_.x + 24, bounds_.y + 60, bounds_.w - 48, 76};
    d.fillRoundRect(f.x, f.y, f.w, f.h, 12, pal::SURFACE);
    d.drawRoundRect(f.x, f.y, f.w, f.h, 12, pal::CYAN);
    d.setFont(&fonts::DejaVu40);
    d.setTextColor(pal::TEXT, pal::SURFACE);
    d.drawString(text_.c_str(), f.x + 20, f.y + f.h / 2);
    const int cx = f.x + 22 + static_cast<int>(d.textWidth(text_.c_str()));
    d.fillRect(cx, f.y + 16, 3, f.h - 32, pal::CYAN);
    for (int row = 0; row < ROWS; ++row)
      for (int k = 0; k < static_cast<int>(rowText(row).size()); ++k) {
        char label[4] = {shown(rowText(row)[k]), 0};
        key(d, keyRect(row, k), label);
      }
    key(d, special(0), "Shift", shift_ ? Look::Main : Look::Plain);
    key(d, special(1), "Space");
    key(d, special(2), "Delete");
    key(d, special(3), "Cancel");
    key(d, special(4), "Done", text_.empty() ? Look::Off : Look::Main);
    return true;
  }
  const mc::ui::Rect& area() const { return bounds_; }

  Ask tap(int x, int y) {
    for (int row = 0; row < ROWS; ++row)
      for (int k = 0; k < static_cast<int>(rowText(row).size()); ++k)
        if (hit(keyRect(row, k), x, y)) {
          type(shown(rowText(row)[k]));
          return Ask::None;
        }
    if (hit(special(0), x, y)) shift_ = !shift_, dirty_ = true;
    if (hit(special(1), x, y) && !text_.empty()) type(' ');
    if (hit(special(2), x, y) && !text_.empty()) text_.pop_back(), dirty_ = true;
    if (hit(special(3), x, y)) return Ask::Cancel;
    if (hit(special(4), x, y) && !text_.empty()) {
      while (!text_.empty() && (text_.back() == ' ' || text_.back() == '.')) text_.pop_back();
      return text_.empty() ? Ask::None : Ask::Done;
    }
    return Ask::None;
  }

private:
  static constexpr int ROWS = 4;
  std::string title_, text_;
  bool shift_ = false, open_ = false, dirty_ = false;
  mc::ui::Rect bounds_{0, 0, W, H};

  static std::string rowText(int row) {
    static const char* const R[ROWS] = {"1234567890", "qwertyuiop", "asdfghjkl-", "zxcvbnm_."};
    return R[row];
  }
  char shown(char c) const { return shift_ && c >= 'a' && c <= 'z' ? static_cast<char>(c - 'a' + 'A') : c; }
  void type(char c) {
    if (text_.size() >= MAX) return;
    text_ += c;
    if (shift_ && c >= 'A' && c <= 'Z') shift_ = false;  // a capital, then small letters again
    dirty_ = true;
  }
  mc::ui::Rect keyRect(int row, int k) const {
    const int gap = 8, w = (bounds_.w - 48 - 9 * gap) / 10, h = 68, top = bounds_.y + 156;
    const int indent = row == 3 ? (w + gap) / 2 : 0;
    return {bounds_.x + 24 + indent + k * (w + gap), top + row * (h + gap), w, h};
  }
  // Shift, Space, Delete along the last row's right and a row of their own: Cancel, Done
  mc::ui::Rect special(int i) const {
    const int gap = 8, w = (bounds_.w - 48 - 9 * gap) / 10, h = 68, top = bounds_.y + 156 + 4 * (h + gap);
    switch (i) {
      case 0: return {bounds_.x + 24, top, 2 * w + gap, h};
      case 1: return {bounds_.x + 24 + 2 * (w + gap), top, 5 * w + 4 * gap, h};
      case 2: return {bounds_.x + 24 + 7 * (w + gap), top, 3 * w + 2 * gap, h};
      case 3: return {bounds_.x + 24, top + h + gap + 6, 3 * w + 2 * gap, h};
      default: return {bounds_.x + bounds_.w - 24 - (3 * w + 2 * gap), top + h + gap + 6, 3 * w + 2 * gap, h};
    }
  }
};

}  // namespace ui
}  // namespace fifth
