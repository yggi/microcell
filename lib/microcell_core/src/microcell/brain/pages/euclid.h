#pragma once
#include <microcell/surface/page.h>
#include "../surface_core.h"

namespace mc {
namespace brain {

class EuclidPage : public mc::surface::Page {
public:
  using Mode = ux::Mode;
  using Bank = ux::Bank;
  using Pads = ux::Pads;

  explicit EuclidPage(Core& core) : ctx(core) {}

  // The page (microcell/surface/page.h)
  void press(uint8_t pad, uint8_t) override { onEuclidPad(pad, true); }
  void release(uint8_t pad) override { onEuclidPad(pad, false); }
  void turn(uint8_t enc, int val, bool isRel) override { applyEuclidEncoder(enc, val, isRel); }
  void render(ux::Rgb* px, uint8_t, uint32_t nowMs) override {
    if (ctx.euLanesView) renderEuclidLanes(px, nowMs);
    else renderEuclidSteps(px);
  }
  void values(char out[8][6]) const override {
    uint8_t li = ctx.euclidLaneIdx();
    snprintf(out[0], 6, "%d", li + 1);
    const mc::seq::EuclidGlobals& g = ctx.seq.euclidGlobals();
    if (ctx.euLanesView) {
      snprintf(out[1], 6, "%d%%", g.prob);
      snprintf(out[2], 6, "+%d", g.accent);
      snprintf(out[3], 6, "%d", g.defSteps);
      snprintf(out[4], 6, "%d", g.defVel);
      snprintf(out[5], 6, "%d%%", g.defGate);
      snprintf(out[6], 6, "%d%%", g.defProb);
      snprintf(out[7], 6, "%s", mc::seq::RATE_NAMES[g.defRate]);
      return;
    }
    mc::seq::EuclidLane l = ctx.seq.euclidLane(ctx.activeTrack, li);
    l.touch(g); // an untouched lane shows the defaults it will start from
    snprintf(out[1], 6, "%d", l.steps);
    snprintf(out[2], 6, "%d", l.pulses);
    snprintf(out[3], 6, "%d", l.rotation % l.len());
    formatEuclidGate(l, out[4], 6);
    snprintf(out[5], 6, "%d%%", l.prob);
    snprintf(out[6], 6, "%d", l.mutate);
    if (ctx.isDrumSeqTrack()) snprintf(out[7], 6, "%d", l.vel);
    else snprintf(out[7], 6, "%.5s", mc::seq::ARP_NAMES[static_cast<uint8_t>(l.arp)]);
  }

  // --- Euclid lane steps view: tap = flip one step of the lane ---
  // --- Euclid all-lanes view: tap lane = open its steps · hold lane = target for encoders/keys ·
  //     Func + lane = mute · hold lane + Func = clear · melodic bottom row = lane mutes ---
  void onEuclidPad(uint8_t idx, bool down) {
    if (!ctx.euLanesView) {
      if (down) flipEuclidStep(ctx.stepIndex(idx));
      return;
    }
    bool drums = ctx.isDrumSeqTrack();
    if (!drums && idx >= 8) {
      if (down) toggleEuclidLaneMute(static_cast<uint8_t>(idx - 8));
      return;
    }
    const Track& tr = ctx.seq.track(ctx.activeTrack);
    if (down) {
      if (ctx.funcHeld) {
        ctx.funcComboUsed = true;
        toggleEuclidLaneMute(idx);
        return;
      }
      ctx.heldPad = static_cast<int8_t>(idx);
      ctx.heldPadUsedAsMod = false;
      selectEuclidLane(idx);
      if (drums) ctx.voices.noteOn(tr.bus, tr.midiCh, mc::gm::DRUM_PAD_NOTES[idx], 100);
      return;
    }
    if (ctx.heldPad != static_cast<int8_t>(idx)) return;
    ctx.heldPad = -1;
    if (drums) ctx.voices.noteOff(tr.bus, tr.midiCh, mc::gm::DRUM_PAD_NOTES[idx], 0);
    if (!ctx.heldPadUsedAsMod) { // a plain tap opens the lane
      ctx.euLanesView = false;
      ctx.showEncBankGrid();
    }
    ctx.padsDirty = ctx.statDirty = ctx.lcdDirty = true;
  }

