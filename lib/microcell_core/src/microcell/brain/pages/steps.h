#pragma once
#include <microcell/surface/page.h>
#include "../surface_core.h"

namespace mc {
namespace brain {

class StepsPage : public mc::surface::Page {
public:
  using Mode = ux::Mode;
  using Bank = ux::Bank;
  using Pads = ux::Pads;

  explicit StepsPage(Core& core) : ctx(core) {}

  // The page (microcell/surface/page.h)
  void press(uint8_t pad, uint8_t vel) override { onStepPadPress(pad, vel); }
  void release(uint8_t pad) override { onStepPadRelease(pad); }
  void turn(uint8_t enc, int val, bool isRel) override { applyStepsEncoder(enc, val, isRel); }
  void render(ux::Rgb* px, uint8_t, uint32_t) override { renderSteps(px); }
  void values(char out[8][6]) const override {
    const Track& tr = ctx.seq.track(ctx.activeTrack);
    snprintf(out[0], 6, "%u", ctx.seq.bpm());
    snprintf(out[1], 6, "%d%%", ctx.seq.globalSwing());
    snprintf(out[2], 6, "%d", tr.length);
    snprintf(out[3], 6, "%.4s", Sequencer::DIV_NAMES[tr.clockDivIdx % 6]);
    snprintf(out[4], 6, "%d%%", tr.swing);
    snprintf(out[5], 6, "<->");
    snprintf(out[6], 6, "%d%%", tr.defaultGate);
    snprintf(out[7], 6, "%+d", static_cast<int>(tr.probBias));
  }

  // --- Steps: tap toggle · hold = p-locks / chord rec · hold A + tap B = tie · Func = copy ---
  void onStepPadPress(uint8_t idx, uint8_t vel) {
    (void)vel;
    uint8_t stepIdx = ctx.stepIndex(idx);
    if (ctx.funcHeld) {
      ctx.funcComboUsed = true;
      char title[22];
      if (ctx.funcCopySourceStep < 0) {
        ctx.seq.copyStep(ctx.activeTrack, stepIdx, ctx.stepClip);
        ctx.funcCopySourceStep = static_cast<int8_t>(stepIdx);
        snprintf(title, sizeof(title), "COPY STP %02d", stepIdx + 1);
        ctx.showPopup(title, "Tap dst (+Pad^v)");
      } else {
        ctx.seq.pasteStep(ctx.activeTrack, stepIdx, ctx.stepClip);
        snprintf(title, sizeof(title), "PASTE -> %02d", stepIdx + 1);
        ctx.showPopup(title, ctx.stepClip.active ? "Step Copied" : "Rest Copied");
      }
      ctx.padsDirty = ctx.statDirty = true;
      return;
    }
    if (ctx.heldPad >= 0 && ctx.heldPad != idx) {
      uint8_t startStep = ctx.stepIndex(static_cast<uint8_t>(ctx.heldPad));
      ctx.heldPadUsedAsMod = true;
      char title[22], val[22];
      if (stepIdx > startStep) {
        uint8_t span = ctx.seq.setStepTie(ctx.activeTrack, startStep, stepIdx);
        snprintf(title, sizeof(title), "STP %02d -> %02d", startStep + 1, stepIdx + 1);
        snprintf(val, sizeof(val), "TIE (%d steps)", span);
      } else {
        ctx.seq.setStepTie(ctx.activeTrack, startStep, startStep);
        snprintf(title, sizeof(title), "STP %02d", startStep + 1);
        snprintf(val, sizeof(val), "TIE OFF (1 st)");
      }
      ctx.showPopup(title, val);
      ctx.padsDirty = ctx.statDirty = true;
      return;
    }
    ctx.heldPad = static_cast<int8_t>(idx);
    ctx.heldPadUsedAsMod = false;
    ctx.stepRecCleared = false;
    showStepHoldInfo(stepIdx);
    ctx.padsDirty = true;
  }

  void onStepPadRelease(uint8_t idx) {
    if (ctx.heldPad != idx) return;
    if (!ctx.heldPadUsedAsMod) {
      uint8_t stepIdx = ctx.stepIndex(idx);
      char title[22];
      if (ctx.isDrumSeqTrack()) {
        bool on = ctx.seq.toggleStepNote(ctx.activeTrack, stepIdx, ctx.selectedDrumNote(), 105);
        snprintf(title, sizeof(title), "S%02d %s", stepIdx + 1, ctx.selectedDrumName());
        ctx.showPopup(title, on ? "ON" : "OFF");
      } else {
        bool on = ctx.seq.toggleStep(ctx.activeTrack, stepIdx);
        snprintf(title, sizeof(title), "Step %d", stepIdx + 1);
        ctx.showPopup(title, on ? "Active" : "Off");
      }
    }
    ctx.heldPad = -1;
    ctx.heldPadUsedAsMod = false;
    ctx.stepRecCleared = false;
    ctx.padsDirty = ctx.statDirty = true;
  }

