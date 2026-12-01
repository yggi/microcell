#pragma once
#include <Arduino.h>
#include <M5Unified.h>
#include "controller.h"
#include "midi_router.h"
#include "net_manager.h"

class AtomDisplay {
public:
  void begin() {
    auto& lcd = M5.Display;
    canvas.setColorDepth(16);
    canvas.setPsram(true);
    hasCanvas = canvas.createSprite(lcd.width(), lcd.height()) != nullptr;
    if (!hasCanvas) {
      // Fallback to internal SRAM sprite if PSRAM allocation unavailable
      canvas.setPsram(false);
      hasCanvas = canvas.createSprite(lcd.width(), lcd.height()) != nullptr;
    }
    if (hasCanvas) canvas.setTextWrap(false);
    lcd.setTextWrap(false);
  }

  void render(SynthController& ctrl, const MidiRouter& router, NetManager& net,
              uint32_t nowMs, bool force = false) {
    uint8_t dotMask = computeDotMask(router, nowMs);
    bool dotsChanged = (dotMask != prevDotMask);
    bool netDirty = net.consumeDirty();
    bool ctrlDirty = ctrl.consumeLcdDirty();

    if (!force) {
      if (!ctrlDirty && !netDirty && !dotsChanged) return;
      if (nowMs - lastDrawMs < 55) {
        // Re-arm pending redraw so dirty state is never lost during throttle window
        pendingRedraw = true;
        return;
      }
    }

    pendingRedraw = false;
    prevDotMask = dotMask;
    lastDrawMs = nowMs;

    if (hasCanvas) {
      drawTo(canvas, ctrl, router, net, dotMask);
      canvas.pushSprite(0, 0);
    } else {
      M5.Display.startWrite();
      drawTo(M5.Display, ctrl, router, net, dotMask);
      M5.Display.endWrite();
    }
  }

  void flushPending(SynthController& ctrl, const MidiRouter& router, NetManager& net, uint32_t nowMs) {
    if (pendingRedraw && (nowMs - lastDrawMs >= 55)) {
      render(ctrl, router, net, nowMs, true);
    }
  }

private:
  M5Canvas canvas{&M5.Display};
  bool hasCanvas = false;
  bool pendingRedraw = false;
  uint8_t prevDotMask = 0xFF;
  uint32_t lastDrawMs = 0;

  static uint8_t computeDotMask(const MidiRouter& router, uint32_t nowMs) {
    uint8_t m = 0;
    if (router.usbActive(nowMs))  m |= 0x01;
    if (router.busAActive(nowMs)) m |= 0x02;
    if (router.busBActive(nowMs)) m |= 0x04;
    if (router.busCActive(nowMs)) m |= 0x08;
    return m;
  }

  static uint16_t busBadgeColor(BusRoute r) {
    switch (r) {
      case BusRoute::BusA_Sam:   return TFT_CYAN;
      case BusRoute::BusB_Mixer: return TFT_MAGENTA;
      case BusRoute::BusC_Ext:   return TFT_YELLOW;
      case BusRoute::BusA_And_C: return TFT_GREEN;
    }
    return TFT_CYAN;
  }

  template <typename Gfx>
  static void drawGauge(Gfx& g, int y, const char* lbl, uint8_t val, uint16_t col, bool centerTick) {
    g.setTextSize(1);
    g.setTextColor(TFT_LIGHTGREY, TFT_BLACK);
    g.setCursor(2, y);
    g.print(lbl);

    const int bx = 24, bw = 78, bh = 8;
    g.drawRect(bx, y, bw, bh, TFT_DARKGREY);
    int fillW = (static_cast<int>(val) * (bw - 2)) / 127;
    if (fillW > 0) {
      g.fillRect(bx + 1, y + 1, fillW, bh - 2, col);
    }
    if (centerTick) {
      g.drawFastVLine(bx + bw / 2, y, bh, TFT_WHITE);
    }

    g.setTextColor(TFT_WHITE, TFT_BLACK);
    g.setCursor(105, y);
    g.printf("%3d", val);
  }

