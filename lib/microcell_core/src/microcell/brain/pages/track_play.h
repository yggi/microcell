#pragma once
#include <microcell/surface/page.h>
#include "../surface_core.h"

namespace mc {
namespace brain {

class TrackPlayPage : public mc::surface::Page {
public:
  using Mode = ux::Mode;
  using Bank = ux::Bank;
  using Pads = ux::Pads;

  explicit TrackPlayPage(Core& core) : ctx(core) {}

  // The page (microcell/surface/page.h)
  void press(uint8_t pad, uint8_t) override { onTrackPlayPad(pad, true); }
  void release(uint8_t pad) override { onTrackPlayPad(pad, false); }
  void turn(uint8_t enc, int val, bool isRel) override {
    if (ctx.currentBank() == Bank::Tone) applyToneEncoder(enc, val, isRel);
    else applySoundEncoder(enc, val, isRel);
  }
  void render(ux::Rgb* px, uint8_t, uint32_t nowMs) override { renderTrackPlay(px, nowMs); }
  void values(char out[8][6]) const override {
    const Track& tr = ctx.seq.track(ctx.activeTrack);
    if (ctx.currentBank() == Bank::Tone) {
      const uint8_t v[8] = {tr.attack, tr.decay, tr.release, tr.glideTime,
                            tr.vibRate, tr.vibDepth, tr.vibDelay, tr.expr};
      for (int i = 0; i < 8; ++i) snprintf(out[i], 6, "%d", v[i]);
      if (tr.glideTime == 0) snprintf(out[3], 6, "OFF");
      return;
    }
    bool ext = isExtRoute(tr.bus);
    snprintf(out[0], 6, "%d", tr.program);
    if (ext) snprintf(out[1], 6, "%d", tr.bank);
    else if (tr.midiCh == 10) snprintf(out[1], 6, "K%d", mc::gm::drumKitIndex(tr.program));
    else snprintf(out[1], 6, "%.4s", mc::gm::FAMILY_NAMES[tr.program / 8]);
    snprintf(out[2], 6, "%d", tr.volume);
    Core::panShort(out[3], tr.pan);
    snprintf(out[4], 6, "%d", ext ? tr.macro1 : tr.reverb);
    snprintf(out[5], 6, "%d", ext ? tr.macro2 : tr.chorus);
    snprintf(out[6], 6, "%d", tr.cutoff);
    snprintf(out[7], 6, "%d", tr.resonance);
  }

  // --- TrackPlay: top = select track (Func: tap src, tap dst = copy track) · bottom = hold keys ---
  void onTrackPlayPad(uint8_t idx, bool down) {
    if (idx < 8) {
      if (!down) return;
      if (ctx.funcHeld) copyTrackGesture(idx);
      else ctx.selectTrack(idx);
      return;
    }
    if (idx == ux::pad::SUSTAIN) {
      ctx.setPadSustain(down);
      ctx.showPopup("Sustain", down ? "HOLD" : "OFF");
    } else if (idx == ux::pad::TRANSPOSE) {
      ctx.transpose.armed = down; // keys transpose only while the pad is held
      if (down) ctx.showPopup("Transpose", "Play a key");
      ctx.statDirty = true;
    }
    ctx.padsDirty = true;
  }

  // Func held: first track pad = source, every further tap pastes the source onto that track.
  void copyTrackGesture(uint8_t t) {
    ctx.funcComboUsed = true;
    char title[24];
    if (ctx.funcCopySourceTrack < 0) {
      ctx.funcCopySourceTrack = static_cast<int8_t>(t);
      snprintf(title, sizeof(title), "COPY T%d:%s", t + 1, ctx.seq.track(t).label);
      ctx.showPopup(title, "Tap dst track");
    } else if (ctx.funcCopySourceTrack != t) {
      ctx.seq.copyTrack(static_cast<uint8_t>(ctx.funcCopySourceTrack), t);
      snprintf(title, sizeof(title), "T%d -> T%d:%s", ctx.funcCopySourceTrack + 1, t + 1, ctx.seq.track(t).label);
      ctx.showPopup(title, "Pattern Copied");
    }
    ctx.padsDirty = ctx.statDirty = true;
  }

