#pragma once
#include <microcell/surface/page.h>
#include "../surface_core.h"

namespace mc {
namespace brain {

class FxPage : public mc::surface::Page {
public:
  using Mode = ux::Mode;
  using Bank = ux::Bank;
  using Pads = ux::Pads;

  explicit FxPage(Core& core) : ctx(core) {}

  // The page (microcell/surface/page.h)
  void press(uint8_t pad, uint8_t) override { onFxPad(pad, true); }
  void release(uint8_t pad) override { onFxPad(pad, false); }
  void turn(uint8_t enc, int val, bool isRel) override { applyFxMasterEncoder(enc, val, isRel); }
  void render(ux::Rgb* px, uint8_t, uint32_t nowMs) override { renderFx(px, nowMs); }
  void values(char out[8][6]) const override {
    const auto& gl = ctx.synth.globals();
    snprintf(out[0], 6, "%.4s", mc::gm::REVERB_TYPES[gl.reverbType]);
    snprintf(out[1], 6, "%d", gl.reverbLevel);
    snprintf(out[2], 6, "%d", gl.reverbTime);
    snprintf(out[3], 6, "%.4s", mc::gm::CHORUS_TYPES[gl.chorusType]);
    snprintf(out[4], 6, "%d", gl.chorusLevel);
    snprintf(out[5], 6, "%d", gl.chorusDepth);
    snprintf(out[6], 6, "%d", gl.masterVol);
    snprintf(out[7], 6, "%+d", static_cast<int>(ctx.outputs.circuit.masterFilter()) - 64);
  }

  // --- FxPerform: top = toggle FX target tracks · bottom = performance FX, tap = latch / hold ---
  void onFxPad(uint8_t idx, bool down) {
    if (idx < 8) {
      if (!down) return;
      fxTargets ^= static_cast<uint8_t>(1U << idx);
      bool on = (fxTargets >> idx) & 1U;
      for (uint8_t fx = 0; fx < ux::pad::FX_COUNT; ++fx) {
        if ((fxOn >> fx) & 1U) applyFxToTrack(fx, idx, on);
      }
      refreshFxMasks();
      char t[20];
      snprintf(t, sizeof(t), "FX Target T%d", idx + 1);
      ctx.showPopup(t, on ? "ON" : "OFF");
      ctx.padsDirty = true;
      return;
    }
    uint8_t fx = static_cast<uint8_t>(idx - 8);
    uint8_t tag = 0;
    if (down) {
      ctx.latch.press(idx, millis(), Core::TAG_FX);
      setFx(fx, !((fxOn >> fx) & 1U));
    } else if (ctx.latch.release(idx, millis(), tag)) {
      setFx(fx, !((fxOn >> fx) & 1U)); // hold = momentary
    }
    ctx.padsDirty = true;
  }

  // What a screen shows of it (fifth): the performance FX on, and the tracks they reach, a bit each.
  uint8_t onMask() const { return fxOn; }
  uint8_t targetMask() const { return fxTargets; }

  int holds(uint8_t fx, uint8_t t) const { return ((fxOn >> fx) & 1U) && ((fxTargets >> t) & 1U) ? throwTo(fx) : -1; }
  void rollAgain() {
    appliedRoll = appliedRollMask = 0;
    refreshFxMasks();
  }

  bool isRollFx(uint8_t fx) const { return fx >= ux::pad::FX_ROLL4 && fx <= ux::pad::FX_ROLL1; }

  void setFx(uint8_t fx, bool on) {
    if (((fxOn >> fx) & 1U) == (on ? 1U : 0U)) return;
    if (on && isRollFx(fx)) {
      fxOn &= static_cast<uint8_t>(~((1U << ux::pad::FX_ROLL4) | (1U << ux::pad::FX_ROLL2) | (1U << ux::pad::FX_ROLL1)));
    }
    if (on) fxOn |= static_cast<uint8_t>(1U << fx);
    else fxOn &= static_cast<uint8_t>(~(1U << fx));
    if (!isRollFx(fx) && fx != ux::pad::FX_KILL) {
      for (uint8_t t = 0; t < 8; ++t) {
        if ((fxTargets >> t) & 1U) applyFxToTrack(fx, t, on);
      }
    }
    refreshFxMasks();
    ctx.showPopup(ux::pad::FX_NAMES[fx], on ? "ON" : "OFF");
  }

  // Roll and Kill are sequencer-side masks; recompute them from fxOn + targets.
  void refreshFxMasks() {
    uint8_t roll = 0;
    for (uint8_t i = 0; i < 3; ++i) {
      if ((fxOn >> (ux::pad::FX_ROLL4 + i)) & 1U) roll = ux::pad::ROLL_STEPS[i];
    }
    uint8_t rollMask = roll ? fxTargets : 0;
    if (roll != appliedRoll || rollMask != appliedRollMask) { // re-anchoring restarts the repeat
      ctx.seq.setRoll(roll, rollMask);
      appliedRoll = roll;
      appliedRollMask = rollMask;
    }
    uint8_t kill = ((fxOn >> ux::pad::FX_KILL) & 1U) ? fxTargets : 0;
    if (kill != ctx.seq.currentKillMask()) ctx.seq.setKillMask(kill);
  }