  void clearHeldStep() {
    uint8_t stepIdx = ctx.stepIndex(static_cast<uint8_t>(ctx.heldPad));
    ctx.heldPadUsedAsMod = true;
    char title[20];
    snprintf(title, sizeof(title), "STP %02d", stepIdx + 1);
    if (ctx.seq.track(ctx.activeTrack).steps[stepIdx].hasLocks()) {
      ctx.seq.clearStepLocks(ctx.activeTrack, stepIdx);
      ctx.showPopup(title, "Locks Cleared");
    } else {
      ctx.seq.clearStepNotes(ctx.activeTrack, stepIdx);
      ctx.seq.withLock([&]() {
        ctx.seq.track(ctx.activeTrack).steps[stepIdx].active = false;
        ctx.seq.track(ctx.activeTrack).steps[stepIdx].tieSteps = 1;
      });
      ctx.showPopup(title, "Step Cleared");
    }
    ctx.padsDirty = true;
  }

  void showStepHoldInfo(uint8_t stepIdx) {
    const Step& st = ctx.seq.track(ctx.activeTrack).steps[stepIdx & 0x1F];
    char title[24];
    if (ctx.isDrumSeqTrack()) {
      bool hasSel = ctx.seq.stepHasNote(ctx.activeTrack, stepIdx, ctx.selectedDrumNote());
      snprintf(title, sizeof(title), "S%02d %.9s%s", stepIdx + 1, ctx.selectedDrumName(), hasSel ? "*" : "");
    } else if (st.active) {
      uint8_t nc = ctx.seq.stepNoteCount(ctx.activeTrack, stepIdx);
      if (nc > 1) {
        snprintf(title, sizeof(title), "S%02d [%dN %dst]", stepIdx + 1, nc, st.tieSteps);
      } else {
        char nBuf[8];
        int16_t fn = ctx.seq.stepFirstNote(ctx.activeTrack, stepIdx);
        if (fn >= 0) mc::music::formatNote(static_cast<uint8_t>(fn), nBuf, sizeof(nBuf));
        else snprintf(nBuf, sizeof(nBuf), "---");
        snprintf(title, sizeof(title), "S%02d [%s %dst]", stepIdx + 1, nBuf, st.tieSteps);
      }
    } else {
      snprintf(title, sizeof(title), "S%02d [REST]", stepIdx + 1);
    }
    static const char* const STEP_CELLS[8] = {"Pit", "Vel", "Gate", "Prob", "Cut", "Res", "FX", "Rat"};
    ctx.showGridPopup(title, STEP_CELLS);
  }

  void applyStepsEncoder(uint8_t enc, int val, bool isRel) {
    Track& tr = ctx.seq.track(ctx.activeTrack);
    char vBuf[24];
    switch (enc) {
      case 0: {
        int bpm = isRel ? static_cast<int>(ctx.seq.bpm()) + val : (40 + (val * 200) / 127);
        ctx.seq.setBpm(static_cast<uint16_t>(constrain(bpm, 40, 240)));
        snprintf(vBuf, sizeof(vBuf), "%u BPM", ctx.seq.bpm());
        ctx.showParamBar("Tempo", vBuf, ctx.seq.bpm(), 40, 240);
        ctx.statDirty = true;
        break;
      }
      case 1:
        ctx.seq.setGlobalSwing(static_cast<uint8_t>(ctx.turnIdx(ctx.seq.globalSwing(), val, isRel, 50, 75)));
        snprintf(vBuf, sizeof(vBuf), "%d%%", ctx.seq.globalSwing());
        ctx.showParamBar("Global Swing", vBuf, ctx.seq.globalSwing(), 50, 75);
        break;
      case 2:
        tr.length = static_cast<uint8_t>(ctx.turnIdx(tr.length, val, isRel, 1, 32));
        snprintf(vBuf, sizeof(vBuf), "%d st", tr.length);
        ctx.showParamBar("Track Length", vBuf, tr.length, 1, 32);
        ctx.padsDirty = ctx.statDirty = true;
        break;
      case 3:
        tr.clockDivIdx = static_cast<uint8_t>(ctx.turnIdx(tr.clockDivIdx, val, isRel, 0, 5));
        ctx.showPopup("Clock Div", Sequencer::DIV_NAMES[tr.clockDivIdx]);
        ctx.statDirty = true;
        break;
      case 4:
        tr.swing = static_cast<uint8_t>(ctx.turnIdx(tr.swing, val, isRel, 50, 75));
        snprintf(vBuf, sizeof(vBuf), "%d%%", tr.swing);
        ctx.showParamBar("Track Swing", vBuf, tr.swing, 50, 75);
        break;
      case 5:
        ctx.seq.rotatePattern(ctx.activeTrack, val > 0 ? 1 : -1);
        ctx.showPopup("Pattern Rotate", val > 0 ? "Right >>" : "<< Left");
        ctx.padsDirty = true;
        break;
      case 6:
        tr.defaultGate = static_cast<uint8_t>(isRel ? constrain(static_cast<int>(tr.defaultGate) + val * 5, 5, 100)
                                                    : constrain(5 + (val * 95) / 127, 5, 100));
        snprintf(vBuf, sizeof(vBuf), "%d%%", tr.defaultGate);
        ctx.showParamBar("Default Gate", vBuf, tr.defaultGate, 5, 100);
        break;
      case 7:
        tr.probBias = static_cast<int8_t>(isRel ? constrain(static_cast<int>(tr.probBias) + val * 2, -50, 50)
                                                : constrain(((val - 64) * 50) / 64, -50, 50));
        snprintf(vBuf, sizeof(vBuf), "%+d%%", static_cast<int>(tr.probBias));
        ctx.showParamBar("Prob Bias", vBuf, tr.probBias, -50, 50, true);
        break;
    }
  }

