#pragma once
#include <microcell/surface/page.h>
#include "../surface_core.h"

namespace mc {
namespace brain {

class MixerPage : public mc::surface::Page {
public:
  using Mode = ux::Mode;
  using Bank = ux::Bank;
  using Pads = ux::Pads;

  explicit MixerPage(Core& core) : ctx(core) {}

  // The page (microcell/surface/page.h)
  void press(uint8_t pad, uint8_t) override { onMixerPad(pad, true); }
  void release(uint8_t pad) override { onMixerPad(pad, false); }
  void turn(uint8_t enc, int val, bool isRel) override { applyMixerBankEncoder(enc, val, isRel); }
  void render(ux::Rgb* px, uint8_t, uint32_t nowMs) override { renderMixer(px, nowMs); }
  void values(char out[8][6]) const override {
    bool isL6 = ctx.showsL6();
    for (int i = 0; i < 8; ++i) {
      bool m = isL6 ? ctx.l6.effectiveMuted(i) : ctx.seq.isTrackEffectivelyMuted(i);
      if (m) snprintf(out[i], 6, "MUTE");
      else snprintf(out[i], 6, "%d", isL6 ? ctx.l6.strip(i).level : ctx.seq.track(i).volume);
    }
  }

  // --- MixerStrip: top = hold for channel strip · bottom = mute (Func: solo), tap/hold ---
  void onMixerPad(uint8_t idx, bool down) {
    bool isL6 = ctx.showsL6();
    if (idx < 8) {
      if (down) {
        ctx.heldPad = static_cast<int8_t>(idx);
        ctx.heldPadUsedAsMod = true;
        char title[20];
        if (isL6) {
          ctx.lastL6Idx = idx;
          snprintf(title, sizeof(title), "L6M CH%d STRIP", idx + 1);
          static const char* const L6_STRIP[8] = {"HiEQ", "MdEQ", "LoEQ", "Pan", "Aux1", "Aux2", "EFX", "Lvl"};
          ctx.showGridPopup(title, L6_STRIP);
        } else {
          ctx.activeTrack = idx;
          snprintf(title, sizeof(title), "T%d:%s STRIP", idx + 1, ctx.seq.track(idx).label);
          static const char* const TRK_STRIP[8] = {"Cut", "Res", "Rel", "Pan", "Rev", "Cho", "Expr", "Vol"};
          ctx.showGridPopup(title, TRK_STRIP);
        }
      } else if (ctx.heldPad == idx) {
        ctx.heldPad = -1;
      }
      ctx.padsDirty = ctx.statDirty = true;
      return;
    }
    uint8_t ch = static_cast<uint8_t>(idx - 8);
    if (down) {
      uint8_t tag = ctx.funcHeld ? Core::TAG_SOLO : Core::TAG_MUTE;
      if (ctx.funcHeld) ctx.funcComboUsed = true;
      ctx.latch.press(idx, millis(), tag);
      toggleChannel(ch, tag == Core::TAG_SOLO, isL6);
    } else {
      uint8_t tag = 0;
      if (ctx.latch.release(idx, millis(), tag)) toggleChannel(ch, tag == Core::TAG_SOLO, isL6); // hold = temporary
    }
    ctx.padsDirty = true;
  }

  void toggleChannel(uint8_t ch, bool solo, bool isL6) {
    char t[20];
    if (isL6) {
      ctx.lastL6Idx = ch;
      snprintf(t, sizeof(t), "L6M CH%d", ch + 1);
      if (solo) ctx.l6.toggleSolo(ch); else ctx.l6.toggleMute(ch);
      ctx.showPopup(t, solo ? (ctx.l6.strip(ch).solo ? "SOLO" : "SOLO OFF") : (ctx.l6.strip(ch).muted ? "MUTED" : "ACTIVE"));
    } else {
      Track& tr = ctx.seq.track(ch);
      if (solo) tr.solo = !tr.solo; else tr.muted = !tr.muted;
      ctx.seq.syncTrackMutes();
      ctx.showPopup(tr.label, solo ? (tr.solo ? "SOLO" : "SOLO OFF") : (tr.muted ? "MUTED" : "ACTIVE"));
    }
    ctx.statDirty = true;
  }