  static uint8_t throwTo(uint8_t fx) { return fx == ux::pad::FX_DARK ? 12 : 127; }
  // Throw FX override a track's stored value while on and restore it when off.
  void applyFxToTrack(uint8_t fx, uint8_t t, bool on) {
    const Track& tr = ctx.seq.track(t);
    switch (fx) {
      case ux::pad::FX_REVERB:  ctx.voices.cc(tr.bus, tr.midiCh, 91, on ? throwTo(fx) : tr.reverb); break;
      case ux::pad::FX_CHORUS:  ctx.voices.cc(tr.bus, tr.midiCh, 93, on ? throwTo(fx) : tr.chorus); break;
      case ux::pad::FX_DARK:    ctx.voices.tone(tr.bus, tr.midiCh, mc::voice::Tone::Cutoff, on ? throwTo(fx) : tr.cutoff); break;
      case ux::pad::FX_VIBRATO: ctx.voices.tone(tr.bus, tr.midiCh, mc::voice::Tone::VibDepth, on ? throwTo(fx) : tr.vibDepth); break;
      default: break;
    }
  }

  void applyFxMasterEncoder(uint8_t enc, int val, bool isRel) {
    auto& gl = ctx.synth.globals();
    switch (enc) {
      case 0: ctx.synth.setReverbType(static_cast<uint8_t>(ctx.turnIdx(gl.reverbType, val, isRel, 0, 7))); ctx.showPopup("SAM Rev Type", mc::gm::REVERB_TYPES[gl.reverbType]); break;
      case 1: ctx.synth.setReverbLevel(ctx.turn7(gl.reverbLevel, val, isRel)); ctx.showParam7("SAM Rev Lvl", gl.reverbLevel); break;
      case 2: ctx.synth.setReverbTime(ctx.turn7(gl.reverbTime, val, isRel));   ctx.showParam7("SAM Rev Time", gl.reverbTime); break;
      case 3: ctx.synth.setChorusType(static_cast<uint8_t>(ctx.turnIdx(gl.chorusType, val, isRel, 0, 7))); ctx.showPopup("SAM Cho Type", mc::gm::CHORUS_TYPES[gl.chorusType]); break;
      case 4: ctx.synth.setChorusLevel(ctx.turn7(gl.chorusLevel, val, isRel)); ctx.showParam7("SAM Cho Lvl", gl.chorusLevel); break;
      case 5: ctx.synth.setChorusDepth(ctx.turn7(gl.chorusDepth, val, isRel)); ctx.showParam7("SAM Cho Dep", gl.chorusDepth); break;
      case 6: ctx.synth.setMasterVolume(ctx.turn7(gl.masterVol, val, isRel));  ctx.showParam7("SAM Master", gl.masterVol); break;
      case 7: {
        uint8_t mf = ctx.turn7(ctx.outputs.circuit.masterFilter(), val, isRel);
        ctx.outputs.circuit.setMasterFilter(mf);
        char vBuf[8];
        snprintf(vBuf, sizeof(vBuf), "%+d", int(mf) - 64);
        ctx.showParamBar("Circuit Flt", vBuf, mf, 0, 127, true);
        break;
      }
    }
  }

  void renderFx(ux::Rgb* px, uint32_t nowMs) {
    for (uint8_t t = 0; t < 8; ++t) {
      bool target = (fxTargets >> t) & 1U;
      px[t] = target ? ux::channelPad(ctx.trackColor(t), true, ctx.trackActivity(t, nowMs)) : ux::scaled(ctx.trackColor(t), 8);
    }
    static constexpr ux::Rgb FX_COL[ux::pad::FX_COUNT] = {
      {0x30, 0x00, 0x7F}, {0x00, 0x50, 0x7F}, {0x7F, 0x30, 0x00}, {0x60, 0x7F, 0x00},
      {0x00, 0x7F, 0x30}, {0x00, 0x7F, 0x60}, {0x30, 0x7F, 0x7F}, {0x7F, 0x00, 0x00},
    };
    for (uint8_t fx = 0; fx < ux::pad::FX_COUNT; ++fx) {
      px[8 + fx] = ((fxOn >> fx) & 1U) ? FX_COL[fx] : ux::scaled(FX_COL[fx], 18);
    }
  }

private:
  Core& ctx;
  uint8_t fxOn = 0;         // bit per ux::pad::Fx
  uint8_t fxTargets = 0xFF; // tracks receiving the performance FX
  uint8_t appliedRoll = 0, appliedRollMask = 0;
};

}  // namespace brain
}  // namespace mc