  void flipEuclidStep(uint8_t stepIdx) {
    uint8_t li = ctx.euclidLaneIdx();
    mc::seq::EuclidLane& l = ctx.seq.euclidLane(ctx.activeTrack, li);
    l.touch(ctx.seq.euclidGlobals());
    if (stepIdx >= l.len()) return;
    ctx.seq.flipEuclidStep(ctx.activeTrack, li, stepIdx);
    char title[20];
    snprintf(title, sizeof(title), "L%d Step %d", li + 1, stepIdx + 1);
    ctx.showPopup(title, l.hitAt(stepIdx) ? "Hit" : "Rest");
    ctx.padsDirty = ctx.lcdDirty = true;
  }

  void selectEuclidLane(uint8_t lane) {
    ctx.euLane[ctx.activeTrack] = static_cast<uint8_t>(lane % ctx.euclidLaneCount());
    char name[20];
    ctx.euclidLaneName(ctx.euclidLaneIdx(), name, sizeof(name));
    const mc::seq::EuclidLane& l = ctx.seq.euclidLane(ctx.activeTrack, ctx.euclidLaneIdx());
    char val[24];
    if (l.used) snprintf(val, sizeof(val), "E%d/%d R%d%s", l.pulses, l.len(), l.rotation % l.len(), l.muted ? " MUTE" : "");
    else snprintf(val, sizeof(val), "empty");
    ctx.showPopup(name, val);
    ctx.padsDirty = ctx.statDirty = ctx.lcdDirty = true;
  }

  void toggleEuclidLaneMute(uint8_t lane) {
    mc::seq::EuclidLane& l = ctx.seq.euclidLane(ctx.activeTrack, lane);
    l.muted = !l.muted;
    char name[20];
    ctx.euclidLaneName(lane, name, sizeof(name));
    ctx.showPopup(name, l.muted ? "Lane Muted" : "Lane Active");
    ctx.padsDirty = ctx.lcdDirty = true;
  }

  // Hold lane + Func (all-lanes view): reset the lane to an untouched, silent lane.
  void clearHeldEuclidLane() {
    uint8_t lane = static_cast<uint8_t>(ctx.heldPad);
    ctx.heldPadUsedAsMod = true;
    ctx.seq.clearEuclidLane(ctx.activeTrack, lane);
    char name[20];
    ctx.euclidLaneName(lane, name, sizeof(name));
    ctx.showPopup(name, "Lane Cleared");
    ctx.padsDirty = ctx.lcdDirty = true;
  }

  // Melodic lane notes from the keybed: keys pressed together form one chord; a new press after
  // all keys were released replaces the lane's notes.
  bool euclidTakesKeys() const {
    if (ctx.currentBank() != Bank::Euclid || ctx.isDrumSeqTrack() || ctx.contextHeld) return false;
    return !ctx.euLanesView || (ctx.heldPad >= 0 && ctx.heldPad < 8);
  }

  void enterEuclidKey(uint8_t key, uint8_t vel) {
    uint8_t lane = ctx.euLanesView ? static_cast<uint8_t>(ctx.heldPad) : ctx.euclidLaneIdx();
    mc::seq::EuclidLane& l = ctx.seq.euclidLane(ctx.activeTrack, lane);
    bool fresh = !(ctx.euEntryKeys[0] | ctx.euEntryKeys[1] | ctx.euEntryKeys[2] | ctx.euEntryKeys[3]);
    l.touch(ctx.seq.euclidGlobals());
    if (fresh) l.noteCount = 0;
    l.vel = fresh ? vel : max(l.vel, vel); // melodic lane velocity = how hard its notes were played
    l.addNote(key);
    ctx.euEntryKeys[key >> 5] |= (1UL << (key & 31));
    if (ctx.euLanesView) ctx.heldPadUsedAsMod = true;
    char name[20], val[24];
    ctx.euclidLaneName(lane, name, sizeof(name));
    snprintf(val, sizeof(val), "%d note%s %s", l.noteCount, l.noteCount > 1 ? "s" : "",
             l.noteCount > 1 ? mc::seq::ARP_NAMES[static_cast<uint8_t>(l.arp)] : "");
    ctx.showPopup(name, val);
    ctx.padsDirty = ctx.statDirty = ctx.lcdDirty = true;
  }

