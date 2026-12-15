// A stand-in for M5Unified for tools/fifth_face: each drawing call printed as a line render.py draws.
#pragma once
#include <cstdint>
#include <cstdio>
#include <string>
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
  void fillRect(int x, int y, int w, int h, uint16_t c) { printf("rect %d %d %d %d %u\n", x, y, w, h, c); }
  void fillRoundRect(int x, int y, int w, int h, int r, uint16_t c) { printf("rrect %d %d %d %d %d %u\n", x, y, w, h, r, c); }
  void drawRoundRect(int x, int y, int w, int h, int r, uint16_t c) { printf("orrect %d %d %d %d %d %u\n", x, y, w, h, r, c); }
  void drawRect(int x, int y, int w, int h, uint16_t c) { printf("orect %d %d %d %d %u\n", x, y, w, h, c); }
  void fillTriangle(int x0, int y0, int x1, int y1, int x2, int y2, uint16_t c) { printf("tri %d %d %d %d %d %d %u\n", x0, y0, x1, y1, x2, y2, c); }
  void fillCircle(int x, int y, int r, uint16_t c) { printf("circle %d %d %d %u\n", x, y, r, c); }
  void fillArc(int x, int y, int r0, int r1, float a0, float a1, uint16_t c) { printf("arc %d %d %d %d %f %f %u\n", x, y, r0, r1, a0, a1, c); }
  void drawString(const char* s, int x, int y) { printf("text %d %d %d %d %u\t%s\n", x, y, font, datum, fg, s); }
  int textWidth(const char* s) const { return (int)(std::string(s).size() * font * 0.6); }
  void setClipRect(int, int, int, int) {} void clearClipRect() {}
  struct PanelCfg { int offset_rotation = 0, panel_width = 720, panel_height = 1280; };
  struct Panel { PanelCfg c; const PanelCfg& config() const { return c; } };
  Panel* getPanel() { return nullptr; } int getRotation() const { return 1; } void setRotation(int) {}
  void pushImage(int, int, int, int, const lgfx::swap565_t*) {}
};
namespace lgfx { using LovyanGFX = Gfx; }
inline uint32_t millis() { return 0; }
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