  // Program ±1 (drum tracks: valid SAM2695 kits)
  void stepPreset(uint8_t t, int dir) {
    Track& tr = ctx.seq.track(t);
    const uint8_t was = tr.program;
    if (ctx.isSamBus(tr.bus) && tr.midiCh == 10) {
      int k = constrain(static_cast<int>(mc::gm::drumKitIndex(tr.program)) + dir, 0, static_cast<int>(mc::gm::DRUM_KIT_COUNT) - 1);
      tr.program = mc::gm::DRUM_KITS[k];
      ctx.voices.program(tr.bus, tr.midiCh, tr.bank, tr.program);
      ctx.showPopup("Drum Kit", mc::gm::drumKitName(tr.program));
    } else {
      tr.program = ctx.clamp7(static_cast<int>(tr.program) + dir);
      ctx.voices.program(tr.bus, tr.midiCh, tr.bank, tr.program);
      char v[24];
      snprintf(v, sizeof(v), "%03d %s", tr.program, ctx.trackPatchName(t));
      ctx.showPopup("Program", v);
    }
    ctx.programTurned(t, was);
  }

  void applySoundEncoder(uint8_t enc, int val, bool isRel) {
    Track& tr = ctx.seq.track(ctx.activeTrack);
    bool ext = isExtRoute(tr.bus);
    bool kit = !ext && tr.midiCh == 10;
    const uint8_t was = tr.program;
    char vBuf[24];
    switch (enc) {
      case 0:
        if (kit) ctx.setDrumKit(tr, val, isRel);
        else {
          tr.program = ctx.turn7(tr.program, val, isRel);
          ctx.voices.program(tr.bus, tr.midiCh, tr.bank, tr.program);
          snprintf(vBuf, sizeof(vBuf), "%03d %s", tr.program, ctx.trackPatchName(ctx.activeTrack));
          ctx.showPopup("Program", vBuf);
        }
        ctx.programTurned(ctx.activeTrack, was);
        ctx.statDirty = ctx.padsDirty = true; // family color may change
        break;
      case 1:
        if (ext) {
          tr.bank = static_cast<uint8_t>(ctx.turnIdx(tr.bank, val, isRel, 0, 127));
          ctx.voices.program(tr.bus, tr.midiCh, tr.bank, tr.program);
          snprintf(vBuf, sizeof(vBuf), "Bank %d", tr.bank);
          ctx.showPopup("Bank MSB", vBuf);
        } else if (kit) {
          ctx.setDrumKit(tr, val, isRel);
        } else {
          int fam = ctx.turnIdx(tr.program / 8, val, isRel, 0, 15);
          tr.program = static_cast<uint8_t>(fam * 8);
          ctx.voices.program(tr.bus, tr.midiCh, tr.bank, tr.program);
          ctx.showPopup(mc::gm::FAMILY_NAMES[fam], ctx.trackPatchName(ctx.activeTrack));
        }
        ctx.programTurned(ctx.activeTrack, was);
        ctx.statDirty = ctx.padsDirty = true;
        break;
      case 2:
        tr.volume = ctx.turn7(tr.volume, val, isRel);
        if (!ctx.seq.isTrackEffectivelyMuted(ctx.activeTrack)) ctx.voices.cc(tr.bus, tr.midiCh, 7, tr.volume);
        ctx.showParam7("Volume", tr.volume);
        break;
      case 3:
        tr.pan = ctx.turn7(tr.pan, val, isRel);
        ctx.voices.cc(tr.bus, tr.midiCh, 10, tr.pan);
        ctx.formatPan(vBuf, sizeof(vBuf), tr.pan);
        ctx.showParamBar("Pan", vBuf, tr.pan, 0, 127, true);
        break;
      case 4:
        if (ext) { tr.macro1 = ctx.turn7(tr.macro1, val, isRel); ctx.voices.cc(tr.bus, tr.midiCh, 80, tr.macro1); ctx.showParam7("Macro 1", tr.macro1); }
        else     { tr.reverb = ctx.turn7(tr.reverb, val, isRel); ctx.voices.cc(tr.bus, tr.midiCh, 91, tr.reverb); ctx.showParam7("Reverb", tr.reverb); }
        break;
      case 5:
        if (ext) { tr.macro2 = ctx.turn7(tr.macro2, val, isRel); ctx.voices.cc(tr.bus, tr.midiCh, 81, tr.macro2); ctx.showParam7("Macro 2", tr.macro2); }
        else     { tr.chorus = ctx.turn7(tr.chorus, val, isRel); ctx.voices.cc(tr.bus, tr.midiCh, 93, tr.chorus); ctx.showParam7("Chorus", tr.chorus); }
        break;
      case 6: tr.cutoff = ctx.turn7(tr.cutoff, val, isRel); ctx.voices.tone(tr.bus, tr.midiCh, mc::voice::Tone::Cutoff, tr.cutoff); ctx.showParam7("Cutoff", tr.cutoff); break;
      case 7: tr.resonance = ctx.turn7(tr.resonance, val, isRel); ctx.voices.tone(tr.bus, tr.midiCh, mc::voice::Tone::Resonance, tr.resonance); ctx.showParam7("Resonance", tr.resonance); break;
    }
  }

