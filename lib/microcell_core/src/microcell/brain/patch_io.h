#pragma once
// A patch (patch.h) taken from one of the brain's tracks and given to one, in the brain's own task, as
// set_io.h does a set: giving sends what each control's set sends (host.h). tools/brain_set proves a
// patch given back is the patch taken.
#include <microcell/brain/brain.h>
#include "patch.h"

namespace mc {
namespace brain {

inline PatchFor patchForTrack(const Track& t) {
  if (t.bus == routes::Cells) return PatchFor::Cells;
  if (t.bus == routes::Chip) return PatchFor::Chip;
  if (t.bus != routes::Sam && t.bus != routes::SamAndExt) return PatchFor::External;
  return t.midiCh == 10 ? PatchFor::SamDrums : PatchFor::Sam;
}

// The control of a patch's value on track `t`, -1 for none.
inline int patchControl(const Brain& b, uint8_t t, uint8_t param) {
  const uint8_t at = PATCH_PARAMS[param].track;
  if (at >= PATCH_KNOB) return b.controlTable.indexOfNrpn(static_cast<uint16_t>(TRACK_KNOB_NRPN_BASE + t * TRACK_KNOB_NRPN_STRIDE + at - PATCH_KNOB));
  return b.controlTable.indexOfNrpn(static_cast<uint16_t>(TRACK_NRPN_BASE + t * TRACK_NRPN_STRIDE + PATCH_PARAMS[param].track));
}

inline void takePatch(Brain& b, uint8_t t, std::string name, Patch& p) {
  p = Patch{};
  p.name = name;
  p.what = patchForTrack(b.sequencer.track(t));
  for (uint8_t i = 0; i < PATCH_PARAM_COUNT; ++i) {
    const int c = patchControl(b, t, i);
    if (c >= 0 && patchHolds(p.what, i)) p.values[i] = static_cast<int16_t>(b.host.get(static_cast<uint16_t>(c)));
  }
}

// The patch on track `t` from now on, every value it says sent; its mix and its pattern stay. False,
// and nothing sent, where the track is played by something else than the patch is for.
inline bool givePatch(Brain& b, uint8_t t, const Patch& p) {
  if (p.what != patchForTrack(b.sequencer.track(t))) return false;
  for (uint8_t i = 0; i < PATCH_PARAM_COUNT; ++i) {
    const int c = patchControl(b, t, i);
    if (c >= 0 && p.values[i] >= 0 && patchHolds(p.what, i)) b.host.set(static_cast<uint16_t>(c), p.values[i]);
  }
  b.surface.notifyExternalConfigChanged();
  return true;
}

// Track `t` was just put on another of the SAM2695's instruments: the rest of its sound becomes that
// one's default, only what differs sent (an encoder passes many programs). The bank chosen stays.
inline void giveDefault(Brain& b, uint8_t t) {
  const Track& tr = b.sequencer.track(t);
  const PatchFor what = patchForTrack(tr);
  if (what == PatchFor::External || what == PatchFor::Cells) return;  // (a cells instrument writes its own knobs back)
  if (what == PatchFor::Chip) {  // a preset's own sound: every tone where it leaves the preset as it is
    for (uint8_t i = 0; i < PATCH_PARAM_COUNT; ++i) {
      if (i == PATCH_BANK || i == PATCH_PROGRAM || !patchHolds(what, i)) continue;
      const int c = patchControl(b, t, i);
      if (c >= 0 && b.host.get(static_cast<uint16_t>(c)) != PATCH_PARAMS[i].neutral) b.host.set(static_cast<uint16_t>(c), PATCH_PARAMS[i].neutral);
    }
    return;
  }
  const Patch d = defaultPatch(tr.program, what == PatchFor::SamDrums);
  for (uint8_t i = 0; i < PATCH_PARAM_COUNT; ++i) {
    if (i == PATCH_BANK || i == PATCH_PROGRAM || d.values[i] < 0) continue;
    const int c = patchControl(b, t, i);
    if (c >= 0 && b.host.get(static_cast<uint16_t>(c)) != d.values[i]) b.host.set(static_cast<uint16_t>(c), d.values[i]);
  }
}

// From now on a program chosen on the controller brings its default. A program set from the
// configuration port, by a set or by a patch is that number alone: what sent it says the rest.
inline void programsBringDefaults(Brain& b) {
  b.surface.onProgramChosen([](void* self, uint8_t t) { giveDefault(*static_cast<Brain*>(self), t); }, &b);
}

// A control set by a finger on the device's own screen: as host.set, a program with its default.
inline void setByHand(Brain& b, uint16_t index, float value) {
  const float was = b.host.get(index);
  b.host.set(index, value);
  if (index >= b.controlTable.size()) return;
  const int n = static_cast<int>(b.controlTable.at(index).nrpn) - TRACK_NRPN_BASE;
  if (n < 0 || n >= Sequencer::NUM_TRACKS * TRACK_NRPN_STRIDE || n % TRACK_NRPN_STRIDE != TP_PROGRAM) return;
  if (b.host.get(index) != was) giveDefault(b, static_cast<uint8_t>(n / TRACK_NRPN_STRIDE));
}

}  // namespace brain
}  // namespace mc