  // Mixer: encoder N = channel N level
  void applyMixerBankEncoder(uint8_t enc, int val, bool isRel) {
    char title[24];
    if (!ctx.showsL6()) {
      Track& tr = ctx.seq.track(enc);
      tr.volume = ctx.turn7(tr.volume, val, isRel);
      if (!ctx.seq.isTrackEffectivelyMuted(enc)) ctx.voices.cc(tr.bus, tr.midiCh, 7, tr.volume);
      snprintf(title, sizeof(title), "T%d:%s VOL", enc + 1, tr.label);
      ctx.showParam7(title, tr.volume);
    } else {
      ctx.lastL6Idx = enc;
      uint8_t lvl = ctx.turn7(ctx.l6.strip(enc).level, val, isRel);
      ctx.l6.setLevel(enc, lvl);
      snprintf(title, sizeof(title), "L6M CH%d LVL", enc + 1);
      ctx.showParam7(title, lvl);
    }
    ctx.padsDirty = true;
  }

  void applyMixerStripEncoder(uint8_t chIdx, uint8_t enc, int val, bool isRel) {
    char title[24], vBuf[24];
    if (!ctx.showsL6()) {
      Track& tr = ctx.seq.track(chIdx);
      static const char* const N[8] = {"CUTOFF", "RES", "REL", "PAN", "REV", "CHO", "EXPR", "VOL"};
      snprintf(title, sizeof(title), "T%d %s", chIdx + 1, N[enc & 7]);
      switch (enc) {
        case 0: tr.cutoff    = ctx.turn7(tr.cutoff, val, isRel);    ctx.voices.tone(tr.bus, tr.midiCh, mc::voice::Tone::Cutoff, tr.cutoff);       ctx.showParam7(title, tr.cutoff); break;
        case 1: tr.resonance = ctx.turn7(tr.resonance, val, isRel); ctx.voices.tone(tr.bus, tr.midiCh, mc::voice::Tone::Resonance, tr.resonance); ctx.showParam7(title, tr.resonance); break;
        case 2: tr.release   = ctx.turn7(tr.release, val, isRel);   ctx.voices.tone(tr.bus, tr.midiCh, mc::voice::Tone::Release, tr.release);           ctx.showParam7(title, tr.release); break;
        case 3: tr.pan       = ctx.turn7(tr.pan, val, isRel);       ctx.voices.cc(tr.bus, tr.midiCh, 10, tr.pan); ctx.formatPan(vBuf, sizeof(vBuf), tr.pan); ctx.showParamBar(title, vBuf, tr.pan, 0, 127, true); break;
        case 4: tr.reverb    = ctx.turn7(tr.reverb, val, isRel);    ctx.voices.cc(tr.bus, tr.midiCh, 91, tr.reverb);                ctx.showParam7(title, tr.reverb); break;
        case 5: tr.chorus    = ctx.turn7(tr.chorus, val, isRel);    ctx.voices.cc(tr.bus, tr.midiCh, 93, tr.chorus);                ctx.showParam7(title, tr.chorus); break;
        case 6: tr.expr      = ctx.turn7(tr.expr, val, isRel);      ctx.voices.cc(tr.bus, tr.midiCh, 11, tr.expr);                  ctx.showParam7(title, tr.expr); break;
        case 7: tr.volume    = ctx.turn7(tr.volume, val, isRel);    if (!ctx.seq.isTrackEffectivelyMuted(chIdx)) ctx.voices.cc(tr.bus, tr.midiCh, 7, tr.volume); ctx.showParam7(title, tr.volume); break;
      }
      ctx.padsDirty = true;
      return;
    }
    ctx.lastL6Idx = chIdx;
    const auto& s = ctx.l6.strip(chIdx);
    static const char* const N[8] = {"HI", "MID", "LO", "PAN", "AUX1", "AUX2", "TRIM", "LVL"};
    snprintf(title, sizeof(title), "L6M CH%d %s", chIdx + 1, N[enc & 7]);
    auto eq = [&](uint8_t v) { snprintf(vBuf, sizeof(vBuf), "%+d", int(v) - 64); ctx.showParamBar(title, vBuf, v, 0, 127, true); };
    switch (enc) {
      case 0: { uint8_t v = ctx.turn7(s.eqHigh, val, isRel); ctx.l6.setEqHigh(chIdx, v); eq(v); break; }
      case 1: { uint8_t v = ctx.turn7(s.eqMid, val, isRel);  ctx.l6.setEqMid(chIdx, v);  eq(v); break; }
      case 2: { uint8_t v = ctx.turn7(s.eqLow, val, isRel);  ctx.l6.setEqLow(chIdx, v);  eq(v); break; }
      case 3: { uint8_t v = ctx.turn7(s.pan, val, isRel);    ctx.l6.setPan(chIdx, v); ctx.formatPan(vBuf, sizeof(vBuf), v); ctx.showParamBar(title, vBuf, v, 0, 127, true); break; }
      case 4: { uint8_t v = ctx.turn7(s.aux1, val, isRel);   ctx.l6.setAux1(chIdx, v);  ctx.showParam7(title, v); break; }
      case 5: { uint8_t v = ctx.turn7(s.aux2, val, isRel);   ctx.l6.setAux2(chIdx, v);  ctx.showParam7(title, v); break; }
      case 6: { uint8_t v = ctx.turn7(s.efx, val, isRel);    ctx.l6.setEfx(chIdx, v);  ctx.showParam7(title, v); break; }
      case 7: { uint8_t v = ctx.turn7(s.level, val, isRel);  ctx.l6.setLevel(chIdx, v); ctx.showParam7(title, v); break; }
    }
    ctx.padsDirty = true;
  }