  void applyStepPLockEncoder(uint8_t stepIdx, uint8_t enc, int val, bool isRel, bool wake = true) {
    char title[24] = "";
    char vBuf[24] = "";
    bool hasBar = false, bipolar = false;
    int barVal = 0, barMin = 0, barMax = 127;
    ctx.seq.withLock([&]() {
      Track& tr = ctx.seq.track(ctx.activeTrack);
      Step& st = tr.steps[stepIdx & 0x1F];
      if (!st.active && wake) {  // a step off is switched on, unless `wake` says to leave it
        st.active = true;
        if (stepIdx >= tr.length) tr.length = (stepIdx >= 16) ? 32 : static_cast<uint8_t>(stepIdx + 1);
        if (st.headNote < 0) {
          uint8_t defN = ctx.isDrumSeqTrack() ? ctx.selectedDrumNote() : tr.defaultNote;
          ctx.seq.addStepNote(ctx.activeTrack, stepIdx, defN, st.vel);
        }
      }
      auto lock7 = [&](uint8_t& field, const char* name) {
        int cur = (field == 0xFF) ? -1 : static_cast<int>(field);
        int nxt = isRel ? constrain(cur + val * 2, -1, 127) : (val == 0 ? -1 : val);
        field = (nxt < 0) ? 0xFF : static_cast<uint8_t>(nxt);
        snprintf(title, sizeof(title), "S%02d %s", stepIdx + 1, name);
        if (field == 0xFF) snprintf(vBuf, sizeof(vBuf), "OFF");
        else { snprintf(vBuf, sizeof(vBuf), "%d LCK", field); hasBar = true; barVal = field; }
      };
      switch (enc) {
        case 0: // Pitch offset (-24..+24)
          st.pitchOff = static_cast<int8_t>(isRel ? constrain(static_cast<int>(st.pitchOff) + (val > 0 ? 1 : -1), -24, 24)
                                                  : constrain(((val - 64) * 24) / 64, -24, 24));
          snprintf(title, sizeof(title), "S%02d PITCH", stepIdx + 1);
          snprintf(vBuf, sizeof(vBuf), "%+d st", static_cast<int>(st.pitchOff));
          hasBar = true; bipolar = true; barVal = st.pitchOff; barMin = -24; barMax = 24;
          break;
        case 1: // Step velocity (1..127)
          st.vel = static_cast<uint8_t>(isRel ? constrain(static_cast<int>(st.vel) + val * 2, 1, 127) : constrain(val, 1, 127));
          snprintf(title, sizeof(title), "S%02d VEL", stepIdx + 1);
          snprintf(vBuf, sizeof(vBuf), "%d", st.vel);
          hasBar = true; barVal = st.vel; barMin = 1; barMax = 127;
          break;
        case 2: // Gate 5..100% -> legato -> 2..16 step tie
          if (isRel) {
            if (st.tieSteps > 1) {
              int nxt = static_cast<int>(st.tieSteps) + (val > 0 ? 1 : -1);
              if (nxt <= 1) { st.tieSteps = 1; st.gatePct = 100; }
              else st.tieSteps = static_cast<uint8_t>(constrain(nxt, 2, 16));
            } else if (st.gatePct >= 100 && val > 0) {
              st.tieSteps = 2;
              st.gatePct = 85;
            } else {
              st.gatePct = static_cast<uint8_t>(constrain(static_cast<int>(st.gatePct) + val * 5, 5, 100));
            }
          } else if (val <= 80) {
            st.tieSteps = 1;
            st.gatePct = static_cast<uint8_t>(constrain(5 + (val * 95) / 80, 5, 100));
          } else {
            st.tieSteps = static_cast<uint8_t>(constrain(2 + ((val - 81) * 14) / 46, 2, 16));
            st.gatePct = 85;
          }
          {
            // a tie holds over the rests after it, up to the next step that plays or the pattern's end
            const uint8_t most = ctx.seq.maxTie(ctx.activeTrack, stepIdx);
            if (st.tieSteps > most) {
              st.tieSteps = most > 1 ? most : 1;
              if (most <= 1) st.gatePct = 100;
            }
          }
          snprintf(title, sizeof(title), "S%02d GATE", stepIdx + 1);
          if (st.tieSteps > 1) { snprintf(vBuf, sizeof(vBuf), "%dst TIE", st.tieSteps); hasBar = true; barVal = st.tieSteps; barMin = 1; barMax = 16; }
          else if (st.gatePct >= 100) { snprintf(vBuf, sizeof(vBuf), "100%% LEG"); hasBar = true; barVal = 100; barMin = 5; barMax = 100; }
          else { snprintf(vBuf, sizeof(vBuf), "%d%%", st.gatePct); hasBar = true; barVal = st.gatePct; barMin = 5; barMax = 100; }
          break;
        case 3: // Probability
          st.prob = static_cast<uint8_t>(isRel ? constrain(static_cast<int>(st.prob) + val * 5, 0, 100)
                                               : constrain((val * 100) / 127, 0, 100));
          snprintf(title, sizeof(title), "S%02d PROB", stepIdx + 1);
          snprintf(vBuf, sizeof(vBuf), "%d%%", st.prob);
          hasBar = true; barVal = st.prob; barMin = 0; barMax = 100;
          break;
        case 4: lock7(st.cutLock, "CUT"); break;
        case 5: lock7(st.resLock, "RES"); break;
        case 6: lock7(st.fxLock, "FX"); break;
        case 7: // Ratchet 1x..4x
          st.ratchet = static_cast<uint8_t>(isRel ? constrain(static_cast<int>(st.ratchet) + (val > 0 ? 1 : -1), 1, 4)
                                                  : constrain(1 + val / 32, 1, 4));
          snprintf(title, sizeof(title), "S%02d RATCH", stepIdx + 1);
          snprintf(vBuf, sizeof(vBuf), "%dx", st.ratchet);
          hasBar = true; barVal = st.ratchet; barMin = 1; barMax = 4;
          break;
      }
    });
    if (title[0]) {
      if (hasBar) ctx.showParamBar(title, vBuf, barVal, barMin, barMax, bipolar);
      else ctx.showPopup(title, vBuf);
    }
    ctx.padsDirty = true;
  }

