// A set taken from one brain, written, read and given to a fresh brain, then taken again: the same set,
// byte for byte (microcell/brain/set_io.h). The brain runs natively on companion_golden's stubs.
#include <cstdio>
#include <microcell/log.h>
#include <microcell/storage.h>
#include <microcell/usb_midi_host.h>
#include <microcell/brain/patch_io.h>
#include <microcell/brain/set_io.h>
#include "controls.h"
#include "tape.h"

namespace {

struct Rig {
  mc::Storage storage{"fifth.brain"};
  mc::UsbMidiHost usbMidi;
  golden::TapePort busA{"A"}, busB{"B"}, busC{"C"}, busD{"D"}, busE{"E"}, busF{"F"};
  mc::brain::Brain brain{storage, busA, busB, busC, usbMidi, fifth::FIFTH, &busD, &busE, &busF};
  Rig() {
    brain.wire();
    brain.start();
  }
  void set(const char* id, float v) { brain.host.set(static_cast<uint16_t>(brain.controlTable.indexOf(id)), v); }
};

int fail(const char* why) {
  std::printf("FAIL: %s\n", why);
  return 1;
}

}  // namespace

int main() {
  using namespace mc::brain;
  static Rig a;
  a.set("clock.bpm", 97);
  a.set("clock.swing", 61);
  a.set("t2.length", 12);
  a.set("t3.volume", 80);
  a.set("t5.route", 2);
  a.set("t8.route", 4);  // bus D
  a.set("sam.reverb_type", 6);
  a.set("l6.ch4.level", 33);
  a.set("t1.glide", 30);
  a.set("t2.prob_bias", -20);
  a.set("t4.vib_depth", 90);
  auto& seq = a.brain.sequencer;
  for (uint8_t s : {0, 3, 6, 9}) seq.toggleStep(1, s);
  seq.addStepNote(1, 3, 67, 88);
  seq.setStepTie(1, 6, 8);
  seq.toggleStep(0, 20);  // past the length: the track grows to 32
  seq.withLock([&] {
    auto& l = seq.track(3).euclid.lanes[5];
    l.used = true;
    l.steps = 7;
    l.pulses = 3;
    l.flips = 0x11;
  });

  a.set("touch.bars", 1);
  a.brain.surface.selectTrack(2);
  Touch::Point drawn[100];
  for (uint8_t i = 20; i < 90; ++i) drawn[i] = {i, static_cast<uint8_t>(127 - i)};
  a.brain.touch.giveMotion(drawn, 100, 0x05, 0x02, 3);

  Set taken;
  takeSet(a.brain, "fifth", "test", "round trip", "2026-12-15T06:00:00", taken);
  const std::string first = writeSet(taken);
  if (taken.motion.path.size() != 4 * 192 || first.find("\"motion\":{\"path\":\"ffff") == std::string::npos) return fail("the motion is not in the set");

  Set read;
  std::string err;
  if (!readSet(first, read, err)) return fail(err.c_str());
  static Rig b;
  giveSet(b.brain, read);
  Set again;
  takeSet(b.brain, "fifth", "test", "round trip", "2026-12-15T06:00:00", again);
  const std::string second = writeSet(again);
  if (first != second) {
    std::printf("--- taken\n%s--- given back\n%s", first.c_str(), second.c_str());
    return fail("the set given back differs");
  }
  if (b.brain.surface.activeTrackIdx() != 2) return fail("a motion's notes are on the track they were played on");
  if (b.brain.sequencer.track(1).length != 12) return fail("length");
  if (b.brain.sequencer.track(1).probBias != -20) return fail("probability bias (signed)");
  if (!b.brain.sequencer.track(0).glideOn || b.brain.sequencer.track(0).glideTime != 30) return fail("glide");
  if (b.brain.sequencer.track(3).vibDepth != 90) return fail("vibrato depth");
  if (b.brain.sequencer.track(0).length != 16 && b.brain.sequencer.track(0).length != 32) return fail("track 1 length");
  size_t steps = 0;
  for (const auto& t : again.tracks) steps += t.steps.size();
  std::printf("identical: %zu controls, %zu steps, %zu bytes\n", again.controls.size(), steps, second.size());

  // a pattern: track 2's taken, written, read and given to track 6 of the other brain, taken again
  Pattern pa;
  takePattern(a.brain, 1, "two", pa);
  const std::string pText = writePattern(pa);
  Pattern pRead;
  if (!readPattern(pText, pRead, err)) return fail(err.c_str());
  givePattern(b.brain, 5, pRead);
  Pattern pAgain;
  takePattern(b.brain, 5, "two", pAgain);
  pAgain.drums = pa.drums;  // a track's own: track 6 is no drum track either
  if (writePattern(pAgain) != pText) {
    std::printf("--- taken\n%s--- given back\n%s", pText.c_str(), writePattern(pAgain).c_str());
    return fail("the pattern given back differs");
  }
  if (b.brain.sequencer.track(5).length != 12) return fail("the pattern's length");
  // the presets: each written and read the same, each played into a track as written
  for (const auto& preset : presetPatterns()) {
    Pattern r;
    if (!readPattern(writePattern(preset), r, err) || writePattern(r) != writePattern(preset)) return fail(preset.name.c_str());
    givePattern(b.brain, 6, preset);
    Pattern back;
    takePattern(b.brain, 6, preset.name, back);
    back.drums = preset.drums;
    if (writePattern(back) != writePattern(preset)) {
      std::printf("--- preset\n%s--- played\n%s", writePattern(preset).c_str(), writePattern(back).c_str());
      return fail(preset.name.c_str());
    }
  }
  std::printf("patterns: one round trip, %zu presets\n", presetPatterns().size());

  // a patch: track 1's sound taken, written, read and given to track 2 of the other brain, which keeps its mix
  a.set("t1.program", 38);
  a.set("t1.cutoff", 41);
  a.set("t1.reverb", 90);
  a.set("t1.volume", 30);
  b.set("t2.volume", 77);
  b.set("t2.pan", 12);
  Patch pt, ptRead, ptAgain;
  takePatch(a.brain, 0, "dub", pt);
  if (!readPatch(writePatch(pt), ptRead, err)) return fail(err.c_str());
  if (!givePatch(b.brain, 1, ptRead)) return fail("a SAM patch refused by a SAM track");
  takePatch(b.brain, 1, "dub", ptAgain);
  if (writePatch(ptAgain) != writePatch(pt)) return fail("the patch given back differs");
  const auto& t2 = b.brain.sequencer.track(1);
  if (t2.program != 38 || t2.cutoff != 41 || t2.reverb != 90 || t2.glideTime != 30) return fail("the patch's values");
  if (t2.volume != 77 || t2.pan != 12) return fail("a patch leaves the mix");
  const size_t sent = golden::tape().size();
  if (givePatch(b.brain, 3, ptRead) || givePatch(b.brain, 5, ptRead) || golden::tape().size() != sent)
    return fail("a SAM patch on the drums or on external gear");

  // a cells patch: its instrument named, its knobs by their place, given to another track on the Cells route
  a.set("t3.route", 5);
  a.set("t3.program", 14);
  a.set("t3.k1", 80);
  a.set("t3.k8", 3);
  a.set("t3.cutoff", 9);  // (a cells instrument's sound has no cutoff: no patch of it holds one)
  b.set("t4.route", 5);
  Patch pc, pcRead, pcAgain;
  takePatch(a.brain, 2, "glass", pc);
  pc.instrument = "electric_piano";  // (fifth names it: brain_mode.h)
  if (pc.what != PatchFor::Cells) return fail("a track on the Cells route takes a cells patch");
  if (!readPatch(writePatch(pc), pcRead, err)) return fail(err.c_str());
  if (pcRead.instrument != "electric_piano") return fail("a cells patch names its instrument");
  if (writePatch(pc).find("cutoff") != std::string::npos) return fail("a cells patch holds a cutoff");
  if (!givePatch(b.brain, 3, pcRead)) return fail("a cells patch refused by a cells track");
  takePatch(b.brain, 3, "glass", pcAgain);
  pcAgain.instrument = pc.instrument;
  if (writePatch(pcAgain) != writePatch(pc)) return fail("the cells patch given back differs");
  if (givePatch(b.brain, 1, pcRead)) return fail("a cells patch on a SAM track");

  // fifth takes each into the one that carries its name (and a set its time): they stay
  Set own;
  own.name = "mine", own.saved = "2026-12-31T00:00:00";
  takeSet(b.brain, "fifth", "test", own.name, own.saved, own);
  if (own.name != "mine" || own.saved.empty()) return fail("a set taken over itself loses its name or time");
  Pattern ownPattern;
  ownPattern.name = "mine";
  takePattern(b.brain, 1, ownPattern.name, ownPattern);
  ptAgain.name = "mine";
  takePatch(b.brain, 1, ptAgain.name, ptAgain);
  if (ownPattern.name != "mine" || ptAgain.name != "mine") return fail("a pattern or patch taken over itself loses its name");

  // a program set by number is that alone; one chosen by hand, on the screen or the controller, brings its default
  auto& tr = b.brain.sequencer.track(1);
  b.set("t2.program", 4);
  if (tr.cutoff != 41) return fail("a program set by number moved the cutoff");
  const auto program = static_cast<uint16_t>(b.brain.controlTable.indexOf("t2.program"));
  setByHand(b.brain, program, 4);
  if (tr.cutoff != 41) return fail("the same program chosen again keeps the sound");
  setByHand(b.brain, program, 89);
  if (tr.program != 89 || tr.cutoff != 64 || tr.reverb != 72 || tr.chorus != 40 || tr.glideOn || tr.volume != 77) return fail("a pad's default, by the screen");
  b.set("t2.cutoff", 20);
  b.brain.surface.selectTrack(1);
  b.brain.surface.touchTurn(ux::Bank::Sound, 0, 1);
  if (tr.program == 89 || tr.cutoff != 20) return fail("a controller's program without programsBringDefaults");
  programsBringDefaults(b.brain);
  b.brain.surface.touchTurn(ux::Bank::Sound, 0, 1);
  if (tr.cutoff != 64) return fail("a program turned on the controller brings its default");
  Set kept;
  b.set("t2.cutoff", 20);
  takeSet(b.brain, "fifth", "test", "", "", kept);
  b.set("t2.program", 3);
  giveSet(b.brain, kept);
  if (tr.cutoff != 20) return fail("a set keeps its own tone");
  // the macros are external gear's: on the SAM2695 their CCs choose the reverb's and the chorus's type
  const auto sentTo = [](const char* port, const char* cc, size_t from) {
    int n = 0;
    for (size_t i = from; i < golden::tape().size(); ++i) {
      const auto& l = golden::tape().at(i);
      n += l.find(port) != std::string::npos && l.find(cc) != std::string::npos;
    }
    return n;
  };
  size_t from = golden::tape().size();
  giveSet(b.brain, kept);
  if (sentTo(" A.", " 50 ", from) != 1 || sentTo(" A.", " 51 ", from) != 1) return fail("a set sends the SAM a reverb or chorus type besides its own");
  b.set("t1.route", 3);
  from = golden::tape().size();
  b.set("t1.macro1", 9);
  b.set("t5.macro2", 9);
  if (sentTo(" A.", " 50 09", from) || sentTo(" C.", " 50 09", from) != 1 || sentTo(" C.", " 51 09", from) != 1)
    return fail("a macro reaches bus C, on A+C as on EXT, and never the SAM");

  std::printf("patches: one round trip, the defaults by hand alone\n");
  return 0;
}