  void onMixerTool(uint8_t idx) {
    bool isL6 = ctx.showsL6();
    if (idx != ux::pad::TOOL_UNMUTE_ALL && idx != ux::pad::TOOL_UNSOLO_ALL) return;
    bool solo = (idx == ux::pad::TOOL_UNSOLO_ALL);
    for (uint8_t i = 0; i < 8; ++i) {
      if (isL6) {
        if (solo ? ctx.l6.strip(i).solo : ctx.l6.strip(i).muted) solo ? ctx.l6.toggleSolo(i) : ctx.l6.toggleMute(i);
      } else {
        if (solo) ctx.seq.track(i).solo = false; else ctx.seq.track(i).muted = false;
      }
    }
    if (!isL6) ctx.seq.syncTrackMutes();
    ctx.showPopup(isL6 ? "L6max" : "Tracks", solo ? "All Solos Off" : "All Unmuted");
  }

  void renderMixer(ux::Rgb* px, uint32_t nowMs) {
    bool isL6 = ctx.showsL6();
    for (uint8_t i = 0; i < 8; ++i) {
      uint8_t lvl = isL6 ? ctx.l6.strip(i).level : ctx.seq.track(i).volume;
      ux::Rgb base = isL6 ? ux::Rgb{0x7F, 0x00, 0x7F} : ctx.trackColor(i);
      px[i] = (ctx.heldPad == i) ? ux::WHITE : ux::scaled(base, static_cast<uint8_t>(10 + (lvl * 117) / 127));

      bool muted = isL6 ? ctx.l6.effectiveMuted(i) : ctx.seq.isTrackEffectivelyMuted(i);
      bool solo  = isL6 ? ctx.l6.strip(i).solo : ctx.seq.track(i).solo;
      if (solo) px[8 + i] = ux::YELLOW;
      else if (muted) px[8 + i] = ux::scaled(ux::RED, 90);
      else px[8 + i] = isL6 ? ux::Rgb{0x08, 0x28, 0x08} : ux::channelPad(ctx.trackColor(i), false, ctx.trackActivity(i, nowMs));
    }
  }

private:
  Core& ctx;
};

}  // namespace brain
}  // namespace mc