  template <typename Gfx>
  static void drawTo(Gfx& g, const SynthController& ctrl, const MidiRouter& router,
                     const NetManager& net, uint8_t dotMask) {
    const uint8_t ch = ctrl.activeChannel();
    const auto& st = router.synth().channel(ch);
    const BusRoute route = ctrl.activeRoute();

    g.fillScreen(TFT_BLACK);
    g.setTextSize(1);

    // --- Top Bar Row 1: CH, Page, Bus Badge, DAW & Wi-Fi status dots ---
    g.setTextColor(ch == 10 ? TFT_ORANGE : TFT_CYAN, TFT_BLACK);
    g.setCursor(2, 2);
    g.printf(ch == 10 ? "DRUM" : "CH%02d", ch);

    g.setTextColor(TFT_WHITE, TFT_BLACK);
    g.setCursor(29, 2);
    g.print(ctrl.pageName());

    uint16_t bCol = busBadgeColor(route);
    g.fillRoundRect(58, 1, 24, 10, 2, bCol);
    g.setTextColor(TFT_BLACK, bCol);
    g.setCursor(61, 2);
    g.print(busRouteShortName(route));

    // DAW dot (green = active, yellow = waiting)
    g.fillCircle(104, 6, 3, ctrl.isDawActive() ? TFT_GREEN : TFT_YELLOW);

    // Wi-Fi dot (cyan = STA, orange = AP, yellow = connecting, darkgrey = off)
    uint16_t wCol = TFT_DARKGREY;
    if (net.currentState() == NetManager::State::RunningSta) wCol = TFT_CYAN;
    else if (net.currentState() == NetManager::State::RunningAp) wCol = TFT_ORANGE;
    else if (net.currentState() == NetManager::State::ConnectingSta) wCol = TFT_YELLOW;
    g.fillCircle(118, 6, 3, wCol);

    // --- Top Bar Row 2: Live Activity Dots (U, A, B, C) ---
    const char* labels[4] = {"U", "A", "B", "C"};
    const uint16_t cols[4] = {TFT_GREEN, TFT_CYAN, TFT_MAGENTA, TFT_YELLOW};
    for (int i = 0; i < 4; ++i) {
      int x = 4 + i * 32;
      bool on = (dotMask & (1 << i)) != 0;
      g.setTextColor(on ? cols[i] : TFT_DARKGREY, TFT_BLACK);
      g.setCursor(x, 14);
      g.print(labels[i]);
      if (on) {
        g.fillCircle(x + 12, 17, 3, cols[i]);
      } else {
        g.drawCircle(x + 12, 17, 3, TFT_DARKGREY);
      }
    }

    g.drawFastHLine(2, 24, 124, TFT_DARKGREY);

    // --- Center View (Context-Aware) ---
    if (net.isActive()) {
      // Network / OTA Mode View
      uint16_t mCol = (net.currentState() == NetManager::State::RunningSta) ? TFT_GREEN
                    : (net.currentState() == NetManager::State::RunningAp)  ? TFT_ORANGE
                                                                            : TFT_YELLOW;
      g.setTextColor(mCol, TFT_BLACK);
      g.setCursor(4, 28);
      g.printf("WIFI: %s", net.modeLabel());

      g.setTextColor(TFT_WHITE, TFT_BLACK);
      g.setCursor(4, 41);
      g.printf("SSID:%s", net.currentSsid());

      g.setTextColor(TFT_CYAN, TFT_BLACK);
      g.setCursor(4, 54);
      g.printf("IP:%s", net.currentIp());

      g.setTextColor(TFT_LIGHTGREY, TFT_BLACK);
      g.setCursor(4, 67);
      g.printf("%s.local", net.mdnsHost());

      if (net.isOtaActive()) {
        g.setTextColor(TFT_YELLOW, TFT_BLACK);
        g.setCursor(4, 79);
        g.printf("OTA FLASH %3d%%", net.otaProgress());
        g.drawRect(4, 89, 120, 8, TFT_DARKGREY);
        int w = (static_cast<int>(net.otaProgress()) * 118) / 100;
        if (w > 0) g.fillRect(5, 90, w, 6, TFT_GREEN);
      } else {
        g.setTextColor(TFT_DARKGREY, TFT_BLACK);
        g.setCursor(4, 84);
        g.print("HTTP :80  UDP :5555");
      }
    } else {
      // Performance Mode View: Patch + 4 Compact Horizontal Bar Gauges
      g.setTextColor(TFT_WHITE, TFT_BLACK);
      g.setCursor(2, 28);
      g.printf("%03d %s", st.program, ctrl.currentPatchName());

      drawGauge(g, 40, "VOL", st.muted ? 0 : st.volume, st.muted ? TFT_RED : TFT_GREEN, false);
      drawGauge(g, 52, "CUT", st.cutoff, TFT_CYAN, true);
      drawGauge(g, 64, "RES", st.resonance, TFT_ORANGE, true);
      drawGauge(g, 76, "REV", st.reverb, TFT_MAGENTA, false);

      g.setTextColor(TFT_LIGHTGREY, TFT_BLACK);
      g.setCursor(2, 89);
      g.printf("MST:%03d", router.synth().globals().masterVol);
      if (st.muted) {
        g.setTextColor(TFT_RED, TFT_BLACK);
        g.setCursor(54, 89);
        g.print("MUTE");
      }
      if (st.glideOn) {
        g.setTextColor(TFT_MAGENTA, TFT_BLACK);
        g.setCursor(92, 89);
        g.print("GLD");
      }
    }

    // --- Bottom Strip: Last Tweaked Parameter ---
    g.drawFastHLine(2, 100, 124, TFT_DARKGREY);
    g.setTextColor(TFT_YELLOW, TFT_BLACK);
    g.setCursor(4, 104);
    g.print(ctrl.lastParamLabel());

    g.setTextColor(TFT_GREEN, TFT_BLACK);
    g.setCursor(4, 116);
    g.print(ctrl.lastParamValue());
  }
};
