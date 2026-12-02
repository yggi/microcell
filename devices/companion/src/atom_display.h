#pragma once
#include <Arduino.h>
#include <M5Unified.h>
#include <microcell/net_shell.h>
#include "controller.h"
#include "midi_router.h"
#include "sequencer.h"

class AtomDisplay {
public:
  void begin() {
    auto& lcd = M5.Display;
    canvas.setColorDepth(16);
    canvas.setPsram(true);
    hasCanvas = canvas.createSprite(lcd.width(), lcd.height()) != nullptr;
    if (!hasCanvas) {
      canvas.setPsram(false);
      hasCanvas = canvas.createSprite(lcd.width(), lcd.height()) != nullptr;
    }
    if (hasCanvas) canvas.setTextWrap(false);
    lcd.setTextWrap(false);
  }

  void render(SynthController& ctrl, const MidiRouter& router, const Sequencer& seq,
              mc::NetShell& net, uint32_t nowMs, bool force = false) {
    uint8_t dotMask = computeDotMask(router, nowMs);
    bool dotsChanged = (dotMask != prevDotMask);
    bool netDirty = net.consumeDirty();
    bool ctrlDirty = ctrl.consumeLcdDirty();

    if (!force) {
      if (!ctrlDirty && !netDirty && !dotsChanged) return;
      if (nowMs - lastDrawMs < 55) {
        pendingRedraw = true;
        return;
      }
    }

    pendingRedraw = false;
    prevDotMask = dotMask;
    lastDrawMs = nowMs;

    if (hasCanvas) {
      drawTo(canvas, ctrl, router, seq, net, dotMask);
      canvas.pushSprite(0, 0);
    } else {
      M5.Display.startWrite();
      drawTo(M5.Display, ctrl, router, seq, net, dotMask);
      M5.Display.endWrite();
    }
  }