  // Steps (drum lanes aware): ties, locks, playhead, copy source
  void renderSteps(ux::Rgb* px) {
    const Track& tr = ctx.seq.track(ctx.activeTrack);
    bool lane = ctx.showsNoteLane();
    uint8_t ln = ctx.laneNote();
    uint8_t len = tr.length;
    ux::Rgb base = lane ? ux::drumLaneColor(ctx.selectedDrumPad) : ctx.trackColor(ctx.activeTrack);
    for (uint8_t i = 0; i < 16; ++i) {
      uint8_t s = ctx.stepIndex(i);
      bool inLen = (s < len);
      bool active = inLen && tr.steps[s].active;
      bool locked = active && tr.steps[s].hasLocks();
      ux::Rgb c = inLen ? ux::FAINT : ux::OFF;
      if (ctx.heldPad == i) c = ux::WHITE;
      else if (ctx.funcHeld && ctx.funcCopySourceStep == static_cast<int8_t>(s)) c = {0x7F, 0x70, 0x00};
      else if (ctx.seq.isPlaying() && tr.curStep == s) c = {0x70, 0x70, 0x70};
      else if (lane) {
        bool hit = inLen && ctx.seq.stepHasNote(ctx.activeTrack, s, ln);
        if (hit) c = locked ? ux::Rgb{0x7F, 0x48, 0x00} : base;
        else if (active) c = ux::scaled(ctx.trackColor(ctx.activeTrack), 20); // other notes on this step (groove ghost)
      } else if (locked) c = ux::AMBER;
      else if (active) c = base;
      else if (inLen && ctx.seq.isStepInTieTail(ctx.activeTrack, s)) c = ux::TEAL;
      px[i] = c;
    }
  }

private:
  Core& ctx;
};

}  // namespace brain
}  // namespace mc