  // Euclid encoders: 1 = lane (both views). Lane steps view (or a held lane): the lane's own
  // Steps/Pulses/Rotation/Vel/Gate/Prob/Arp. All-lanes view: global probability, accent, defaults.
  void applyEuclidEncoder(uint8_t enc, int val, bool isRel) {
    char vBuf[24];
    uint8_t li = ctx.euclidLaneIdx();
    if (enc == 0) {
      selectEuclidLane(static_cast<uint8_t>(ctx.turnIdx(li, val, isRel, 0, ctx.euclidLaneCount() - 1)));
      return;
    }
    auto pct = [&](uint8_t cur, int lo, int hi) {
      return static_cast<uint8_t>(isRel ? constrain(static_cast<int>(cur) + val * 5, lo, hi)
                                        : constrain(lo + (val * (hi - lo)) / 127, lo, hi));
    };
    auto vel = [&](uint8_t cur, int lo, int hi) {
      return static_cast<uint8_t>(isRel ? constrain(static_cast<int>(cur) + val * 2, lo, hi) : constrain(val, lo, hi));
    };
    mc::seq::EuclidGlobals& g = ctx.seq.euclidGlobals();

    if (ctx.euLanesView && ctx.heldPad < 0) {
      switch (enc) {
        case 1: g.prob = pct(g.prob, 0, 100); snprintf(vBuf, sizeof(vBuf), "%d%%", g.prob); ctx.showParamBar("Euclid Prob", vBuf, g.prob, 0, 100); break;
        case 2: g.accent = vel(g.accent, 0, 60); snprintf(vBuf, sizeof(vBuf), "+%d", g.accent); ctx.showParamBar("Accent", vBuf, g.accent, 0, 60); break;
        case 3: g.defSteps = static_cast<uint8_t>(ctx.turnIdx(g.defSteps, val, isRel, 1, 32)); snprintf(vBuf, sizeof(vBuf), "%d st", g.defSteps); ctx.showParamBar("New Lane Steps", vBuf, g.defSteps, 1, 32); break;
        case 4: g.defVel = vel(g.defVel, 1, 127); snprintf(vBuf, sizeof(vBuf), "%d", g.defVel); ctx.showParamBar("New Lane Vel", vBuf, g.defVel, 1, 127); break;
        case 5: g.defGate = pct(g.defGate, 5, 100); snprintf(vBuf, sizeof(vBuf), "%d%%", g.defGate); ctx.showParamBar("New Lane Gate", vBuf, g.defGate, 5, 100); break;
        case 6: g.defProb = pct(g.defProb, 0, 100); snprintf(vBuf, sizeof(vBuf), "%d%%", g.defProb); ctx.showParamBar("New Lane Prob", vBuf, g.defProb, 0, 100); break;
        case 7:
          g.defRate = static_cast<uint8_t>(ctx.turnIdx(g.defRate, val, isRel, 0, mc::seq::RATE_COUNT - 1));
          ctx.showPopup("New Lane Rate", mc::seq::RATE_NAMES[g.defRate]);
          break;
        default: return;
      }
      ctx.statDirty = ctx.lcdDirty = true;
      return;
    }

    if (ctx.euLanesView) ctx.heldPadUsedAsMod = true; // held lane + encoder = edit that lane
    mc::seq::EuclidLane& l = ctx.seq.euclidLane(ctx.activeTrack, li);
    l.touch(g);
    char title[24];
    snprintf(title, sizeof(title), "L%d ", li + 1);
    size_t tl = strlen(title);
    if (ctx.funcHeld && enc == 1) { // Func + Steps knob = step rate (how long one lane step is)
      ctx.funcComboUsed = true;
      l.rate = static_cast<uint8_t>(ctx.turnIdx(l.rate, val, isRel, 0, mc::seq::RATE_COUNT - 1));
      snprintf(title + tl, sizeof(title) - tl, "Rate");
      ctx.showPopup(title, mc::seq::RATE_NAMES[l.rate]);
      ctx.padsDirty = ctx.statDirty = ctx.lcdDirty = true;
      return;
    }
    switch (enc) {
      case 1:
        l.steps = static_cast<uint8_t>(ctx.turnIdx(l.steps, val, isRel, 1, 32));
        if (l.pulses > l.steps) l.pulses = l.steps;
        l.rotation %= l.steps;
        l.flips &= mc::seq::stepsMask(l.steps);
        snprintf(vBuf, sizeof(vBuf), "%d st", l.steps);
        snprintf(title + tl, sizeof(title) - tl, "Steps");
        ctx.showParamBar(title, vBuf, l.steps, 1, 32);
        break;
      case 2:
        l.pulses = static_cast<uint8_t>(ctx.turnIdx(l.pulses, val, isRel, 0, l.len()));
        snprintf(vBuf, sizeof(vBuf), "%d / %d", l.pulses, l.len());
        snprintf(title + tl, sizeof(title) - tl, "Pulses");
        ctx.showParamBar(title, vBuf, l.pulses, 0, l.len());
        break;
      case 3: {
        int n = l.len();
        l.rotation = static_cast<uint8_t>(isRel ? ((l.rotation + (val > 0 ? 1 : -1)) % n + n) % n : (val * n) / 128);
        snprintf(vBuf, sizeof(vBuf), "%d", l.rotation);
        snprintf(title + tl, sizeof(title) - tl, "Rotate");
        ctx.showParamBar(title, vBuf, l.rotation, 0, max(1, n - 1));
        break;
      }
      case 4: {
        bool drums = ctx.isDrumSeqTrack();
        int maxG = drums ? 400 : 800;
        int g = l.gate;
        if (!isRel) g = 5 + (val * (maxG - 5)) / 127;
        else if (val > 0) g += (g < 100) ? 5 : (drums ? 100 : 50);
        else g -= (g <= 100) ? 5 : (drums ? 100 : 50);
        l.gate = static_cast<uint16_t>(constrain(g, 5, maxG));
        formatEuclidGate(l, vBuf, sizeof(vBuf));
        snprintf(title + tl, sizeof(title) - tl, drums && l.gate > 100 ? "Ratchet" : (l.gate > 100 ? "Tie" : "Gate"));
        ctx.showParamBar(title, vBuf, l.gate, 5, maxG);
        break;
      }
      case 5:
        l.prob = pct(l.prob, 0, 100);
        snprintf(vBuf, sizeof(vBuf), "%d%%", l.prob);
        snprintf(title + tl, sizeof(title) - tl, "Prob");
        ctx.showParamBar(title, vBuf, l.prob, 0, 100);
        break;
      case 6: {
        l.mutate = static_cast<uint8_t>(isRel ? constrain(static_cast<int>(l.mutate) + val, 0, 100) : (val * 100) / 127);
        if (l.mutate == 0) l.mutateCycle(ctx.mutateRng); // snap back to the edited settings
        static const char* const TIERS[5] = {"constant", "rotation", "rot+prob", "rot+prob+puls", "all+steps"};
        int tier = l.mutate == 0 ? 0 : l.mutate < mc::seq::EuclidLane::MUT_PROB ? 1 : l.mutate < mc::seq::EuclidLane::MUT_PULSES ? 2
                 : l.mutate < mc::seq::EuclidLane::MUT_STEPS ? 3 : 4;
        snprintf(vBuf, sizeof(vBuf), "%d %s", l.mutate, TIERS[tier]);
        snprintf(title + tl, sizeof(title) - tl, "Mutate");
        ctx.showParamBar(title, vBuf, l.mutate, 0, 100);
        break;
      }
      case 7:
        if (ctx.isDrumSeqTrack()) {
          l.vel = vel(l.vel, 1, 127);
          snprintf(vBuf, sizeof(vBuf), "%d", l.vel);
          snprintf(title + tl, sizeof(title) - tl, "Velocity");
          ctx.showParamBar(title, vBuf, l.vel, 1, 127);
          break;
        }
        l.arp = static_cast<mc::seq::Arp>(ctx.turnIdx(static_cast<int>(l.arp), val, isRel, 0, static_cast<int>(mc::seq::Arp::COUNT) - 1));
        snprintf(title + tl, sizeof(title) - tl, "Play");
        ctx.showPopup(title, mc::seq::ARP_NAMES[static_cast<uint8_t>(l.arp)]);
        break;
      default: return;
    }
    ctx.padsDirty = ctx.statDirty = ctx.lcdDirty = true;
  }

