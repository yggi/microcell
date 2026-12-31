#pragma once
#include <microcell/surface/page.h>
#include "../surface_core.h"

namespace mc {
namespace brain {

class TrackConfigPage : public mc::surface::Page {
public:
  using Mode = ux::Mode;
  using Bank = ux::Bank;
  using Pads = ux::Pads;

  explicit TrackConfigPage(Core& core) : ctx(core) {}

  // The page (microcell/surface/page.h)
  void press(uint8_t pad, uint8_t) override { onTrackPickPad(pad, true); }
  void release(uint8_t pad) override { onTrackPickPad(pad, false); }
  // Guarded: the surface turns these only while a track pad is held.
  void turn(uint8_t enc, int val, bool isRel) override {
    applyTrackConfigEncoder(static_cast<uint8_t>(ctx.heldPad), enc, val, isRel);
  }
  void render(ux::Rgb* px, uint8_t, uint32_t nowMs) override { renderTrackPick(px, nowMs); }
  void values(char out[8][6]) const override {
    const Track& ct = ctx.seq.track(ctx.configTarget());
    snprintf(out[0], 6, "%.4s", routeShortName(ct.bus));
    snprintf(out[1], 6, "C%d", ct.midiCh);
    snprintf(out[2], 6, "%d", ct.program);
    snprintf(out[3], 6, "%d", ct.bank);
    snprintf(out[4], 6, "%s", ct.transposeFollow ? "ON" : "OFF");
    snprintf(out[5], 6, "%s", ct.scaleLock ? "ON" : "OFF");
    mc::music::formatNote(ct.defaultNote, out[6], 6);
  }

  // --- TrackPick: hold a track pad to unlock the guarded encoders for that track ---
  void onTrackPickPad(uint8_t idx, bool down) {
    if (idx >= 8) return;
    if (down) {
      ctx.heldPad = static_cast<int8_t>(idx);
      char t[24];
      snprintf(t, sizeof(t), "T%d:%s CONFIG", idx + 1, ctx.seq.track(idx).label);
      const char* cells[8];
      ctx.fillActiveEncLabels(cells);
      ctx.showGridPopup(t, cells);
    } else if (ctx.heldPad == idx) {
      ctx.heldPad = -1;
    }
    ctx.padsDirty = ctx.statDirty = true;
  }

  // Guarded: only reached while track pad `tIdx` is held.
  void applyTrackConfigEncoder(uint8_t tIdx, uint8_t enc, int val, bool isRel) {
    Track& tr = ctx.seq.track(tIdx);
    char title[24], vBuf[24];
    snprintf(title, sizeof(title), "T%d Config", tIdx + 1);
    switch (enc) {
      case 0: { // Target bus A/B/C/A+C, and D where the device has it
        uint8_t nb = static_cast<uint8_t>(ctx.turnIdx(static_cast<int>(tr.bus), val, isRel, 0, ctx.voices.routeTotal() - 1));
        if (nb != tr.bus) {
          ctx.seq.withLock([&]() { ctx.seq.flushTrackNotes(tIdx); tr.bus = nb; });
          ctx.seq.saveTrackConfigs();
        }
        ctx.showPopup(title, routeName(tr.bus));
        ctx.padsDirty = true;
        break;
      }
      case 1: { // MIDI channel 1..16
        uint8_t nc = static_cast<uint8_t>(ctx.turnIdx(tr.midiCh, val, isRel, 1, 16));
        if (nc != tr.midiCh) {
          ctx.seq.withLock([&]() { ctx.seq.flushTrackNotes(tIdx); tr.midiCh = nc; });
          ctx.seq.saveTrackConfigs();
        }
        snprintf(vBuf, sizeof(vBuf), "MIDI Ch %d", tr.midiCh);
        ctx.showPopup(title, vBuf);
        ctx.padsDirty = true;
        break;
      }
      case 2: {
        const uint8_t was = tr.program;
        if (ctx.isSamBus(tr.bus) && tr.midiCh == 10) {
          ctx.setDrumKit(tr, val, isRel);
        } else {
          tr.program = ctx.turn7(tr.program, val, isRel);
          ctx.voices.program(tr.bus, tr.midiCh, tr.bank, tr.program);
          snprintf(vBuf, sizeof(vBuf), "%03d %s", tr.program, ctx.trackPatchName(tIdx));
          ctx.showPopup(title, vBuf);
        }
        ctx.programTurned(tIdx, was);
        ctx.seq.saveTrackConfigs();
        ctx.padsDirty = true;
        break;
      }
      case 3:
        if (ctx.isSamBus(tr.bus) && tr.midiCh == 10) {
          tr.bank = 0;
          ctx.showPopup(title, "Drum Bank Fixed");
        } else {
          tr.bank = static_cast<uint8_t>(ctx.turnIdx(tr.bank, val, isRel, 0, 127));
          ctx.voices.program(tr.bus, tr.midiCh, tr.bank, tr.program);
          snprintf(vBuf, sizeof(vBuf), "Bank %d", tr.bank);
          ctx.showPopup(title, vBuf);
          ctx.seq.saveTrackConfigs();
        }
        break;
      case 4:
        tr.transposeFollow = isRel ? (val > 0) : (val >= 64);
        ctx.seq.saveTrackConfigs();
        ctx.showPopup("Transpose Flw", tr.transposeFollow ? "ON" : "OFF");
        break;
      case 5:
        tr.scaleLock = isRel ? (val > 0) : (val >= 64);
        ctx.seq.saveTrackConfigs();
        ctx.showPopup("Scale Lock", tr.scaleLock ? "ON" : "OFF");
        break;
      case 6: // Default note for new steps
        tr.defaultNote = static_cast<uint8_t>(ctx.turnIdx(tr.defaultNote, val, isRel, 24, 96));
        mc::music::formatNote(tr.defaultNote, vBuf, sizeof(vBuf));
        ctx.showParamBar("Default Note", vBuf, tr.defaultNote, 24, 96);
        break;
      default: break;
    }
    ctx.statDirty = true;
  }

  void renderTrackPick(ux::Rgb* px, uint32_t nowMs) {
    ctx.renderTrackRow(px, nowMs, static_cast<uint8_t>(1U << ctx.activeTrack));
    if (ctx.heldPad >= 0 && ctx.heldPad < 8) px[ctx.heldPad] = ux::WHITE;
  }

private:
  Core& ctx;
};

}  // namespace brain
}  // namespace mc
