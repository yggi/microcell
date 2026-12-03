#pragma once
#include <Arduino.h>
#include <M5Unified.h>
#include <microcell/net_shell.h>
#include "controller.h"
#include "midi_router.h"
#include "sequencer.h"
#include "ui/tft_widgets.h"

// Flicker-free PSRAM-buffered 128x128 IPS display renderer built on reusable ui:: widgets.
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
    bool beatOn = seq.isPlaying() && ((seq.tickCount() % 24U) < 6U);
    bool beatChanged = (beatOn != prevBeatOn);
    bool netDirty = net.consumeDirty();
    bool ctrlDirty = ctrl.consumeLcdDirty();

    if (!force) {
      if (!ctrlDirty && !netDirty && !dotsChanged && !beatChanged) return;
      if (nowMs - lastDrawMs < 50) {
        pendingRedraw = true;
        return;
      }
    }

    pendingRedraw = false;
    prevDotMask = dotMask;
    prevBeatOn = beatOn;
    lastDrawMs = nowMs;

    if (hasCanvas) {
      drawTo(canvas, ctrl, router, seq, net, dotMask, nowMs);
      canvas.pushSprite(0, 0);
    } else {
      M5.Display.startWrite();
      drawTo(M5.Display, ctrl, router, seq, net, dotMask, nowMs);
      M5.Display.endWrite();
    }
  }

  void flushPending(SynthController& ctrl, const MidiRouter& router, const Sequencer& seq,
                    mc::NetShell& net, uint32_t nowMs) {
    if (pendingRedraw && (nowMs - lastDrawMs >= 50)) {
      render(ctrl, router, seq, net, nowMs, true);
    }
  }