  void formatEuclidGate(const mc::seq::EuclidLane& l, char* buf, size_t len) const {
    mc::seq::formatGate(l, ctx.isDrumSeqTrack(), buf, len);
  }

  // Drum lanes are shaded by kind (kick, snare, toms, hats, cymbals, percussion); melodic = track color.
  ux::Rgb euclidLaneColor(uint8_t lane) const {
    return ctx.isDrumSeqTrack() ? ux::drumLaneColor(lane) : ctx.trackColor(ctx.activeTrack);
  }

  uint8_t euclidLaneActivity(uint8_t lane, uint32_t nowMs) const {
    uint32_t t = ctx.seq.euclidLaneHitMs(ctx.activeTrack, lane);
    return t ? ux::activityLevel(110, nowMs - t) : 0;
  }

  // Euclid lane steps: hits in the track color (manual flips cyan, removed hits dim red),
  // first hit accented, playhead white; a muted lane is drawn in red.
  void renderEuclidSteps(ux::Rgb* px) {
    uint8_t li = ctx.euclidLaneIdx();
    mc::seq::EuclidLane l = ctx.seq.euclidLane(ctx.activeTrack, li);
    l.touch(ctx.seq.euclidGlobals());
    ux::Rgb base = l.muted ? ux::RED : euclidLaneColor(li);
    uint32_t hits = l.hits();
    uint8_t pos = ctx.seq.euclidLanePos(ctx.activeTrack, li);
    for (uint8_t i = 0; i < 16; ++i) {
      uint8_t s = ctx.stepIndex(i);
      if (s >= l.curLen()) { px[i] = ux::OFF; continue; }
      bool hit = (hits >> s) & 1U;
      bool flipped = (l.flips >> s) & 1U;
      ux::Rgb c = ux::dimmed(base);
      if (hit) c = flipped ? ux::Rgb{0x00, 0x60, 0x70} : (l.isFirstHit(s) ? base : ux::scaled(base, 60));
      else if (flipped) c = ux::scaled(ux::RED, 25);
      if (ctx.seq.isPlaying() && pos == s) c = hit ? ux::WHITE : ux::Rgb{0x30, 0x30, 0x30};
      px[i] = c;
    }
  }

