#pragma once
#include <Arduino.h>
#include <M5Unified.h>
#include "controller.h"

class AtomDisplay {
public:
  void begin() {
    auto& lcd = M5.Display;
    canvas.setColorDepth(16);
    canvas.setPsram(false);
    hasCanvas = canvas.createSprite(lcd.width(), lcd.height()) != nullptr;
    if (hasCanvas) {
      canvas.setTextWrap(false);
    }
    lcd.setTextWrap(false);
  }

  void render(SynthController& ctrl, const Sam2695& synth, uint32_t nowMs, bool force = false) {
    if (!force) {
      if (nowMs - lastDrawMs < 65) return; // Cap LCD refresh at ~15 Hz
      if (!ctrl.consumeLcdDirty()) return;
    } else {
      ctrl.consumeLcdDirty();
    }
    lastDrawMs = nowMs;

    if (hasCanvas) {
      drawTo(canvas, ctrl, synth);
      canvas.pushSprite(0, 0);
    } else {
      M5.Display.startWrite();
      drawTo(M5.Display, ctrl, synth);
      M5.Display.endWrite();
    }
  }

private:
  M5Canvas canvas{&M5.Display};
  bool hasCanvas = false;
  uint32_t lastDrawMs = 0;

  template <typename Gfx>
  static void drawTo(Gfx& g, const SynthController& ctrl, const Sam2695& synth) {
    const uint8_t ch = ctrl.activeChannel();
    const auto& st = synth.channel(ch);

    g.fillScreen(TFT_BLACK);

    // Header bar: Channel + Page + USB/DAW status LED
    g.setTextSize(1);
    g.setTextColor(ch == 10 ? TFT_ORANGE : TFT_CYAN, TFT_BLACK);
    g.setCursor(4, 4);
    g.printf(ch == 10 ? "DRUM [%s]" : "CH%02d [%s]", ch, ctrl.pageName());
    g.fillCircle(120, 7, 4, ctrl.isDawActive() ? TFT_GREEN : TFT_YELLOW);

    // Current GM patch / drum kit name
    g.setTextColor(TFT_WHITE, TFT_BLACK);
    g.setCursor(4, 19);
    g.printf("%03d %s", st.program, ctrl.currentPatchName());

    g.drawFastHLine(4, 32, 120, TFT_DARKGREY);

    // Last tweaked parameter label
    g.setTextColor(TFT_YELLOW, TFT_BLACK);
    g.setCursor(4, 39);
    g.print(ctrl.lastParamLabel());

    // Parameter value + optional progress/bipolar bar
    const int8_t barVal = ctrl.lastParamBar();
    if (barVal >= 0) {
      g.setTextSize(2);
      g.setTextColor(TFT_GREEN, TFT_BLACK);
      g.setCursor(4, 52);
      g.print(ctrl.lastParamValue());
      g.setTextSize(1);

      const int bx = 4, by = 74, bw = 120, bh = 8;
      g.drawRect(bx, by, bw, bh, TFT_DARKGREY);
      if (ctrl.isLastParamBipolar()) {
        int mid = bx + bw / 2;
        g.drawFastVLine(mid, by + 1, bh - 2, TFT_LIGHTGREY);
        int delta = static_cast<int>(barVal) - 64;
        int span = (abs(delta) * (bw / 2 - 2)) / 64;
        if (delta < 0 && span > 0) {
          g.fillRect(mid - span, by + 1, span, bh - 2, TFT_CYAN);
        } else if (delta > 0 && span > 0) {
          g.fillRect(mid + 1, by + 1, span, bh - 2, TFT_CYAN);
        }
      } else {
        int fillW = (static_cast<int>(barVal) * (bw - 2)) / 127;
        if (fillW > 0) {
          g.fillRect(bx + 1, by + 1, fillW, bh - 2, TFT_GREEN);
        }
      }
    } else {
      g.setTextSize(1);
      g.setTextColor(TFT_GREEN, TFT_BLACK);
      g.setCursor(4, 56);
      g.print(ctrl.lastParamValue());
    }

    // Footer mix & state badges
    g.drawFastHLine(4, 90, 120, TFT_DARKGREY);
    g.setTextSize(1);
    g.setTextColor(TFT_LIGHTGREY, TFT_BLACK);
    g.setCursor(4, 97);
    g.printf("V:%03d R:%03d C:%03d", st.muted ? 0 : st.volume, st.reverb, st.cutoff);

    g.setCursor(4, 112);
    g.printf("MST:%03d", synth.globals().masterVol);
    if (st.muted) {
      g.setTextColor(TFT_RED, TFT_BLACK);
      g.setCursor(58, 112);
      g.print("MUTE");
    }
    if (st.glideOn) {
      g.setTextColor(TFT_MAGENTA, TFT_BLACK);
      g.setCursor(96, 112);
      g.print("GLD");
    }
  }
};
