#pragma once
#include <Arduino.h>
#include <M5Unified.h>
#include "controller.h"

class AtomDisplay {
public:
  void render(SynthController& ctrl, const Sam2695& synth, uint32_t nowMs) {
    if (nowMs - lastDrawMs < 65) return; // Cap LCD refresh at ~15 Hz
    if (!ctrl.consumeLcdDirty()) return;
    lastDrawMs = nowMs;

    auto& lcd = M5.Display;
    const uint8_t ch = ctrl.activeChannel();
    const auto& st = synth.channel(ch);

    lcd.startWrite();
    lcd.fillScreen(TFT_BLACK);

    // Header bar
    lcd.setTextSize(1);
    lcd.setTextColor(TFT_CYAN, TFT_BLACK);
    lcd.setCursor(4, 4);
    lcd.printf("CH%02d [%s]", ch, ctrl.pageName());
    lcd.fillCircle(118, 7, 4, ctrl.isDawActive() ? TFT_GREEN : TFT_YELLOW);

    // Current GM patch name
    lcd.setTextColor(TFT_WHITE, TFT_BLACK);
    lcd.setCursor(4, 22);
    lcd.printf("%03d %s", st.program, ctrl.currentPatchName());

    // Divider
    lcd.drawFastHLine(4, 38, 120, TFT_DARKGREY);

    // Last tweaked parameter & value
    lcd.setTextColor(TFT_YELLOW, TFT_BLACK);
    lcd.setCursor(4, 48);
    lcd.println(ctrl.lastParamLabel());

    lcd.setTextColor(TFT_GREEN, TFT_BLACK);
    lcd.setCursor(4, 64);
    lcd.println(ctrl.lastParamValue());

    // Quick mix summary footer
    lcd.drawFastHLine(4, 86, 120, TFT_DARKGREY);
    lcd.setTextColor(TFT_LIGHTGREY, TFT_BLACK);
    lcd.setCursor(4, 94);
    lcd.printf("V:%03d R:%03d C:%03d", st.muted ? 0 : st.volume, st.reverb, st.cutoff);
    lcd.setCursor(4, 110);
    lcd.printf("MST:%03d %s", synth.globals().masterVol, st.muted ? "MUTE" : "");

    lcd.endWrite();
  }

private:
  uint32_t lastDrawMs = 0;
};
