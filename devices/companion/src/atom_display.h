#pragma once
#include <Arduino.h>
#include <M5Unified.h>
#include <microcell/net_shell.h>
#include <microcell/brain/routes.h>
#include <microcell/brain/surface.h>
#include <microcell/brain/tracks.h>
#include <microcell/ui/widgets.h>

using namespace mc::brain;  // companion is the brain on an AtomS3R: its names are companion's

// Flicker-free PSRAM-buffered 128x128 IPS display renderer built on reusable mc::ui:: widgets.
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

  void render(Surface& ctrl, const Outputs& outputs, const Sequencer& seq,
              mc::NetShell& net, uint32_t nowMs, bool force = false) {
    uint8_t dotMask = computeDotMask(ctrl, outputs, nowMs);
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
      drawTo(canvas, ctrl, outputs, seq, net, dotMask, nowMs);
      canvas.pushSprite(0, 0);
    } else {
      M5.Display.startWrite();
      drawTo(M5.Display, ctrl, outputs, seq, net, dotMask, nowMs);
      M5.Display.endWrite();
    }
  }

  void flushPending(Surface& ctrl, const Outputs& outputs, const Sequencer& seq,
                    mc::NetShell& net, uint32_t nowMs) {
    if (pendingRedraw && (nowMs - lastDrawMs >= 50)) {
      render(ctrl, outputs, seq, net, nowMs, true);
    }
  }