private:
  M5Canvas canvas{&M5.Display};
  bool hasCanvas = false;
  bool pendingRedraw = false;
  uint8_t prevDotMask = 0xFF;
  bool prevBeatOn = false;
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
      case BusRoute::BusA_Sam:   return ui::pal::CYAN;
      case BusRoute::BusB_Mixer: return ui::pal::MAGENTA;
      case BusRoute::BusC_Ext:   return ui::pal::AMBER;
      case BusRoute::BusA_And_C: return ui::pal::GREEN;
    }
    return ui::pal::CYAN;
  }

  static uint16_t workspaceColor(SynthController::Workspace ws) {
    switch (ws) {
      case SynthController::Workspace::TrackMix:  return ui::pal::CYAN;
      case SynthController::Workspace::Sequencer: return ui::pal::GREEN;
      case SynthController::Workspace::Euclidean: return ui::pal::VIOLET;
      case SynthController::Workspace::DrumPads:  return ui::pal::ORANGE;
    }
    return ui::pal::CYAN;
  }

  static uint16_t encModeColor(SynthController::EncMode m, uint8_t bank) {
    switch (m) {
      case SynthController::EncMode::Plugin:    return bank == 0 ? ui::pal::CYAN : ui::pal::VIOLET;
      case SynthController::EncMode::Mixer:     return bank == 0 ? ui::pal::GREEN : ui::pal::MAGENTA;
      case SynthController::EncMode::Sends:     return bank == 0 ? ui::pal::ORANGE : ui::pal::TEAL;
      case SynthController::EncMode::Transport: return bank == 0 ? ui::pal::AMBER : ui::pal::VIOLET;
    }
    return ui::pal::CYAN;
  }

  template <typename Gfx>
  static void drawTopBar(Gfx& g, const SynthController& ctrl, const Sequencer& seq,
                         const mc::NetShell& net, uint8_t dotMask) {
    // Transport glyph
    if (seq.isRecording()) {
      g.fillCircle(6, 6, 3, ui::pal::RED);
    } else if (seq.isPlaying()) {
      g.fillTriangle(4, 3, 4, 10, 9, 6, ui::pal::GREEN);
    } else {
      g.fillRect(4, 4, 5, 5, ui::pal::MUTED);
    }

    // BPM + quarter-note beat pulse pip
    g.setTextSize(1);
    g.setTextColor(ui::pal::TEXT, ui::pal::BG);
    g.setCursor(12, 3);
    g.printf("%3u", seq.bpm());

    bool beatFlash = seq.isPlaying() && ((seq.tickCount() % 24U) < 6U);
    ui::ledDot(g, 35, 6, 2, beatFlash, ui::pal::CYAN, ui::pal::DIM);

    // 4 live MIDI bus activity indicators (U A B C)
    const char* actLbl[4] = {"U", "A", "B", "C"};
    const uint16_t actCol[4] = {ui::pal::GREEN, ui::pal::CYAN, ui::pal::MAGENTA, ui::pal::AMBER};
    for (int i = 0; i < 4; ++i) {
      int x = 44 + i * 13;
      bool on = (dotMask & (1 << i)) != 0;
      g.setTextColor(on ? actCol[i] : ui::pal::DIM, ui::pal::BG);
      g.setCursor(x, 3);
      g.print(actLbl[i]);
      g.fillRect(x, 11, 5, 2, on ? actCol[i] : ui::pal::SURFACE);
    }

    // Subtle Cells Loop status badge (only visible when a realized .cells piece is loaded)
    if (ctrl.cellsLoaded()) {
      uint16_t cCol = ctrl.cellsMuted() ? ui::pal::RED : ui::pal::VIOLET;
      g.fillRoundRect(96, 2, 9, 10, 2, cCol);
      g.setTextColor(ui::pal::BG, cCol);
      g.setCursor(98, 3);
      g.print("C");
    }

    // DAW & Wi-Fi status LEDs
    ui::ledDot(g, 112, 6, 3, ctrl.isDawActive(), ui::pal::GREEN, ui::pal::AMBER);
    uint16_t wCol = ui::pal::DIM;
    bool wOn = false;
    if (net.currentState() == mc::NetShell::State::RunningSta)      { wCol = ui::pal::CYAN;   wOn = true; }
    else if (net.currentState() == mc::NetShell::State::RunningAp)  { wCol = ui::pal::ORANGE; wOn = true; }
    else if (net.currentState() == mc::NetShell::State::ConnectingSta) { wCol = ui::pal::YELLOW; wOn = true; }
    ui::ledDot(g, 121, 6, 3, wOn, wCol, ui::pal::DIM);

    g.drawFastHLine(2, 14, 124, ui::pal::BORDER);
  }

  template <typename Gfx>
  static void drawContextStrip(Gfx& g, const SynthController& ctrl, const Sequencer& seq) {
    const uint8_t tIdx = ctrl.activeTrackIdx();
    const Track& tr = seq.track(tIdx);
    uint16_t wsCol = workspaceColor(ctrl.currentWorkspace());
    uint16_t encCol = encModeColor(ctrl.currentEncMode(), ctrl.activeEncBank());

    // Left: Workspace pill (TRK / SEQ / EUC / DRM)
    ui::pill(g, 3, 16, 24, 11, wsCol, ui::pal::BG, ctrl.workspaceShortName());

    // Center: Active Track or Drum Lane context
    bool showL6 = (ctrl.currentWorkspace() == SynthController::Workspace::TrackMix &&
                   ctrl.currentEncMode() == SynthController::EncMode::Mixer &&
                   ctrl.activeMixerBank() == 1);
    g.setTextSize(1);
    g.setCursor(30, 18);
    if (showL6) {
      g.setTextColor(ui::pal::MAGENTA, ui::pal::BG);
      g.printf("L6M CH%d", ctrl.activeL6StripIdx() + 1);
    } else if (ctrl.currentWorkspace() == SynthController::Workspace::Sequencer && ctrl.isDrumSeqTrack()) {
      g.setTextColor(ui::pal::ORANGE, ui::pal::BG);
      g.printf("%.10s", ctrl.selectedDrumName());
    } else if (ctrl.currentWorkspace() == SynthController::Workspace::DrumPads) {
      g.setTextColor(ui::pal::ORANGE, ui::pal::BG);
      g.print("DRUMS C10");
    } else {
      g.setTextColor(busColor(tr.bus), ui::pal::BG);
      g.printf("T%d:%.6s", tIdx + 1, tr.label);
    }

    // Right: Always-visible Encoder Bank pill (PLG1 / TRK1 / L6M2 / SEQ1 ...)
    ui::pill(g, 95, 16, 30, 11, encCol, ui::pal::BG, ctrl.encModeShortName());
  }

  template <typename Gfx>
  static void drawWifiView(Gfx& g, const SynthController& ctrl, const mc::NetShell& net) {
    uint16_t mCol = (net.currentState() == mc::NetShell::State::RunningSta) ? ui::pal::GREEN
                  : (net.currentState() == mc::NetShell::State::RunningAp)  ? ui::pal::ORANGE
                                                                            : ui::pal::YELLOW;
    ui::card(g, 3, 30, 122, 71, ui::pal::SURFACE, mCol);
    ui::pill(g, 7, 34, 38, 11, mCol, ui::pal::BG, net.modeLabel());
    g.setTextSize(1);
    g.setTextColor(ui::pal::TEXT, ui::pal::SURFACE);
    g.setCursor(49, 36);
    g.printf("%.12s", net.currentSsid());

    g.setTextColor(ui::pal::CYAN, ui::pal::SURFACE);
    g.setCursor(7, 50);
    g.printf("IP: %s", net.currentIp());

    g.setTextColor(ui::pal::MUTED, ui::pal::SURFACE);
    g.setCursor(7, 62);
    g.printf("%s.local", net.mdnsHost());

    if (net.isOtaActive()) {
      char pctBuf[8];
      snprintf(pctBuf, sizeof(pctBuf), "%u%%", net.otaProgress());
      g.setTextColor(ui::pal::YELLOW, ui::pal::SURFACE);
      g.setCursor(7, 76);
      g.printf("OTA FLASH %s", pctBuf);
      g.fillRoundRect(7, 88, 114, 8, 2, ui::pal::TRACK);
      int w = (static_cast<int>(net.otaProgress()) * 112) / 100;
      if (w > 0) g.fillRoundRect(8, 89, w, 6, 1, ui::pal::GREEN);
    } else {
      if (ctrl.cellsLoaded()) {
        g.setTextColor(ctrl.cellsMuted() ? ui::pal::RED : ui::pal::VIOLET, ui::pal::SURFACE);
        g.setCursor(7, 76);
        g.printf("CELLS: %.12s", ctrl.cellsPieceName());
      } else {
        g.setTextColor(ui::pal::MUTED, ui::pal::SURFACE);
        g.setCursor(7, 76);
        g.print("WEB :80   LOG :5555");
      }
      g.setTextColor(ui::pal::DIM, ui::pal::SURFACE);
      g.setCursor(7, 89);
      g.print("Hold >+Pad8: WiFi Off");
    }
  }

  template <typename Gfx>
  static void drawTrackMixView(Gfx& g, const SynthController& ctrl, const MidiRouter& router,
                               const Sequencer& seq) {
    const uint8_t tIdx = ctrl.activeTrackIdx();
    const Track& tr = seq.track(tIdx);
    bool showL6 = (ctrl.currentEncMode() == SynthController::EncMode::Mixer && ctrl.activeMixerBank() == 1);
    uint8_t l6Idx = ctrl.activeL6StripIdx();

    // 8 Peak-Capped Vertical Faders with Channel Tags (y = 29..67)
    for (uint8_t i = 0; i < 8; ++i) {
      int bx = 4 + i * 15;
      uint8_t lvl = showL6 ? router.l6().strip(i).level : seq.track(i).volume;
      bool muted  = showL6 ? router.l6().effectiveMuted(i) : seq.isTrackEffectivelyMuted(i);
      bool solo   = showL6 ? router.l6().strip(i).solo     : seq.track(i).solo;
      bool sel    = showL6 ? (i == l6Idx) : (i == tIdx);
      uint16_t col = showL6 ? ui::pal::MAGENTA : busColor(seq.track(i).bus);
      ui::vFader(g, bx, 29, 13, 39, lvl, col, sel, muted, solo, static_cast<char>('1' + i));
    }

    // Active Strip Patch + Quick Status Tags (y = 69)
    g.setTextSize(1);
    g.setCursor(3, 69);
    if (showL6) {
      const auto& s = router.l6().strip(l6Idx);
      g.setTextColor(ui::pal::TEXT, ui::pal::BG);
      g.printf("L6M CH%d Bus B", l6Idx + 1);
      if (s.solo) ui::pill(g, 96, 68, 28, 9, ui::pal::YELLOW, ui::pal::BG, "SOLO");
      else if (router.l6().effectiveMuted(l6Idx)) ui::pill(g, 96, 68, 28, 9, ui::pal::RED, ui::pal::WHITE, "MUTE");

      ui::hMeter(g, 3,  79, 59, "LVL", router.l6().effectiveMuted(l6Idx) ? 0 : s.level, 0, 127, ui::pal::MAGENTA);
      ui::hMeter(g, 66, 79, 59, "PAN", s.pan, 0, 127, ui::pal::CYAN, true);
      ui::hMeter(g, 3,  91, 59, "AX1", s.aux1, 0, 127, ui::pal::ORANGE);
      ui::hMeter(g, 66, 91, 59, "AX2", s.aux2, 0, 127, ui::pal::GREEN);
    } else {
      g.setTextColor(ui::pal::TEXT, ui::pal::BG);
      g.printf("%03d %.11s", tr.program, ctrl.trackPatchName(tIdx));
      char trStr[8];
      seq.transposer().formatShort(trStr, sizeof(trStr));
      uint16_t trBg = seq.transposer().armed ? ui::pal::MAGENTA : ui::pal::SURFACE;
      ui::pill(g, 96, 68, 29, 9, trBg, ui::pal::TEXT, trStr);

      bool trMut = seq.isTrackEffectivelyMuted(tIdx);
      ui::hMeter(g, 3,  79, 59, "VOL", trMut ? 0 : tr.volume, 0, 127, trMut ? ui::pal::RED : ui::pal::GREEN);
      ui::hMeter(g, 66, 79, 59, "CUT", tr.cutoff, 0, 127, ui::pal::CYAN);
      ui::hMeter(g, 3,  91, 59, "RES", tr.resonance, 0, 127, ui::pal::ORANGE);
      ui::hMeter(g, 66, 91, 59, "REV", tr.reverb, 0, 127, ui::pal::VIOLET);
    }
  }

  template <typename Gfx>
  static void drawSequencerView(Gfx& g, const SynthController& ctrl, const Sequencer& seq) {
    const uint8_t tIdx = ctrl.activeTrackIdx();
    const Track& tr = seq.track(tIdx);
    bool drumLane = (ctrl.currentWorkspace() == SynthController::Workspace::Sequencer && ctrl.isDrumSeqTrack());
    bool isEuc = (ctrl.currentWorkspace() == SynthController::Workspace::Euclidean);
    uint8_t selDrum = ctrl.selectedDrumNote();
    int8_t copySrc = ctrl.copySourceStep();
    uint8_t bank = ctrl.activeStepBank();

    // Sub-header: Bank pills + Length/Div or Euclid ratio (y = 29..38)
    ui::pill(g, 3,  29, 28, 9, bank == 0 ? ui::pal::CYAN : ui::pal::SURFACE,
             bank == 0 ? ui::pal::BG : ui::pal::MUTED, "1-16");
    ui::pill(g, 33, 29, 32, 9, bank == 1 ? ui::pal::CYAN : ui::pal::SURFACE,
             bank == 1 ? ui::pal::BG : ui::pal::MUTED, "17-32");
    g.setTextSize(1);
    g.setTextColor(ui::pal::MUTED, ui::pal::BG);
    g.setCursor(69, 30);
    if (isEuc) {
      g.printf("%d/%d R%d", tr.euclid.pulses, tr.euclid.steps, tr.euclid.rotation);
    } else {
      g.printf("L%02d %s", tr.length, Sequencer::DIV_NAMES[tr.clockDivIdx % 6]);
    }

    // 2x8 Velocity-Height Step Matrix (y = 41..80)
    uint16_t tCol = drumLane ? ui::pal::ORANGE : (isEuc ? ui::pal::VIOLET : busColor(tr.bus));
    for (uint8_t i = 0; i < 16; ++i) {
      uint8_t sIdx = static_cast<uint8_t>(bank * 16 + i);
      int col = i % 8;
      int row = i / 8;
      int cx = 4 + col * 15;
      int cy = 41 + row * 20;

      bool inLen  = (sIdx < tr.length);
      bool active = inLen && tr.steps[sIdx].active;
      bool hasSelD = drumLane && inLen && seq.stepHasNote(tIdx, sIdx, selDrum);
      bool inTie  = !drumLane && inLen && !active && seq.isStepInTieTail(tIdx, sIdx);

      ui::StepCellStyle st;
      st.inLen      = inLen;
      st.active     = drumLane ? hasSelD : active;
      st.inTieTail  = inTie;
      st.tieRight   = !drumLane && inLen && col < 7 &&
                      ((active && tr.steps[sIdx].tieSteps > 1) || inTie) &&
                      seq.isStepInTieTail(tIdx, static_cast<uint8_t>(sIdx + 1));
      st.hasLocks   = active && tr.steps[sIdx].hasLocks() && (!drumLane || hasSelD);
      st.ghostDot   = drumLane && active && !hasSelD;
      st.playhead   = seq.isPlaying() && (tr.curStep == sIdx);
      st.copySource = (copySrc == static_cast<int8_t>(sIdx));
      st.vel        = tr.steps[sIdx].vel;
      st.activeCol  = tCol;
      ui::stepCell(g, cx, cy, 13, 18, st);
    }

    // Context Banner Card (y = 83..100)
    if (drumLane) {
      ui::card(g, 3, 83, 122, 18, ui::pal::SURFACE, ui::pal::ORANGE);
      g.setTextSize(1);
      g.setTextColor(ui::pal::ORANGE, ui::pal::SURFACE);
      g.setCursor(7, 88);
      g.print("Shift+Pad: Pick Drum");
    } else {
      char banner[24];
      seq.transposer().formatBanner(banner, sizeof(banner));
      uint16_t bCol = seq.transposer().armed ? ui::pal::MAGENTA : ui::pal::BORDER;
      uint16_t bBg  = seq.transposer().armed ? 0x3008 : ui::pal::SURFACE;
      ui::card(g, 3, 83, 122, 18, bBg, bCol);
      g.setTextSize(1);
      g.setTextColor(ui::pal::TEXT, bBg);
      g.setCursor(7, 88);
      g.print(banner);
      const char* scName = mc::music::SCALE_NAMES[static_cast<uint8_t>(seq.transposer().scale)];
      int sLen = static_cast<int>(strlen(scName));
      g.setTextColor(ui::pal::CYAN, bBg);
      g.setCursor(121 - sLen * 6, 88);
      g.print(scName);
    }
  }

  template <typename Gfx>
  static void drawDrumPadsView(Gfx& g, const SynthController& ctrl, const Sequencer& seq) {
    const Track& drm = seq.track(3);
    g.setTextSize(1);
    g.setTextColor(ui::pal::TEXT, ui::pal::BG);
    g.setCursor(4, 30);
    g.printf("%03d %.13s", drm.program, gm::drumKitName(drm.program));
    ui::pill(g, 99, 29, 26, 9, ui::pal::ORANGE, ui::pal::BG, "CH10");

    // Mini 2x8 Drum Pad Grid mirroring Launchkey's 16 pads (y = 41..66)
    for (uint8_t i = 0; i < 16; ++i) {
      int col = i % 8;
      int row = i / 8;
      int cx = 4 + col * 15;
      int cy = 41 + row * 13;
      bool sel  = (i == ctrl.selectedDrumPadIdx());
      bool used = seq.trackHasNote(3, gm::DRUM_PAD_NOTES[i]);
      uint16_t fill = sel ? ui::pal::WHITE : (used ? ui::pal::ORANGE : (i >= 8 ? 0x5140 : ui::pal::TRACK));
      g.fillRoundRect(cx, cy, 13, 11, 2, fill);
      g.drawRoundRect(cx, cy, 13, 11, 2, sel ? ui::pal::YELLOW : ui::pal::BORDER);
    }

    // Selected Voice Hero Card + Labeled Velocity Meter (y = 69..101)
    ui::card(g, 3, 69, 122, 32, ui::pal::SURFACE, ui::pal::ORANGE);
    g.setTextSize(1);
    g.setTextColor(ui::pal::ORANGE, ui::pal::SURFACE);
    g.setCursor(7, 73);
    g.printf("VOICE: %.12s", ctrl.selectedDrumName());

    // Labeled velocity bar inside card
    char vStr[8];
    snprintf(vStr, sizeof(vStr), "%u", ctrl.lastDrumVel());
    g.setTextColor(ui::pal::MUTED, ui::pal::SURFACE);
    g.setCursor(7, 84);
    g.print("VEL");
    g.setTextColor(ui::pal::TEXT, ui::pal::SURFACE);
    g.setCursor(121 - static_cast<int>(strlen(vStr)) * 6, 84);
    g.print(vStr);
    g.fillRoundRect(7, 93, 114, 4, 1, ui::pal::TRACK);
    int vw = (static_cast<int>(ctrl.lastDrumVel()) * 112) / 127;
    if (vw > 0) g.fillRect(8, 94, vw, 2, ui::pal::ORANGE);
  }

  template <typename Gfx>
  static void drawTo(Gfx& g, const SynthController& ctrl, const MidiRouter& router,
                     const Sequencer& seq, const mc::NetShell& net, uint8_t dotMask, uint32_t nowMs) {
    g.fillScreen(ui::pal::BG);
    drawTopBar(g, ctrl, seq, net, dotMask);
    drawContextStrip(g, ctrl, seq);

    if (net.isActive()) {
      drawWifiView(g, ctrl, net);
    } else if (ctrl.isEncMapOverlayActive(nowMs)) {
      const char* lbls[8];
      char valBufs[8][6];
      const char* vals[8];
      ctrl.fillActiveEncLabels(lbls);
      ctrl.fillActiveEncValues(valBufs);
      for (int i = 0; i < 8; ++i) vals[i] = valBufs[i];
      uint16_t acc = encModeColor(ctrl.currentEncMode(), ctrl.activeEncBank());
      ui::encMap2x4(g, 3, 30, 122, 71, ctrl.encBankTitle(), lbls, vals, acc);
    } else if (ctrl.currentWorkspace() == SynthController::Workspace::TrackMix) {
      drawTrackMixView(g, ctrl, router, seq);
    } else if (ctrl.currentWorkspace() == SynthController::Workspace::Sequencer ||
               ctrl.currentWorkspace() == SynthController::Workspace::Euclidean) {
      drawSequencerView(g, ctrl, seq);
    } else {
      drawDrumPadsView(g, ctrl, seq);
    }

    // Bottom Sleek Parameter HUD (y = 104..126)
    uint16_t acc = encModeColor(ctrl.currentEncMode(), ctrl.activeEncBank());
    ui::paramFooter(g, 3, 104, 122, 22,
                    ctrl.lastParamLabel(), ctrl.lastParamValue(),
                    ctrl.lastParamBarVal(), ctrl.lastParamBarMin(), ctrl.lastParamBarMax(),
                    ctrl.lastParamHasBar(), ctrl.lastParamBarBipolar(), acc);
  }
};
