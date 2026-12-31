// A stand-in for M5Unified for tools/fifth_face: each drawing call printed as a line render.py draws.
#pragma once
#include <cstdint>
#include <cstdio>
#include <string>
// Arduino.h's own macro: a name the face can't use, so the simulator refuses it as the firmware's build does.
#define word(...) makeWord(__VA_ARGS__)
namespace lgfx { struct swap565_t { uint16_t raw; }; inline uint16_t color565(uint8_t r, uint8_t g, uint8_t b) { return (uint16_t)(((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3)); } }
struct Font { int px; };
namespace fonts { inline const Font DejaVu12{12}, DejaVu18{18}, DejaVu24{24}, DejaVu40{40}, DejaVu72{72}; }
enum Datum { top_left, middle_left, middle_center, middle_right, bottom_center, bottom_right, top_center, top_right, bottom_left };
struct Gfx {
  int font = 12; int datum = 0; uint16_t fg = 0, bg = 0;
  void startWrite() {} void endWrite() {}
  void setFont(const Font* f) { font = f->px; }
  void setTextDatum(Datum d) { datum = d; }
  void setTextColor(uint16_t f, uint16_t b) { fg = f; bg = b; }
  int cx0 = 0, cy0 = 0, cx1 = 1 << 20, cy1 = 1 << 20;  // the clip, kept to by plain rectangles alone
  void fillRect(int x, int y, int w, int h, uint16_t c) {
    const int x1 = x + w < cx1 ? x + w : cx1, y1 = y + h < cy1 ? y + h : cy1;
    x = x > cx0 ? x : cx0, y = y > cy0 ? y : cy0, w = x1 - x, h = y1 - y;
    if (w > 0 && h > 0) printf("rect %d %d %d %d %u\n", x, y, w, h, c);
  }
  void fillRoundRect(int x, int y, int w, int h, int r, uint16_t c) { printf("rrect %d %d %d %d %d %u\n", x, y, w, h, r, c); }
  void drawRoundRect(int x, int y, int w, int h, int r, uint16_t c) { printf("orrect %d %d %d %d %d %u\n", x, y, w, h, r, c); }
  void drawRect(int x, int y, int w, int h, uint16_t c) { printf("orect %d %d %d %d %u\n", x, y, w, h, c); }
  void fillTriangle(int x0, int y0, int x1, int y1, int x2, int y2, uint16_t c) { printf("tri %d %d %d %d %d %d %u\n", x0, y0, x1, y1, x2, y2, c); }
  void fillCircle(int x, int y, int r, uint16_t c) { printf("circle %d %d %d %u\n", x, y, r, c); }
  void drawCircle(int x, int y, int r, uint16_t c) { printf("ocircle %d %d %d %u\n", x, y, r, c); }
  void drawLine(int x0, int y0, int x1, int y1, uint16_t c) { printf("wline %d %d %d %d 0.5 %u\n", x0, y0, x1, y1, c); }
  void drawWideLine(int x0, int y0, int x1, int y1, float r, uint16_t c) { printf("wline %d %d %d %d %f %u\n", x0, y0, x1, y1, r, c); }
  void fillArc(int x, int y, int r0, int r1, float a0, float a1, uint16_t c) { printf("arc %d %d %d %d %f %f %u\n", x, y, r0, r1, a0, a1, c); }
  void drawString(const char* s, int x, int y) { printf("text %d %d %d %d %u\t%s\n", x, y, font, datum, fg, s); }
  // DejaVu Sans's advances (per 1000 px of size, ' ' to '~'), as render.py draws it
  int textWidth(const char* s) const {
    static const short W[95] = {317,400,459,837,636,950,779,274,390,390,500,837,317,360,317,336,636,636,636,636,636,636,636,636,636,636,336,336,837,837,837,530,1000,684,686,698,770,631,575,774,751,294,294,655,557,862,748,787,603,787,694,634,610,731,684,988,685,610,685,390,336,390,837,500,500,612,634,549,634,615,352,634,633,277,277,579,277,974,633,611,634,634,411,521,392,633,591,817,591,591,524,636,336,636,837};
    long sum = 0;
    for (; *s; ++s) sum += (*s >= 32 && *s < 127) ? W[*s - 32] : 600;
    return (int)(sum * font / 1000);
  }
  void setClipRect(int x, int y, int w, int h) { cx0 = x, cy0 = y, cx1 = x + w, cy1 = y + h; }
  void clearClipRect() { cx0 = cy0 = 0, cx1 = cy1 = 1 << 20; }
  struct PanelCfg { int offset_rotation = 0, panel_width = 720, panel_height = 1280; };
  struct Panel { PanelCfg c; const PanelCfg& config() const { return c; } };
  Panel* getPanel() { return nullptr; } int getRotation() const { return 1; } void setRotation(int) {}
  void pushImage(int, int, int, int, const lgfx::swap565_t*) {}
};
namespace lgfx { using LovyanGFX = Gfx; }
inline uint32_t stubMillis = 0;  // the time a desktop tool says it is
inline uint32_t millis() { return stubMillis; }
// The back buffer: no buffer here, so the view draws straight into the printed calls.
struct M5Canvas : Gfx {
  explicit M5Canvas(Gfx*) {}
  void setColorDepth(int) {} void setPsram(bool) {} void* createSprite(int, int) { return nullptr; }
  void* getBuffer() const { return nullptr; }
  bool deleteSprite() { return true; } void setRotation(int) {} int width() const { return 0; } int height() const { return 0; }
  void fillScreen(uint16_t) {} void drawPixel(int, int, uint16_t) {}
  void pushSprite(Gfx*, int, int) {}
};
struct M5Class { Gfx Display; };
inline M5Class M5;