private:
  M5Canvas canvas{&M5.Display};
  bool hasCanvas = false;
  bool pendingRedraw = false;
  uint8_t prevDotMask = 0xFF;
  bool prevBeatOn = false;
  uint32_t lastDrawMs = 0;

  static uint8_t computeDotMask(const Surface& ctrl, const Outputs& outputs, uint32_t nowMs) {
    uint8_t m = 0;
    if (ctrl.surfaceActive(nowMs))  m |= 0x01;
    if (outputs.voices.portActive(ports::A, nowMs)) m |= 0x02;
    if (outputs.voices.portActive(ports::B, nowMs)) m |= 0x04;
    if (outputs.voices.portActive(ports::C, nowMs)) m |= 0x08;
    return m;
  }

  static uint16_t busColor(uint8_t r) {
    switch (r) {
      case routes::Sam:   return mc::ui::pal::CYAN;
      case routes::Mixer: return mc::ui::pal::MAGENTA;
      case routes::Ext:   return mc::ui::pal::AMBER;
      case routes::SamAndExt: return mc::ui::pal::GREEN;
    }
    return mc::ui::pal::CYAN;
  }

  static uint16_t modeColor(ux::Mode m) {
    switch (m) {
      case ux::Mode::Tracks:   return mc::ui::pal::CYAN;
      case ux::Mode::Mixer:    return mc::ui::pal::GREEN;
      case ux::Mode::Fx:       return mc::ui::pal::ORANGE;
      case ux::Mode::Sequence: return mc::ui::pal::AMBER;
      case ux::Mode::Global:   return mc::ui::pal::VIOLET;
    }
    return mc::ui::pal::CYAN;
  }

  // Even banks use the mode color, odd banks a companion accent so bank flips are visible.
  static uint16_t bankColor(const Surface& ctrl) {
    static const uint16_t ALT[ux::MODE_COUNT] = {mc::ui::pal::VIOLET, mc::ui::pal::MAGENTA, mc::ui::pal::TEAL, mc::ui::pal::VIOLET, mc::ui::pal::VIOLET};
    uint8_t b = ctrl.activeBankIndex();
    if (b == 2) return mc::ui::pal::MAGENTA;
    return (b & 1) ? ALT[static_cast<uint8_t>(ctrl.currentMode())] : modeColor(ctrl.currentMode());
  }

  template <typename Gfx>
  static void drawTopBar(Gfx& g, const Surface& ctrl, const Sequencer& seq,
                         const mc::NetShell& net, uint8_t dotMask) {
    // Transport glyph
    if (seq.isRecording()) {
      g.fillCircle(6, 6, 3, mc::ui::pal::RED);
    } else if (seq.isPlaying()) {
      g.fillTriangle(4, 3, 4, 10, 9, 6, mc::ui::pal::GREEN);
    } else {
      g.fillRect(4, 4, 5, 5, mc::ui::pal::MUTED);
    }

    // BPM + quarter-note beat pulse pip
    g.setTextSize(1);
    g.setTextColor(mc::ui::pal::TEXT, mc::ui::pal::BG);
    g.setCursor(12, 3);
    g.printf("%3u", seq.bpm());

    bool beatFlash = seq.isPlaying() && ((seq.tickCount() % 24U) < 6U);
    mc::ui::ledDot(g, 35, 6, 2, beatFlash, mc::ui::pal::CYAN, mc::ui::pal::DIM);

    // 4 live MIDI bus activity indicators (U A B C)
    const char* actLbl[4] = {"U", "A", "B", "C"};
    const uint16_t actCol[4] = {mc::ui::pal::GREEN, mc::ui::pal::CYAN, mc::ui::pal::MAGENTA, mc::ui::pal::AMBER};
    for (int i = 0; i < 4; ++i) {
      int x = 44 + i * 13;
      bool on = (dotMask & (1 << i)) != 0;
      g.setTextColor(on ? actCol[i] : mc::ui::pal::DIM, mc::ui::pal::BG);
      g.setCursor(x, 3);
      g.print(actLbl[i]);
      g.fillRect(x, 11, 5, 2, on ? actCol[i] : mc::ui::pal::SURFACE);
    }

    // Subtle Cells Loop status badge (only visible when a realized .cells piece is loaded)
    if (ctrl.cellsLoaded()) {
      uint16_t cCol = ctrl.cellsMuted() ? mc::ui::pal::RED : mc::ui::pal::VIOLET;
      g.fillRoundRect(96, 2, 9, 10, 2, cCol);
      g.setTextColor(mc::ui::pal::BG, cCol);
      g.setCursor(98, 3);
      g.print("C");
    }

    // DAW & Wi-Fi status LEDs
    mc::ui::ledDot(g, 112, 6, 3, ctrl.isDawActive(), mc::ui::pal::GREEN, mc::ui::pal::AMBER);
    uint16_t wCol = mc::ui::pal::DIM;
    bool wOn = false;
    if (net.currentState() == mc::NetShell::State::RunningSta)      { wCol = mc::ui::pal::CYAN;   wOn = true; }
    else if (net.currentState() == mc::NetShell::State::RunningAp)  { wCol = mc::ui::pal::ORANGE; wOn = true; }
    else if (net.currentState() == mc::NetShell::State::ConnectingSta) { wCol = mc::ui::pal::YELLOW; wOn = true; }
    mc::ui::ledDot(g, 121, 6, 3, wOn, wCol, mc::ui::pal::DIM);

    g.drawFastHLine(2, 14, 124, mc::ui::pal::BORDER);
  }

  template <typename Gfx>
  static void drawContextStrip(Gfx& g, const Surface& ctrl, const Sequencer& seq) {
    const uint8_t tIdx = ctrl.activeTrackIdx();
    const Track& tr = seq.track(tIdx);
    uint16_t wsCol = modeColor(ctrl.currentMode());
    uint16_t encCol = bankColor(ctrl);

    // Left: Mode pill (TRK / MIX / FX / SEQ / GLB)
    mc::ui::pill(g, 3, 16, 24, 11, wsCol, mc::ui::pal::BG, ctrl.modeShortName());

    // Center: Active Track or Drum Lane context
    bool showL6 = ctrl.showsL6();
    g.setTextSize(1);
    g.setCursor(30, 18);
    if (showL6) {
      g.setTextColor(mc::ui::pal::MAGENTA, mc::ui::pal::BG);
      g.printf("L6M CH%d", ctrl.activeL6StripIdx() + 1);
    } else if (ctrl.def().pads == ux::Pads::Euclid) {
      char name[20];
      ctrl.euclidLaneName(ctrl.euclidLaneIdx(), name, sizeof(name));
      g.setTextColor(ctrl.isDrumSeqTrack() ? mc::ui::pal::ORANGE : mc::ui::pal::VIOLET, mc::ui::pal::BG);
      g.printf("%.10s", name);
    } else if (ctrl.isDrumSeqTrack() && ctrl.def().pads == ux::Pads::Steps) {
      g.setTextColor(mc::ui::pal::ORANGE, mc::ui::pal::BG);
      g.printf("%.10s", ctrl.selectedDrumName());
    } else {
      g.setTextColor(busColor(tr.bus), mc::ui::pal::BG);
      g.printf("T%d:%.6s", tIdx + 1, tr.label);
    }

    // Right: Always-visible Encoder Bank pill (PLG1 / TRK1 / L6M2 / SEQ1 ...)
    mc::ui::pill(g, 95, 16, 30, 11, encCol, mc::ui::pal::BG, ctrl.bankTag());
  }

  template <typename Gfx>
  static void drawWifiView(Gfx& g, const Surface& ctrl, const mc::NetShell& net) {
    uint16_t mCol = (net.currentState() == mc::NetShell::State::RunningSta) ? mc::ui::pal::GREEN
                  : (net.currentState() == mc::NetShell::State::RunningAp)  ? mc::ui::pal::ORANGE
                                                                            : mc::ui::pal::YELLOW;
    mc::ui::card(g, 3, 30, 122, 71, mc::ui::pal::SURFACE, mCol);
    mc::ui::pill(g, 7, 34, 38, 11, mCol, mc::ui::pal::BG, net.modeLabel());
    g.setTextSize(1);
    g.setTextColor(mc::ui::pal::TEXT, mc::ui::pal::SURFACE);
    g.setCursor(49, 36);
    g.printf("%.12s", net.currentSsid());

    g.setTextColor(mc::ui::pal::CYAN, mc::ui::pal::SURFACE);
    g.setCursor(7, 50);
    g.printf("IP: %s", net.currentIp());

    g.setTextColor(mc::ui::pal::MUTED, mc::ui::pal::SURFACE);
    g.setCursor(7, 62);
    g.printf("%s.local", net.mdnsHost());

    if (net.isOtaActive()) {
      char pctBuf[8];
      snprintf(pctBuf, sizeof(pctBuf), "%u%%", net.otaProgress());
      g.setTextColor(mc::ui::pal::YELLOW, mc::ui::pal::SURFACE);
      g.setCursor(7, 76);
      g.printf("OTA FLASH %s", pctBuf);
      g.fillRoundRect(7, 88, 114, 8, 2, mc::ui::pal::TRACK);
      int w = (static_cast<int>(net.otaProgress()) * 112) / 100;
      if (w > 0) g.fillRoundRect(8, 89, w, 6, 1, mc::ui::pal::GREEN);
    } else {
      if (ctrl.cellsLoaded()) {
        g.setTextColor(ctrl.cellsMuted() ? mc::ui::pal::RED : mc::ui::pal::VIOLET, mc::ui::pal::SURFACE);
        g.setCursor(7, 76);
        g.printf("CELLS: %.12s", ctrl.cellsPieceName());
      } else {
        g.setTextColor(mc::ui::pal::MUTED, mc::ui::pal::SURFACE);
        g.setCursor(7, 76);
        g.print("WEB :80   LOG :5555");
      }
      g.setTextColor(mc::ui::pal::DIM, mc::ui::pal::SURFACE);
      g.setCursor(7, 89);
      g.print("Global Pad1: WiFi Off");
    }
  }

  template <typename Gfx>
  static void drawTrackMixView(Gfx& g, const Surface& ctrl, const Outputs& outputs,
                               const Sequencer& seq) {
    const uint8_t tIdx = ctrl.activeTrackIdx();
    const Track& tr = seq.track(tIdx);
    bool showL6 = ctrl.showsL6();
    uint8_t l6Idx = ctrl.activeL6StripIdx();

    // 8 Peak-Capped Vertical Faders with Channel Tags (y = 29..67)
    for (uint8_t i = 0; i < 8; ++i) {
      int bx = 4 + i * 15;
      uint8_t lvl = showL6 ? outputs.l6.strip(i).level : seq.track(i).volume;
      bool muted  = showL6 ? outputs.l6.effectiveMuted(i) : seq.isTrackEffectivelyMuted(i);
      bool solo   = showL6 ? outputs.l6.strip(i).solo     : seq.track(i).solo;
      bool sel    = showL6 ? (i == l6Idx) : (i == tIdx);
      uint16_t col = showL6 ? mc::ui::pal::MAGENTA : busColor(seq.track(i).bus);
      mc::ui::vFader(g, bx, 29, 13, 39, lvl, col, sel, muted, solo, static_cast<char>('1' + i));
    }

    // Active Strip Patch + Quick Status Tags (y = 69)
    g.setTextSize(1);
    g.setCursor(3, 69);
    if (showL6) {
      const auto& s = outputs.l6.strip(l6Idx);
      g.setTextColor(mc::ui::pal::TEXT, mc::ui::pal::BG);
      g.printf("L6M CH%d Bus B", l6Idx + 1);
      if (s.solo) mc::ui::pill(g, 96, 68, 28, 9, mc::ui::pal::YELLOW, mc::ui::pal::BG, "SOLO");
      else if (outputs.l6.effectiveMuted(l6Idx)) mc::ui::pill(g, 96, 68, 28, 9, mc::ui::pal::RED, mc::ui::pal::WHITE, "MUTE");

      mc::ui::hMeter(g, 3,  79, 59, "LVL", outputs.l6.effectiveMuted(l6Idx) ? 0 : s.level, 0, 127, mc::ui::pal::MAGENTA);
      mc::ui::hMeter(g, 66, 79, 59, "PAN", s.pan, 0, 127, mc::ui::pal::CYAN, true);
      mc::ui::hMeter(g, 3,  91, 59, "AX1", s.aux1, 0, 127, mc::ui::pal::ORANGE);
      mc::ui::hMeter(g, 66, 91, 59, "AX2", s.aux2, 0, 127, mc::ui::pal::GREEN);
    } else {
      g.setTextColor(mc::ui::pal::TEXT, mc::ui::pal::BG);
      g.printf("%03d %.11s", tr.program, ctrl.trackPatchName(tIdx));
      char trStr[8];
      seq.transposer().formatShort(trStr, sizeof(trStr));
      uint16_t trBg = seq.transposer().armed ? mc::ui::pal::MAGENTA : mc::ui::pal::SURFACE;
      mc::ui::pill(g, 96, 68, 29, 9, trBg, mc::ui::pal::TEXT, trStr);

      bool trMut = seq.isTrackEffectivelyMuted(tIdx);
      mc::ui::hMeter(g, 3,  79, 59, "VOL", trMut ? 0 : tr.volume, 0, 127, trMut ? mc::ui::pal::RED : mc::ui::pal::GREEN);
      mc::ui::hMeter(g, 66, 79, 59, "CUT", tr.cutoff, 0, 127, mc::ui::pal::CYAN);
      mc::ui::hMeter(g, 3,  91, 59, "RES", tr.resonance, 0, 127, mc::ui::pal::ORANGE);
      mc::ui::hMeter(g, 66, 91, 59, "REV", tr.reverb, 0, 127, mc::ui::pal::VIOLET);
    }
  }

  template <typename Gfx>
  static void drawSequencerView(Gfx& g, const Surface& ctrl, const Sequencer& seq) {
    const uint8_t tIdx = ctrl.activeTrackIdx();
    const Track& tr = seq.track(tIdx);
    bool drumLane = ctrl.showsNoteLane(); // lane view: selected drum voice
    uint8_t selDrum = ctrl.laneNote();
    int8_t copySrc = ctrl.copySourceStep();
    uint8_t bank = ctrl.activeStepBank();

    // Sub-header: Bank pills + Length/Div or Euclid ratio (y = 29..38)
    mc::ui::pill(g, 3,  29, 28, 9, bank == 0 ? mc::ui::pal::CYAN : mc::ui::pal::SURFACE,
             bank == 0 ? mc::ui::pal::BG : mc::ui::pal::MUTED, "1-16");
    mc::ui::pill(g, 33, 29, 32, 9, bank == 1 ? mc::ui::pal::CYAN : mc::ui::pal::SURFACE,
             bank == 1 ? mc::ui::pal::BG : mc::ui::pal::MUTED, "17-32");
    g.setTextSize(1);
    g.setTextColor(mc::ui::pal::MUTED, mc::ui::pal::BG);
    g.setCursor(69, 30);
    g.printf("L%02d %s", tr.length, Sequencer::DIV_NAMES[tr.clockDivIdx % 6]);

    // 2x8 Velocity-Height Step Matrix (y = 41..80)
    uint16_t tCol = ctrl.isDrumSeqTrack() ? mc::ui::pal::ORANGE : busColor(tr.bus);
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

      mc::ui::StepCellStyle st;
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
      mc::ui::stepCell(g, cx, cy, 13, 18, st);
    }

    // Context Banner Card (y = 83..100)
    if (ctrl.isDrumSeqTrack()) {
      mc::ui::card(g, 3, 83, 122, 18, mc::ui::pal::SURFACE, mc::ui::pal::ORANGE);
      g.setTextSize(1);
      g.setTextColor(mc::ui::pal::ORANGE, mc::ui::pal::SURFACE);
      g.setCursor(7, 88);
      g.printf("%.10s  >:Lanes", ctrl.selectedDrumName());
    } else {
      char banner[24];
      seq.transposer().formatBanner(banner, sizeof(banner));
      uint16_t bCol = seq.transposer().armed ? mc::ui::pal::MAGENTA : mc::ui::pal::BORDER;
      uint16_t bBg  = seq.transposer().armed ? 0x3008 : mc::ui::pal::SURFACE;
      mc::ui::card(g, 3, 83, 122, 18, bBg, bCol);
      g.setTextSize(1);
      g.setTextColor(mc::ui::pal::TEXT, bBg);
      g.setCursor(7, 88);
      g.print(banner);
      const char* scName = mc::music::SCALE_NAMES[static_cast<uint8_t>(seq.transposer().scale)];
      int sLen = static_cast<int>(strlen(scName));
      g.setTextColor(mc::ui::pal::CYAN, bBg);
      g.setCursor(121 - sLen * 6, 88);
      g.print(scName);
    }
  }

  // 7-bit pad color -> RGB565, so the TFT matches the pad shades
  static uint16_t rgb565(ux::Rgb c) {
    return static_cast<uint16_t>(((c.r >> 2) << 11) | ((c.g >> 1) << 5) | (c.b >> 2));
  }

  // Euclid: the selected lane's steps, or every lane as one row (ratio, notes/voice, mute)
  template <typename Gfx>
  static void drawEuclidView(Gfx& g, const Surface& ctrl, const Sequencer& seq) {
    const uint8_t tIdx = ctrl.activeTrackIdx();
    const mc::seq::EuclidGlobals& glob = seq.euclidGlobals();
    bool drums = ctrl.isDrumSeqTrack();
    uint16_t tCol = drums ? mc::ui::pal::ORANGE : mc::ui::pal::VIOLET;
    uint8_t sel = ctrl.euclidLaneIdx();
    char name[20];
    g.setTextSize(1);

    if (ctrl.euclidLanesView()) {
      uint8_t count = ctrl.euclidLaneCount();
      uint8_t cols = count > 8 ? 2 : 1;
      int colW = 122 / cols;
      for (uint8_t li = 0; li < count; ++li) {
        const mc::seq::EuclidLane& l = seq.euclidLane(tIdx, li);
        int x = 3 + (li / 8) * colW;
        int y = 30 + (li % 8) * 9;
        bool live = l.used && l.hits() != 0;
        uint16_t laneCol = drums ? rgb565(ux::drumLaneColor(li)) : tCol;
        uint16_t c = l.muted ? mc::ui::pal::RED : (live ? laneCol : mc::ui::pal::MUTED);
        uint16_t bg = (li == sel) ? mc::ui::pal::SURFACE : mc::ui::pal::BG;
        g.fillRect(x, y - 1, colW - 2, 9, bg);
        g.setTextColor(c, bg);
        g.setCursor(x + 1, y);
        if (drums) {
          if (live) g.printf("%.5s %d/%d", mc::gm::DRUM_PAD_NAMES[li], l.curPulses(), l.curLen());
          else g.printf("%.5s -", mc::gm::DRUM_PAD_NAMES[li]);
        } else {
          ctrl.euclidLaneName(li, name, sizeof(name));
          if (live) g.printf("%-9.9s %2d/%-2d %s", name, l.curPulses(), l.curLen(), mc::seq::ARP_NAMES[static_cast<uint8_t>(l.arp)]);
          else g.printf("%-9.9s -", name);
        }
      }
      g.setTextColor(mc::ui::pal::MUTED, mc::ui::pal::BG);
      g.setCursor(3, 104);
      g.printf("GPrb %d%% Acc+%d", glob.prob, glob.accent);
      return;
    }

    mc::seq::EuclidLane l = seq.euclidLane(tIdx, sel);
    l.touch(glob);
    uint8_t page = ctrl.activeStepBank();
    uint8_t pos = seq.euclidLanePos(tIdx, sel);
    mc::ui::pill(g, 3,  29, 28, 9, page == 0 ? mc::ui::pal::CYAN : mc::ui::pal::SURFACE,
             page == 0 ? mc::ui::pal::BG : mc::ui::pal::MUTED, "1-16");
    mc::ui::pill(g, 33, 29, 32, 9, page == 1 ? mc::ui::pal::CYAN : mc::ui::pal::SURFACE,
             page == 1 ? mc::ui::pal::BG : mc::ui::pal::MUTED, "17-32");
    g.setTextColor(l.muted ? mc::ui::pal::RED : mc::ui::pal::MUTED, mc::ui::pal::BG);
    g.setCursor(69, 30);
    g.printf("E%d/%d R%d%s", l.curPulses(), l.curLen(), l.curRotation(), l.mutate ? "~" : "");

    uint32_t hits = l.hits();
    for (uint8_t i = 0; i < 16; ++i) {
      uint8_t s = static_cast<uint8_t>(page * 16 + i);
      mc::ui::StepCellStyle st;
      st.inLen     = s < l.curLen();
      st.active    = st.inLen && ((hits >> s) & 1U);
      st.hasLocks  = st.inLen && ((l.flips >> s) & 1U); // pip = manual flip
      st.playhead  = seq.isPlaying() && pos == s;
      st.vel       = l.isFirstHit(s) ? 127 : l.vel;
      st.activeCol = l.muted ? mc::ui::pal::RED : (drums ? rgb565(ux::drumLaneColor(sel)) : tCol);
      mc::ui::stepCell(g, 4 + (i % 8) * 15, 41 + (i / 8) * 20, 13, 18, st);
    }

    mc::ui::card(g, 3, 83, 122, 18, mc::ui::pal::SURFACE, tCol);
    g.setTextColor(mc::ui::pal::TEXT, mc::ui::pal::SURFACE);
    g.setCursor(7, 88);
    char gb[8];
    mc::seq::formatGate(l, drums, gb, sizeof(gb));
    if (drums) g.printf("V%d G%s P%d%% M%d", l.vel, gb, l.curProb(), l.mutate);
    else g.printf("G%s P%d%% M%d %s", gb, l.curProb(), l.mutate, mc::seq::ARP_NAMES[static_cast<uint8_t>(l.arp)]);
    g.setTextColor(mc::ui::pal::MUTED, mc::ui::pal::BG);
    g.setCursor(3, 104);
    g.printf("Rate %s  Func+Stp", mc::seq::RATE_NAMES[l.rate % mc::seq::RATE_COUNT]);
  }

  // Cells loop player: piece, bar strip mirroring the bottom pads, cue/loop state
  template <typename Gfx>
  static void drawCellsView(Gfx& g, const Surface& ctrl) {
    auto s = ctrl.cellsStatus();
    g.setTextSize(1);
    if (!s.loaded) {
      g.setTextColor(mc::ui::pal::MUTED, mc::ui::pal::BG);
      g.setCursor(4, 40);
      g.print("No Cells piece loaded");
      g.setCursor(4, 54);
      g.print("cells-push -> /api/cells");
      return;
    }
    g.setTextColor(s.muted ? mc::ui::pal::RED : mc::ui::pal::VIOLET, mc::ui::pal::BG);
    g.setCursor(4, 30);
    g.printf("%.20s", s.name);

    uint8_t page = ctrl.cellsBarPage();
    for (uint8_t i = 0; i < 8; ++i) {
      uint32_t bar = static_cast<uint32_t>(page) * 8U + i;
      int cx = 4 + i * 15;
      bool exists = bar < s.totalBars;
      bool cur = exists && bar == s.currentBar;
      g.fillRoundRect(cx, 42, 13, 18, 2, cur ? mc::ui::pal::WHITE : (exists ? 0x3008 : mc::ui::pal::TRACK));
      if (exists) {
        g.setTextColor(cur ? mc::ui::pal::BG : mc::ui::pal::MUTED, cur ? mc::ui::pal::WHITE : 0x3008);
        g.setCursor(cx + 1 + (bar + 1 < 10 ? 3 : 0), 47);
        g.printf("%lu", static_cast<unsigned long>(bar + 1));
      }
    }

    mc::ui::card(g, 3, 66, 122, 35, mc::ui::pal::SURFACE, mc::ui::pal::VIOLET);
    g.setTextColor(mc::ui::pal::TEXT, mc::ui::pal::SURFACE);
    g.setCursor(7, 70);
    g.printf("Bar %lu/%lu  %u BPM", static_cast<unsigned long>(s.currentBar + 1),
             static_cast<unsigned long>(s.totalBars), s.bpm);
    g.setTextColor(mc::ui::pal::MUTED, mc::ui::pal::SURFACE);
    g.setCursor(7, 82);
    g.printf("Transp %s%s", s.transposeFollow ? "follow" : "fixed", s.swapPending ? "  swap.." : "");
    g.setCursor(7, 92);
    g.print("Tap bar=jump Hold=loop");
  }

  template <typename Gfx>
  static void drawTo(Gfx& g, const Surface& ctrl, const Outputs& outputs,
                     const Sequencer& seq, const mc::NetShell& net, uint8_t dotMask, uint32_t nowMs) {
    g.fillScreen(mc::ui::pal::BG);
    drawTopBar(g, ctrl, seq, net, dotMask);
    drawContextStrip(g, ctrl, seq);
    uint16_t acc = bankColor(ctrl);

    if (net.isActive()) {
      drawWifiView(g, ctrl, net);
    } else if (ctrl.isEncMapOverlayActive(nowMs)) {
      const char* lbls[8];
      char valBufs[8][6];
      const char* vals[8];
      ctrl.fillActiveEncLabels(lbls);
      ctrl.fillActiveEncValues(valBufs);
      for (int i = 0; i < 8; ++i) vals[i] = valBufs[i];
      mc::ui::encMap2x4(g, 3, 30, 122, 71, ctrl.bankTitle(), lbls, vals, acc);
    } else {
      switch (ctrl.def().pads) {
        case ux::Pads::Steps:
        case ux::Pads::Euclid:   drawEuclidView(g, ctrl, seq); break;
        case ux::Pads::CellsCue: drawCellsView(g, ctrl); break;
        default:                 drawTrackMixView(g, ctrl, outputs, seq); break;
      }
    }

    // Bottom Sleek Parameter HUD (y = 104..126)
    mc::ui::paramFooter(g, 3, 104, 122, 22,
                    ctrl.lastParamLabel(), ctrl.lastParamValue(),
                    ctrl.lastParamBarVal(), ctrl.lastParamBarMin(), ctrl.lastParamBarMax(),
                    ctrl.lastParamHasBar(), ctrl.lastParamBarBipolar(), acc);
  }
};