  void flushPending(SynthController& ctrl, const MidiRouter& router, const Sequencer& seq,
                    mc::NetShell& net, uint32_t nowMs) {
    if (pendingRedraw && (nowMs - lastDrawMs >= 55)) {
      render(ctrl, router, seq, net, nowMs, true);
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

  static uint16_t busColor(BusRoute r) {
    switch (r) {
      case BusRoute::BusA_Sam:   return TFT_CYAN;
      case BusRoute::BusB_Mixer: return TFT_MAGENTA;
      case BusRoute::BusC_Ext:   return TFT_YELLOW;
      case BusRoute::BusA_And_C: return TFT_GREEN;
    }
    return TFT_CYAN;
  }

  template <typename Gfx>
  static void drawMiniGauge(Gfx& g, int x, int y, int w, const char* lbl, uint8_t val, uint16_t col) {
    g.setTextSize(1);
    g.setTextColor(TFT_LIGHTGREY, TFT_BLACK);
    g.setCursor(x, y);
    g.print(lbl);
    int bx = x + 20;
    int bw = w - 20;
    g.drawRect(bx, y + 1, bw, 6, TFT_DARKGREY);
    int fw = (static_cast<int>(val) * (bw - 2)) / 127;
    if (fw > 0) g.fillRect(bx + 1, y + 2, fw, 4, col);
  }

  template <typename Gfx>
  static void drawTo(Gfx& g, const SynthController& ctrl, const MidiRouter& router,
                     const Sequencer& seq, const mc::NetShell& net, uint8_t dotMask) {
    const uint8_t tIdx = ctrl.activeTrackIdx();
    const Track& tr = seq.track(tIdx);

    g.fillScreen(TFT_BLACK);
    g.setTextSize(1);

    // --- Top Bar (y = 0..14): BPM, Clock, Live U/A/B/C Dots, DAW & Wi-Fi ---
    if (seq.isRecording()) {
      g.fillCircle(5, 6, 3, TFT_RED);
    } else if (seq.isPlaying()) {
      g.fillTriangle(3, 3, 3, 9, 8, 6, TFT_GREEN);
    } else {
      g.fillRect(3, 4, 5, 5, TFT_DARKGREY);
    }

    g.setTextColor(TFT_WHITE, TFT_BLACK);
    g.setCursor(11, 2);
    g.printf("%3u", seq.bpm());

    g.setTextColor(TFT_DARKGREY, TFT_BLACK);
    g.setCursor(32, 2);
    g.print("INT");

    // 4 compact live activity dots (U A B C)
    const char* actLbl[4] = {"U", "A", "B", "C"};
    const uint16_t actCol[4] = {TFT_GREEN, TFT_CYAN, TFT_MAGENTA, TFT_YELLOW};
    for (int i = 0; i < 4; ++i) {
      int x = 55 + i * 14;
      bool on = (dotMask & (1 << i)) != 0;
      g.setTextColor(on ? actCol[i] : TFT_DARKGREY, TFT_BLACK);
      g.setCursor(x, 2);
      g.print(actLbl[i]);
      if (on) g.fillRect(x, 11, 5, 2, actCol[i]);
    }

    // DAW & Wi-Fi status dots on far right
    g.fillCircle(114, 6, 3, ctrl.isDawActive() ? TFT_GREEN : TFT_YELLOW);
    uint16_t wCol = TFT_DARKGREY;
    if (net.currentState() == mc::NetShell::State::RunningSta) wCol = TFT_CYAN;
    else if (net.currentState() == mc::NetShell::State::RunningAp) wCol = TFT_ORANGE;
    else if (net.currentState() == mc::NetShell::State::ConnectingSta) wCol = TFT_YELLOW;
    g.fillCircle(123, 6, 3, wCol);

    g.drawFastHLine(2, 14, 124, TFT_DARKGREY);

    // --- Center Canvas (y = 17..103): Context-Aware ---
    if (net.isActive()) {
      // Network / OTA Mode
      uint16_t mCol = (net.currentState() == mc::NetShell::State::RunningSta) ? TFT_GREEN
                    : (net.currentState() == mc::NetShell::State::RunningAp)  ? TFT_ORANGE
                                                                              : TFT_YELLOW;
      g.setTextColor(mCol, TFT_BLACK);
      g.setCursor(4, 20);
      g.printf("WIFI: %s", net.modeLabel());

      g.setTextColor(TFT_WHITE, TFT_BLACK);
      g.setCursor(4, 34);
      g.printf("SSID:%s", net.currentSsid());

      g.setTextColor(TFT_CYAN, TFT_BLACK);
      g.setCursor(4, 48);
      g.printf("IP:%s", net.currentIp());

      g.setTextColor(TFT_LIGHTGREY, TFT_BLACK);
      g.setCursor(4, 62);
      g.printf("%s.local", net.mdnsHost());

      if (net.isOtaActive()) {
        g.setTextColor(TFT_YELLOW, TFT_BLACK);
        g.setCursor(4, 78);
        g.printf("OTA FLASH %3d%%", net.otaProgress());
        g.drawRect(4, 89, 120, 9, TFT_DARKGREY);
        int w = (static_cast<int>(net.otaProgress()) * 118) / 100;
        if (w > 0) g.fillRect(5, 90, w, 7, TFT_GREEN);
      } else {
        g.setTextColor(TFT_DARKGREY, TFT_BLACK);
        g.setCursor(4, 82);
        g.print("HTTP :80  UDP :5555");
      }
    } else if (ctrl.currentWorkspace() == SynthController::Workspace::TrackMix) {
      // 8 Vertical Channel Level Bars (Tracks 1-8 default / Mixer Bank 0, L6max in Mixer Bank 1)
      bool showL6 = (ctrl.currentEncMode() == SynthController::EncMode::Mixer && ctrl.activeMixerBank() == 1);
      uint8_t l6Idx = ctrl.activeL6StripIdx();
      const int barTop = 18, barH = 38;
      for (uint8_t i = 0; i < 8; ++i) {
        int bx = 4 + i * 15;
        uint8_t lvl = showL6 ? router.l6().strip(i).level : seq.track(i).volume;
        bool muted = showL6 ? router.l6().effectiveMuted(i) : seq.isTrackEffectivelyMuted(i);
        bool sel = showL6 ? (i == l6Idx) : (i == tIdx);
        uint16_t col = showL6 ? TFT_MAGENTA : busColor(seq.track(i).bus);
        if (muted) col = TFT_DARKGREY;

        g.drawRect(bx, barTop, 11, barH, sel ? TFT_WHITE : TFT_DARKGREY);
        int fh = (static_cast<int>(lvl) * (barH - 2)) / 127;
        if (fh > 0) {
          g.fillRect(bx + 1, barTop + barH - 1 - fh, 9, fh, col);
        }
        if (muted) {
          g.drawLine(bx + 1, barTop + 1, bx + 9, barTop + barH - 2, TFT_RED);
          g.drawLine(bx + 9, barTop + 1, bx + 1, barTop + barH - 2, TFT_RED);
        }
      }

      // Active Track Patch or L6max Strip + 4 Compact Mini Gauges
      g.setTextColor(TFT_WHITE, TFT_BLACK);
      g.setCursor(4, 60);
      if (showL6) {
        const auto& s = router.l6().strip(l6Idx);
        bool l6Mut = router.l6().effectiveMuted(l6Idx);
        g.printf("L6M CH%d (BUS B)%s", l6Idx + 1, s.solo ? " S" : (l6Mut ? " M" : ""));
        drawMiniGauge(g, 3,  73, 60, "LVL", l6Mut ? 0 : s.level, l6Mut ? TFT_RED : TFT_MAGENTA);
        drawMiniGauge(g, 65, 73, 60, "PAN", s.pan, TFT_CYAN);
        drawMiniGauge(g, 3,  85, 60, "AX1", s.aux1, TFT_ORANGE);
        drawMiniGauge(g, 65, 85, 60, "AX2", s.aux2, TFT_GREEN);
      } else {
        g.printf("T%d %03d %.13s", tIdx + 1, tr.program, ctrl.trackPatchName(tIdx));
        bool trMut = seq.isTrackEffectivelyMuted(tIdx);
        drawMiniGauge(g, 3,  73, 60, "VOL", trMut ? 0 : tr.volume, trMut ? TFT_RED : TFT_GREEN);
        drawMiniGauge(g, 65, 73, 60, "CUT", tr.cutoff, TFT_CYAN);
        drawMiniGauge(g, 3,  85, 60, "RES", tr.resonance, TFT_ORANGE);
        drawMiniGauge(g, 65, 85, 60, "REV", tr.reverb, TFT_MAGENTA);
      }

      // Status tags (Transpose / Glide)
      char trStr[18];
      seq.transposer().formatShort(trStr, sizeof(trStr));
      g.setTextColor(seq.transposer().armed ? TFT_MAGENTA : TFT_LIGHTGREY, TFT_BLACK);
      g.setCursor(4, 95);
      g.printf("TR:%s %s", trStr, tr.glideOn ? "GLD" : "");
    } else if (ctrl.currentWorkspace() == SynthController::Workspace::Sequencer ||
               ctrl.currentWorkspace() == SynthController::Workspace::Euclidean) {
      bool drumLane = (ctrl.currentWorkspace() == SynthController::Workspace::Sequencer && ctrl.isDrumSeqTrack());
      uint8_t selDrum = ctrl.selectedDrumNote();
      int8_t copySrc = ctrl.copySourceStep();

      // Header: Workspace + Track + Step Bank
      g.setTextColor(drumLane ? TFT_ORANGE : TFT_CYAN, TFT_BLACK);
      g.setCursor(4, 18);
      if (drumLane) {
        g.printf("DRM:%.9s", ctrl.selectedDrumName());
      } else {
        g.printf("%s T%d:%s", ctrl.workspaceShortName(), tIdx + 1, tr.label);
      }
      g.setTextColor(TFT_LIGHTGREY, TFT_BLACK);
      g.setCursor(92, 18);
      g.print(ctrl.activeStepBank() == 0 ? "1-16" : "17-32");

      // 2x8 Step Matrix (cells 13x18px) with Tie bars, Drum-lane ghosts, and Copy source highlight
      uint16_t tCol = busColor(tr.bus);
      for (uint8_t i = 0; i < 16; ++i) {
        uint8_t sIdx = static_cast<uint8_t>(ctrl.activeStepBank() * 16 + i);
        int col = i % 8;
        int row = i / 8;
        int cx = 4 + col * 15;
        int cy = 30 + row * 22;

        bool inLen   = (sIdx < tr.length);
        bool active  = inLen && tr.steps[sIdx].active;
        bool locked  = active && tr.steps[sIdx].hasLocks();
        bool head    = seq.isPlaying() && (tr.curStep == sIdx);
        bool isCopy  = (copySrc == static_cast<int8_t>(sIdx));
        bool hasSelD = drumLane && inLen && seq.stepHasNote(tIdx, sIdx, selDrum);
        bool inTie   = !drumLane && inLen && !active && seq.isStepInTieTail(tIdx, sIdx);

        if (drumLane) {
          if (hasSelD) {
            g.fillRect(cx + 1, cy + 1, 11, 16, TFT_ORANGE);
          } else if (active) {
            g.fillRect(cx + 1, cy + 1, 11, 16, 0x10A2);
            g.fillRect(cx + 4, cy + 7, 5, 4, TFT_DARKCYAN); // Other drum voice(s) ghost
          } else if (inLen) {
            g.fillRect(cx + 1, cy + 1, 11, 16, 0x10A2);
          }
        } else {
          if (active) {
            g.fillRect(cx + 1, cy + 1, 11, 16, tCol);
          } else if (inTie) {
            g.fillRect(cx + 1, cy + 4, 11, 10, TFT_DARKCYAN); // Sustained tie tail
          } else if (inLen) {
            g.fillRect(cx + 1, cy + 1, 11, 16, 0x10A2);
          }
          // Connect horizontal tie link to next cell in same row
          if (inLen && col < 7 && ((active && tr.steps[sIdx].tieSteps > 1) || inTie)) {
            if (seq.isStepInTieTail(tIdx, static_cast<uint8_t>(sIdx + 1))) {
              g.fillRect(cx + 12, cy + 7, 4, 4, TFT_CYAN);
            }
          }
        }

        uint16_t borderCol = isCopy ? TFT_YELLOW : (head ? TFT_WHITE : (inLen ? TFT_DARKGREY : 0x2104));
        g.drawRect(cx, cy, 13, 18, borderCol);
        if (locked && (!drumLane || hasSelD)) {
          g.fillRect(cx + 8, cy + 2, 3, 3, TFT_YELLOW);
        }
      }

      // Context Banner (Drum Lane Picker hint OR Transposition Banner)
      uint16_t banBg = drumLane ? 0x4140 : (seq.transposer().armed ? 0x4010 : 0x18E3);
      g.fillRoundRect(4, 77, 120, 14, 3, banBg);
      g.setTextColor(TFT_WHITE, banBg);
      g.setCursor(8, 80);
      if (drumLane) {
        g.print("Shift+Pad: Pick Drum");
      } else {
        char banner[24];
        seq.transposer().formatBanner(banner, sizeof(banner));
        g.print(banner);
      }

      g.setTextColor(TFT_LIGHTGREY, TFT_BLACK);
      g.setCursor(4, 94);
      if (ctrl.currentWorkspace() == SynthController::Workspace::Euclidean) {
        g.printf("P:%d/%d R:%d %s", tr.euclid.pulses, tr.euclid.steps,
                 tr.euclid.rotation, Sequencer::DIV_NAMES[tr.clockDivIdx % 6]);
      } else {
        g.printf("LEN:%2d %s %s", tr.length, Sequencer::DIV_NAMES[tr.clockDivIdx % 6],
                 mc::music::SCALE_NAMES[static_cast<uint8_t>(seq.transposer().scale)]);
      }
    } else {
      // Drum Pads View (Track 4 - SAM2695 Ch 10)
      const Track& drm = seq.track(3);
      g.setTextColor(TFT_ORANGE, TFT_BLACK);
      g.setCursor(4, 20);
      g.print("DRUM PADS (CH 10)");

      g.setTextColor(TFT_WHITE, TFT_BLACK);
      g.setCursor(4, 34);
      g.printf("%03d %s", drm.program, gm::drumKitName(drm.program));

      g.setTextColor(TFT_YELLOW, TFT_BLACK);
      g.setCursor(4, 52);
      g.print("Selected / Last:");

      g.setTextSize(2);
      g.setTextColor(TFT_GREEN, TFT_BLACK);
      g.setCursor(4, 64);
      g.printf("%.10s", ctrl.selectedDrumName());
      g.setTextSize(1);

      // Velocity bar
      g.drawRect(4, 86, 120, 10, TFT_DARKGREY);
      int vw = (static_cast<int>(ctrl.lastDrumVel()) * 118) / 127;
      if (vw > 0) g.fillRect(5, 87, vw, 8, TFT_ORANGE);
    }

    // --- Bottom Strip (y = 104..127): Workspace + Active Bus/Ch + Enc Bank + Last Param ---
    g.drawFastHLine(2, 104, 124, TFT_DARKGREY);
    g.setTextColor(busColor(tr.bus), TFT_BLACK);
    g.setCursor(3, 107);
    g.printf("%s %s C%02d [%s]", ctrl.workspaceShortName(), busRouteShortName(tr.bus),
             tr.midiCh, ctrl.encModeShortName());

    g.setTextColor(TFT_YELLOW, TFT_BLACK);
    g.setCursor(3, 118);
    g.printf("%.8s ", ctrl.lastParamLabel());
    g.setTextColor(TFT_GREEN, TFT_BLACK);
    g.print(ctrl.lastParamValue());
  }
};
