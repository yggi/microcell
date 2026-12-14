#pragma once
#include <microcell/surface/page.h>
#include "../surface_core.h"

namespace mc {
namespace brain {

class CellsPage : public mc::surface::Page {
public:
  using Mode = ux::Mode;
  using Bank = ux::Bank;
  using Pads = ux::Pads;

  explicit CellsPage(Core& core) : ctx(core) {}

  // The page (microcell/surface/page.h)
  void press(uint8_t pad, uint8_t) override { onCellsPad(pad, true); }
  void release(uint8_t pad) override { onCellsPad(pad, false); }
  void turn(uint8_t enc, int val, bool isRel) override { applyCellsEncoder(enc, val, isRel); }
  void render(ux::Rgb* px, uint8_t, uint32_t) override { renderCells(px); }
  void values(char out[8][6]) const override {
    auto s = ctx.cellsStatus();
    if (s.loaded) snprintf(out[0], 6, "%lu/%lu", static_cast<unsigned long>(s.currentBar + 1),
                           static_cast<unsigned long>(s.totalBars));
    if (ctx.cellsLoopBars) snprintf(out[1], 6, "%u", ctx.cellsLoopBars);
    else snprintf(out[1], 6, "OFF");
  }

  // --- CellsCue: top 1 = mute (tap/hold), 2 = transpose follow · bottom = bars ---
  // Bar pads: press jumps to the bar and loops it while held; release plays on from there.
  void onCellsPad(uint8_t idx, bool down) {
    if (!ctx.cellsLoaded()) {
      if (down) ctx.showPopup("Cells", "No piece loaded");
      return;
    }
    if (idx == ux::pad::CELLS_MUTE) {
      uint8_t tag = 0;
      if (down) ctx.latch.press(idx, millis(), Core::TAG_CELLS_MUTE);
      if (down || ctx.latch.release(idx, millis(), tag)) {
        bool m = ctx.cellsPlayer->toggleMuted();
        ctx.showPopup("Cells Loop", m ? "MUTED" : ctx.cellsPlayer->pieceName());
      }
    } else if (idx == ux::pad::CELLS_FOLLOW && down) {
      bool tf = ctx.cellsPlayer->toggleTransposeFollow();
      ctx.showPopup("Cells Transp", tf ? "Follow ON" : "Follow OFF");
    } else if (idx >= 8) {
      uint32_t bar = static_cast<uint32_t>(ctx.barPage) * 8U + (idx - 8);
      if (bar >= ctx.cellsStatus().totalBars) return;
      if (down) {
        ctx.cellsPlayer->cueToBar(bar);
        ctx.cellsPlayer->setLoopWindow(bar, 1);
        char b[16];
        snprintf(b, sizeof(b), "Bar %lu", static_cast<unsigned long>(bar + 1));
        ctx.showPopup("Cells Cue", b);
      } else {
        ctx.cellsPlayer->setLoopWindow(0, 0);
        ctx.cellsLoopBars = 0;
      }
    }
    ctx.padsDirty = ctx.statDirty = ctx.lcdDirty = true;
  }

  void applyCellsEncoder(uint8_t enc, int val, bool isRel) {
    if (!ctx.cellsLoaded()) {
      ctx.showPopup("Cells", "No piece loaded");
      return;
    }
    auto s = ctx.cellsStatus();
    char vBuf[24];
    if (enc == 0) { // Bar: scrub the playhead bar by bar (phase-aligned)
      int bars = max<int>(1, static_cast<int>(s.totalBars));
      int dst = isRel ? (static_cast<int>(s.currentBar) + (val > 0 ? 1 : -1) + bars) % bars : (val * bars) / 128;
      ctx.cellsPlayer->cueToBar(static_cast<uint32_t>(dst));
      if (ctx.cellsLoopBars) ctx.cellsPlayer->setLoopWindow(static_cast<uint32_t>(dst), ctx.cellsLoopBars);
      ctx.barPage = static_cast<uint8_t>(dst / 8);
      snprintf(vBuf, sizeof(vBuf), "%d / %d", dst + 1, bars);
      ctx.showParamBar("Cells Bar", vBuf, dst, 0, bars - 1);
    } else if (enc == 1) { // Loop window from the current bar: Off, 1, 2, 4, 8 bars
      static const uint8_t LENS[5] = {0, 1, 2, 4, 8};
      int i = 0;
      while (i < 4 && LENS[i] != ctx.cellsLoopBars) ++i;
      i = ctx.turnIdx(i, val, isRel, 0, 4);
      ctx.cellsLoopBars = LENS[i];
      ctx.cellsPlayer->setLoopWindow(s.currentBar, ctx.cellsLoopBars);
      if (ctx.cellsLoopBars) snprintf(vBuf, sizeof(vBuf), "%u bars", ctx.cellsLoopBars);
      else snprintf(vBuf, sizeof(vBuf), "OFF");
      ctx.showPopup("Cells Loop", vBuf);
    }
    ctx.padsDirty = ctx.statDirty = ctx.lcdDirty = true;
  }

  void renderCells(ux::Rgb* px) {
    if (!ctx.cellsLoaded()) return;
    auto s = ctx.cellsStatus();
    px[ux::pad::CELLS_MUTE]   = s.muted ? ux::scaled(ux::RED, 100) : ux::Rgb{0x45, 0x00, 0x75};
    px[ux::pad::CELLS_FOLLOW] = s.transposeFollow ? ux::Rgb{0x65, 0x00, 0x55} : ux::Rgb{0x18, 0x18, 0x20};
    bool win = ctx.cellsPlayer->isLoopWindowActive();
    uint32_t winBar = ctx.cellsPlayer->loopWindowStartBar();
    for (uint8_t i = 0; i < 8; ++i) {
      uint32_t bar = static_cast<uint32_t>(ctx.barPage) * 8U + i;
      if (bar >= s.totalBars) continue;
      if (bar == s.currentBar) px[8 + i] = ux::WHITE;
      else if (win && bar >= winBar && bar < winBar + max<uint32_t>(1, ctx.cellsLoopBars)) px[8 + i] = ux::YELLOW;
      else px[8 + i] = {0x18, 0x00, 0x30};
    }
  }

private:
  Core& ctx;
};

}  // namespace brain
}  // namespace mc
