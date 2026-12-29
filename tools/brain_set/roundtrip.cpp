// A set taken from one brain, written, read and given to a fresh brain, then taken again: the same set,
// byte for byte (microcell/brain/set_io.h). The brain runs natively on companion_golden's stubs.
#include <cstdio>
#include <microcell/log.h>
#include <microcell/storage.h>
#include <microcell/usb_midi_host.h>
#include <microcell/brain/set_io.h>
#include "controls.h"
#include "tape.h"

namespace {

struct Rig {
  mc::Storage storage{"fifth.brain"};
  mc::UsbMidiHost usbMidi;
  golden::TapePort busA{"A"}, busB{"B"}, busC{"C"}, busD{"D"};
  mc::brain::Brain brain{storage, busA, busB, busC, usbMidi, fifth::FIFTH, &busD};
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

  Set taken;
  takeSet(a.brain, "fifth", "test", "round trip", "2026-12-15T06:00:00", taken);
  const std::string first = writeSet(taken);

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
  return 0;
}
