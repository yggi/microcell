#pragma once
#include <cstdint>
#include <cstdio>
#include <cstring>

// Reusable, zero-heap, display-agnostic TFT/Canvas widget primitives (LovyanGFX / M5Canvas compatible).
// Designed for 128x128..320x240 musical-companion screens with a cohesive dark-studio aesthetic.
namespace mc::ui {

namespace pal {
constexpr uint16_t BG         = 0x0842; // Deep obsidian slate (#080810)
constexpr uint16_t SURFACE    = 0x10A3; // Elevated card surface (#101418)
constexpr uint16_t TRACK      = 0x18E4; // Recessed bar/cell background (#181C20)
constexpr uint16_t BORDER     = 0x2966; // Hairline steel border (#282C30)
constexpr uint16_t BORDER_HI  = 0x52AA; // Highlighted subtle border
constexpr uint16_t TEXT       = 0xEF7D; // Crisp warm white
constexpr uint16_t MUTED      = 0x8430; // Subtle secondary label grey
constexpr uint16_t DIM        = 0x39E7; // Inactive pip / disabled element

constexpr uint16_t CYAN       = 0x07FF; // Bus A / primary synth accent
constexpr uint16_t TEAL       = 0x04B5; // Tie tails / secondary cyan
constexpr uint16_t TEAL_DARK  = 0x0250; // Subtle ghost / tie background
constexpr uint16_t GREEN      = 0x2F4C; // Active / Play / Sequencer
constexpr uint16_t AMBER      = 0xFD20; // P-Lock / warning / accent
constexpr uint16_t ORANGE     = 0xFA60; // Drums / warm highlight
constexpr uint16_t MAGENTA    = 0xF81B; // Bus B (L6max) / Transpose armed
constexpr uint16_t VIOLET     = 0x99DF; // Euclidean / modulation
constexpr uint16_t RED        = 0xF945; // Mute / Rec / danger
constexpr uint16_t YELLOW     = 0xFFE0; // Copy source / Solo / value pop
constexpr uint16_t WHITE      = 0xFFFF;
} // namespace pal

inline constexpr int clampI(int v, int lo, int hi) {
  return (v < lo) ? lo : ((v > hi) ? hi : v);
}

// Compact ASCII progress bar formatter for monochrome OLED value lines (e.g. "[====----]" or "[--|--]").
inline void formatAsciiBar(char* out, size_t cap, int val, int minV, int maxV,
                           uint8_t width = 8, bool bipolar = false) {
  if (cap < static_cast<size_t>(width) + 3) {
    if (cap) out[0] = '\0';
    return;
  }
  int span = (maxV > minV) ? (maxV - minV) : 1;
  int clamped = clampI(val, minV, maxV);
  out[0] = '[';
  if (bipolar) {
    int mid = width / 2;
    int pos = ((clamped - minV) * static_cast<int>(width - 1) + span / 2) / span;
    for (uint8_t i = 0; i < width; ++i) {
      if (static_cast<int>(i) == pos) out[1 + i] = '|';
      else if ((pos >= mid && static_cast<int>(i) >= mid && static_cast<int>(i) < pos) ||
               (pos < mid && static_cast<int>(i) > pos && static_cast<int>(i) <= mid)) {
        out[1 + i] = '=';
      } else {
        out[1 + i] = (static_cast<int>(i) == mid) ? ':' : '-';
      }
    }
  } else {
    int filled = ((clamped - minV) * static_cast<int>(width) + span / 2) / span;
    for (uint8_t i = 0; i < width; ++i) {
      out[1 + i] = (static_cast<int>(i) < filled) ? '=' : '-';
    }
  }
  out[1 + width] = ']';
  out[2 + width] = '\0';
}

// Crisp rounded pill badge with centered 5x7 text.
template <typename Gfx>
inline void pill(Gfx& g, int x, int y, int w, int h, uint16_t bg, uint16_t fg, const char* text) {
  g.fillRoundRect(x, y, w, h, 2, bg);
  if (!text || !text[0]) return;
  int len = static_cast<int>(std::strlen(text));
  int tx = x + (w - len * 6) / 2;
  int ty = y + (h - 7) / 2;
  if (tx < x + 1) tx = x + 1;
  g.setTextSize(1);
  g.setTextColor(fg, bg);
  g.setCursor(tx, ty);
  g.print(text);
}

// Elevated card container with subtle rounded border.
template <typename Gfx>
inline void card(Gfx& g, int x, int y, int w, int h, uint16_t bg = pal::SURFACE, uint16_t border = pal::BORDER) {
  g.fillRoundRect(x, y, w, h, 3, bg);
  g.drawRoundRect(x, y, w, h, 3, border);
}

// Glowing hardware-style indicator dot.
template <typename Gfx>
inline void ledDot(Gfx& g, int cx, int cy, int r, bool active, uint16_t onCol, uint16_t offCol = pal::DIM) {
  if (active) {
    g.fillCircle(cx, cy, r, onCol);
    if (r >= 3) g.drawPixel(cx - 1, cy - 1, pal::WHITE); // Subtle specular glint
  } else {
    g.drawCircle(cx, cy, r, offCol);
  }
}

// Compact horizontal parameter meter with minimal label + exact numeric/bipolar readout.
// Supports both unipolar (0..maxVal) and bipolar (centered at maxVal/2) bars.
template <typename Gfx>
inline void hMeter(Gfx& g, int x, int y, int w, const char* lbl,
                   int val, int minVal, int maxVal, uint16_t col,
                   bool bipolar = false, const char* valStr = nullptr) {
  g.setTextSize(1);
  g.setTextColor(pal::MUTED, pal::BG);
  g.setCursor(x, y);
  g.print(lbl);

  char numBuf[10];
  if (!valStr) {
    if (bipolar) {
      int mid = (minVal + maxVal + 1) / 2;
      int d = val - mid;
      if (d == 0) std::snprintf(numBuf, sizeof(numBuf), "C");
      else if (d < 0) std::snprintf(numBuf, sizeof(numBuf), "L%d", -d);
      else std::snprintf(numBuf, sizeof(numBuf), "R%d", d);
    } else {
      std::snprintf(numBuf, sizeof(numBuf), "%d", val);
    }
    valStr = numBuf;
  }

  int vLen = static_cast<int>(std::strlen(valStr));
  g.setTextColor(pal::TEXT, pal::BG);
  g.setCursor(x + w - vLen * 6, y);
  g.print(valStr);

  // Sleek 4px recessed bar directly beneath label/value
  int by = y + 9;
  int bw = w;
  g.fillRoundRect(x, by, bw, 4, 1, pal::TRACK);
  int span = (maxVal > minVal) ? (maxVal - minVal) : 1;
  int clamped = clampI(val, minVal, maxVal);
  if (bipolar) {
    int midX = x + bw / 2;
    int posX = x + ((clamped - minVal) * (bw - 2)) / span + 1;
    int fx = (posX < midX) ? posX : midX;
    int fw = (posX < midX) ? (midX - posX) : (posX - midX);
    if (fw < 2) { fx = midX - 1; fw = 2; }
    g.fillRect(fx, by + 1, fw, 2, col);
    g.drawFastVLine(midX, by, 4, pal::BORDER_HI);
  } else {
    int fw = ((clamped - minVal) * (bw - 2)) / span;
    if (fw > 0) g.fillRect(x + 1, by + 1, fw, 2, col);
  }
}

// Vertical channel fader meter with peak cap, channel tag, mute/solo badges, and selection frame.
template <typename Gfx>
inline void vFader(Gfx& g, int x, int y, int w, int h,
                   uint8_t val, uint16_t col, bool selected, bool muted, bool solo,
                   char tagChar) {
  int barH = h - 9; // Reserve 9px at bottom for channel tag
  uint16_t borderCol = selected ? pal::WHITE : (solo ? pal::YELLOW : pal::BORDER);
  g.fillRoundRect(x, y, w, barH, 2, pal::TRACK);

  int innerH = barH - 2;
  int fh = (static_cast<int>(val) * innerH) / 127;
  uint16_t fillCol = muted ? pal::DIM : col;
  if (fh > 0) {
    int fy = y + barH - 1 - fh;
    g.fillRect(x + 1, fy, w - 2, fh, fillCol);
    // Crisp bright peak cap on top of active fader bar
    if (!muted && fh >= 2) {
      g.drawFastHLine(x + 1, fy, w - 2, pal::WHITE);
    }
  }
  if (muted) {
    g.drawLine(x + 2, y + 2, x + w - 3, y + barH - 3, pal::RED);
    g.drawLine(x + w - 3, y + 2, x + 2, y + barH - 3, pal::RED);
  }
  if (solo) {
    g.fillRect(x + 2, y + 1, w - 4, 2, pal::YELLOW);
  }
  g.drawRoundRect(x, y, w, barH, 2, borderCol);

  // Channel index tag below bar
  g.setTextSize(1);
  g.setTextColor(selected ? pal::WHITE : (muted ? pal::RED : pal::MUTED), pal::BG);
  g.setCursor(x + (w - 5) / 2, y + barH + 2);
  g.print(tagChar);
}

struct StepCellStyle {
  bool     inLen      = true;
  bool     active     = false;
  bool     inTieTail  = false;
  bool     tieRight   = false;
  bool     hasLocks   = false;
  bool     ghostDot   = false; // Other drum voice(s) active on same step
  bool     playhead   = false;
  bool     copySource = false;
  uint8_t  vel        = 100;   // 1..127 for velocity-proportional fill height
  uint16_t activeCol  = pal::CYAN;
};

// Sequencer step cell with velocity-proportional height fill, tie bar, P-lock pip, and playhead glow.
template <typename Gfx>
inline void stepCell(Gfx& g, int x, int y, int w, int h, const StepCellStyle& s) {
  uint16_t bg = s.inLen ? pal::TRACK : pal::BG;
  g.fillRoundRect(x, y, w, h, 2, bg);

  if (s.active) {
    int innerH = h - 2;
    int vh = clampI((static_cast<int>(s.vel) * innerH) / 127, 4, innerH);
    int vy = y + h - 1 - vh;
    g.fillRect(x + 1, vy, w - 2, vh, s.activeCol);
    g.drawFastHLine(x + 1, vy, w - 2, pal::WHITE); // Velocity crest line
  } else if (s.inTieTail) {
    int midY = y + h / 2 - 3;
    g.fillRect(x + 1, midY, w - 2, 6, pal::TEAL);
  } else if (s.ghostDot) {
    g.fillRoundRect(x + (w - 5) / 2, y + (h - 4) / 2, 5, 4, 1, pal::TEAL);
  }

  // Horizontal tie bridge into next cell on the same row
  if (s.tieRight) {
    g.fillRect(x + w - 1, y + h / 2 - 2, 4, 4, pal::CYAN);
  }

  uint16_t borderCol = s.copySource ? pal::YELLOW
                     : s.playhead   ? pal::WHITE
                     : s.inLen      ? pal::BORDER
                                    : pal::SURFACE;
  g.drawRoundRect(x, y, w, h, 2, borderCol);

  // Amber P-lock pip in top-right corner
  if (s.hasLocks && s.active) {
    g.fillRect(x + w - 4, y + 1, 3, 3, pal::AMBER);
  }
}

// Compact 2x4 Encoder Bank Map overlay card (matches Launchkey's 8 physical encoders!).
template <typename Gfx>
inline void encMap2x4(Gfx& g, int x, int y, int w, int h,
                      const char* title, const char* const labels[8],
                      const char* const vals[8], uint16_t accentCol) {
  card(g, x, y, w, h, pal::SURFACE, accentCol);

  // Header strip
  g.fillRoundRect(x + 1, y + 1, w - 2, 11, 2, accentCol);
  g.setTextSize(1);
  g.setTextColor(pal::BG, accentCol);
  g.setCursor(x + 4, y + 3);
  g.print(title);

  int cellW = (w - 6) / 4;
  int cellH = (h - 15) / 2;
  for (uint8_t i = 0; i < 8; ++i) {
    int col = i % 4;
    int row = i / 4;
    int cx = x + 3 + col * cellW;
    int cy = y + 14 + row * cellH;
    g.fillRoundRect(cx + 1, cy + 1, cellW - 2, cellH - 2, 2, pal::TRACK);
    g.setTextColor(pal::MUTED, pal::TRACK);
    g.setCursor(cx + 3, cy + 3);
    g.printf("%.4s", (labels && labels[i]) ? labels[i] : "-");
    if (vals && vals[i] && vals[i][0]) {
      g.setTextColor(pal::TEXT, pal::TRACK);
      g.setCursor(cx + 3, cy + 13);
      g.printf("%.4s", vals[i]);
    }
  }
}

// Sleek bottom parameter HUD with label, value, and optional normalized progress bar.
template <typename Gfx>
inline void paramFooter(Gfx& g, int x, int y, int w, int h,
                        const char* label, const char* value,
                        int barVal, int barMin, int barMax, bool hasBar, bool bipolar,
                        uint16_t accentCol) {
  card(g, x, y, w, h, pal::SURFACE, pal::BORDER);
  g.setTextSize(1);
  g.setTextColor(pal::AMBER, pal::SURFACE);
  g.setCursor(x + 4, y + 3);
  g.printf("%.10s", label ? label : "");

  if (value && value[0]) {
    int vLen = static_cast<int>(std::strlen(value));
    if (vLen > 10) vLen = 10;
    g.setTextColor(pal::TEXT, pal::SURFACE);
    g.setCursor(x + w - 4 - vLen * 6, y + 3);
    g.printf("%.10s", value);
  }

  int by = y + h - 6;
  int bw = w - 8;
  g.fillRoundRect(x + 4, by, bw, 3, 1, pal::TRACK);
  if (hasBar) {
    int span = (barMax > barMin) ? (barMax - barMin) : 1;
    int clamped = clampI(barVal, barMin, barMax);
    if (bipolar) {
      int midX = x + 4 + bw / 2;
      int posX = x + 4 + ((clamped - barMin) * (bw - 2)) / span + 1;
      int fx = (posX < midX) ? posX : midX;
      int fw = (posX < midX) ? (midX - posX) : (posX - midX);
      if (fw < 2) { fx = midX - 1; fw = 2; }
      g.fillRect(fx, by, fw, 3, accentCol);
      g.drawFastVLine(midX, by, 3, pal::WHITE);
    } else {
      int fw = ((clamped - barMin) * bw) / span;
      if (fw > 0) g.fillRect(x + 4, by, fw, 3, accentCol);
    }
  } else {
    // Subtle accent rule when popup is textual (no scalar bar)
    g.fillRect(x + 4, by + 1, bw / 3, 1, accentCol);
  }
}

} // namespace mc::ui