  void applyToneEncoder(uint8_t enc, int val, bool isRel) {
    Track& tr = ctx.seq.track(ctx.activeTrack);
    switch (enc) {
      case 0: tr.attack   = ctx.turn7(tr.attack, val, isRel);   ctx.voices.tone(tr.bus, tr.midiCh, mc::voice::Tone::Attack, tr.attack);     ctx.showParam7("Attack", tr.attack); break;
      case 1: tr.decay    = ctx.turn7(tr.decay, val, isRel);    ctx.voices.tone(tr.bus, tr.midiCh, mc::voice::Tone::Decay, tr.decay);       ctx.showParam7("Decay", tr.decay); break;
      case 2: tr.release  = ctx.turn7(tr.release, val, isRel);  ctx.voices.tone(tr.bus, tr.midiCh, mc::voice::Tone::Release, tr.release);   ctx.showParam7("Release", tr.release); break;
      case 3: { // Glide time; 0 = portamento off (one control, no separate on/off toggle)
        tr.glideTime = ctx.turn7(tr.glideTime, val, isRel);
        tr.glideOn = tr.glideTime > 0;
        ctx.voices.glide(tr.bus, tr.midiCh, tr.glideOn, tr.glideTime);
        if (tr.glideOn) ctx.showParam7("Glide", tr.glideTime);
        else ctx.showParamBar("Glide", "OFF", 0, 0, 127);
        break;
      }
      case 4: tr.vibRate  = ctx.turn7(tr.vibRate, val, isRel);  ctx.voices.tone(tr.bus, tr.midiCh, mc::voice::Tone::VibRate, tr.vibRate);   ctx.showParam7("Vib Rate", tr.vibRate); break;
      case 5: tr.vibDepth = ctx.turn7(tr.vibDepth, val, isRel); ctx.voices.tone(tr.bus, tr.midiCh, mc::voice::Tone::VibDepth, tr.vibDepth); ctx.showParam7("Vib Depth", tr.vibDepth); break;
      case 6: tr.vibDelay = ctx.turn7(tr.vibDelay, val, isRel); ctx.voices.tone(tr.bus, tr.midiCh, mc::voice::Tone::VibDelay, tr.vibDelay); ctx.showParam7("Vib Delay", tr.vibDelay); break;
      case 7: tr.expr     = ctx.turn7(tr.expr, val, isRel);     ctx.voices.cc(tr.bus, tr.midiCh, 11, tr.expr);          ctx.showParam7("Expression", tr.expr); break;
    }
  }

  void renderTrackPlay(ux::Rgb* px, uint32_t nowMs) {
    ctx.renderTrackRow(px, nowMs, static_cast<uint8_t>(1U << ctx.activeTrack));
    if (ctx.funcHeld && ctx.funcCopySourceTrack >= 0) px[ctx.funcCopySourceTrack] = {0x7F, 0x70, 0x00};
    px[ux::pad::SUSTAIN]   = ctx.liveKeys.padSustained() ? ux::Rgb{0x30, 0x60, 0x7F} : ux::Rgb{0x06, 0x0C, 0x14};
    px[ux::pad::TRANSPOSE] = ctx.transpose.armed ? ux::Rgb{0x7F, 0x00, 0x7F} : ux::Rgb{0x14, 0x00, 0x18};
  }

private:
  Core& ctx;
};

}  // namespace brain
}  // namespace mc