  // All lanes: brightness = lane in use, flash = lane fires, white = selected, red = muted.
  // Drums: 16 lanes on 16 pads (pad i = drum pad i). Melodic: top = 8 lanes, bottom = lane mutes.
  void renderEuclidLanes(ux::Rgb* px, uint32_t nowMs) {
    bool drums = ctx.isDrumSeqTrack();
    uint8_t count = ctx.euclidLaneCount();
    uint8_t sel = ctx.euclidLaneIdx();
    for (uint8_t li = 0; li < count; ++li) {
      const mc::seq::EuclidLane& l = ctx.seq.euclidLane(ctx.activeTrack, li);
      ux::Rgb base = euclidLaneColor(li);
      bool live = l.used && l.hits() != 0 && (drums || l.noteCount > 0);
      bool isSel = (li == sel);
      ux::Rgb c = live ? ux::channelPad(base, isSel, euclidLaneActivity(li, nowMs))
                       : (isSel ? ux::scaled(base, 40) : ux::dimmed(base));
      if (l.muted) c = ux::scaled(ux::RED, isSel ? 110 : (live ? 60 : 20));
      if (ctx.heldPad == static_cast<int8_t>(li)) c = ux::WHITE;
      px[li] = c;
      if (!drums) px[8 + li] = l.muted ? ux::scaled(ux::RED, 90) : (live ? ux::Rgb{0x00, 0x30, 0x08} : ux::dimmed(ux::Rgb{0x00, 0x30, 0x08}));
    }
  }

private:
  Core& ctx;
};

}  // namespace brain
}  // namespace mc
