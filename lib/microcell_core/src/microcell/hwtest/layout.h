#pragma once
#include <cstdint>

// Where a hardware test's parts sit on a screen, pure, from its size alone:
//  - wide (640 px and more across; fifth's 1280 x 720): the header, the list of checks on the left,
//    the open check's panel on the right and its buttons below it, all at once. At 720 px high it
//    is fifth's spike layout to the pixel.
//  - compact (a 320 x 240 Cheap Yellow Display; vox-cell's 480 x 480 at twice the size, `s` = 2): two views. The list (two columns of checks under
//    the header) and a check (the header turns into Back, the panel fills the screen, its buttons
//    along the bottom).
// Taps are resolved here too, so the navigation is tested on the computer (test/test_hwtest).
namespace mc::hwtest {

struct Rect {
  int x = 0, y = 0, w = 0, h = 0;
  bool contains(int px, int py) const { return px >= x && px < x + w && py >= y && py < y + h; }
};

// The buttons a check shows, in this order: your verdict (Pass, Fail) where it is yours, Skip, then
// up to MAX_ACTIONS of its own.
static constexpr uint8_t MAX_ACTIONS = 2;
static constexpr uint8_t MAX_BUTTONS = 3 + MAX_ACTIONS;

enum class Hit : uint8_t { None, Leave, Report, Back, Row, Button, Panel };

struct Tap {
  Hit what = Hit::None;
  int index = 0;  // the row's check, or the button
  int x = 0, y = 0;  // in the panel, from its corner
};

class Layout {
public:
  Layout(int width, int height)
      : w(width), h(height), wide(width >= 640), s(width >= 640 ? 1 : scaleOf(width, height)) {
    if (wide) {
      const int s720 = height;  // fifth's numbers at 720 px high, scaled for any other height
      head = sc(56, s720);
      rowH = sc(36, s720);
      listY = sc(64, s720);
      listW = width * 440 / 1280;
      reportW = sc(160, s720);
      panel = {listW + 16, listY, width - (listW + 16) - 8, sc(560, s720)};
      buttonRow = {panel.x, sc(640, s720), panel.w, sc(72, s720)};
      buttonW = sc(190, s720);
      gap = sc(12, s720);
    } else {
      head = 24 * s;
      rowH = 30 * s;
      listY = head + 4 * s;
      listW = width;
      reportW = 64 * s;
      buttonRow = {0, height - 36 * s, width, 36 * s};
      panel = {0, head, width, buttonRow.y - head};
      buttonW = 0;  // shared out across the row
      gap = 4 * s;
    }
  }

  const int w, h;
  const bool wide;
  // compact's size: 1 on a 320 x 240 screen, 2 from 480 x 480 (fingers on a 4-inch panel); wide: 1
  const int s;
  int head, rowH, listY, listW, reportW, buttonW, gap;
  Rect panel, buttonRow;

  Rect header() const { return {0, 0, w, head}; }
  Rect reportButton() const {
    return wide ? Rect{w - reportW - 8, 8, reportW, head - 16} : Rect{w - reportW - 4 * s, 3 * s, reportW, head - 6 * s};
  }
  // wide: the left third of the header leaves the test; compact: it goes back to the list (in a
  // check) or leaves (in the list).
  Rect leaveArea() const { return {0, 0, w / 3, head}; }

  int columns() const { return wide ? 1 : 2; }
  int rowsPerColumn() const { return (h - listY) / rowH; }
  int capacity() const { return columns() * rowsPerColumn(); }
  Rect row(int i) const {
    const int perCol = rowsPerColumn();
    const int col = perCol ? i / perCol : 0;
    const int colW = listW / columns();
    return {col * colW, listY + (perCol ? i % perCol : 0) * rowH, colW, rowH - 2};
  }

  Rect button(int b, int count) const {
    if (count <= 0) return {};
    int bw = buttonW;
    if (!bw || bw * count + gap * (count - 1) > buttonRow.w) bw = (buttonRow.w - gap * (count - 1)) / count;
    return {buttonRow.x + b * (bw + gap), buttonRow.y, bw, buttonRow.h};
  }

  // A tap. `inCheck`: compact's check view is showing (ignored when wide, where both always are).
  Tap tap(int x, int y, bool inCheck, int checks, int buttons) const {
    Tap t;
    if (y < head) {
      // the right half of the header is Report (a big target), the left third Leave or Back
      if (x > w / 2) t.what = Hit::Report;
      else if (leaveArea().contains(x, y)) t.what = !wide && inCheck ? Hit::Back : Hit::Leave;
      return t;
    }
    const bool listShown = wide || !inCheck;
    const bool checkShown = wide || inCheck;
    if (listShown && x < listW) {
      for (int i = 0; i < checks && i < capacity(); ++i) {
        if (row(i).contains(x, y)) {
          t.what = Hit::Row;
          t.index = i;
          return t;
        }
      }
      if (!wide) return t;
    }
    if (checkShown) {
      for (int b = 0; b < buttons; ++b) {
        if (button(b, buttons).contains(x, y)) {
          t.what = Hit::Button;
          t.index = b;
          return t;
        }
      }
      if (panel.contains(x, y)) {
        t.what = Hit::Panel;
        t.x = x - panel.x;
        t.y = y - panel.y;
      }
    }
    return t;
  }

private:
  static int sc(int v720, int height) { return v720 * height / 720; }
  static int scaleOf(int width, int height) {
    const int k = (width < height ? width : height) / 240;
    return k < 1 ? 1 : k;
  }
};

}  // namespace mc::hwtest
