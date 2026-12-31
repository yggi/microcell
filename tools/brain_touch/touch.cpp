// fifth's touches as the brain takes them (mc::brain::Surface's touch calls), on the computer:
// a step, a drum lane's step, a step's lock, the tools, the Euclid encoders in either view and the
// lane rate, a flip, a mute. Built and run by tools/brain_touch/run.sh, with the golden test's stubs.
#include <cstdio>
#include <microcell/log.h>
#include <microcell/storage.h>
#include <microcell/usb_midi_host.h>
#include <microcell/brain/brain.h>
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
};

int failures = 0;
void check(bool ok, const char* what) {
  if (!ok) {
    std::printf("FAIL: %s\n", what);
    ++failures;
  }
}

}  // namespace

int main() {
  using mc::brain::Surface;
  using mc::brain::ux::Bank;
  static Rig r;
  auto& s = r.brain.surface;
  auto& seq = r.brain.sequencer;

  // bus D, fifth's fourth port: offered as a route, played alone, the clock on it
  {
    const auto& b = r.brain;
    const int route = b.controlTable.indexOf("t8.route");
    check(b.controlTable.at(static_cast<uint16_t>(route)).hi == mc::brain::routes::ExtD, "bus D is among the routes");
    r.brain.host.set(static_cast<uint16_t>(route), mc::brain::routes::ExtD);
    check(seq.track(7).bus == mc::brain::routes::ExtD, "a track on bus D");
    const size_t at = golden::tape().size();
    r.brain.voices.noteOn(seq.track(7).bus, 5, 60, 100);
    check(golden::tape().size() == at + 1 && golden::tape().last().find(" D.0 94 3C 64") != std::string::npos, "a note on bus D, and nowhere else");
    r.brain.voices.noteOff(seq.track(7).bus, 5, 60);
    const size_t clk = golden::tape().size();
    r.brain.midiClockOut.onClockTick(0);
    int ticks = 0;
    for (size_t i = clk; i < golden::tape().size(); ++i) ticks += golden::tape().at(i).find(" D.0 F8") != std::string::npos;
    check(ticks == 1, "the clock on bus D");
  }

  // a melodic track: a tap switches a step, a lock turns it on with the track's note
  s.selectTrack(0);
  s.touchStep(2);
  check(seq.track(0).steps[2].active, "tap switches a step on");
  s.touchStepLock(5, 0, 3);  // three detents, a semitone each
  check(seq.track(0).steps[5].active && seq.track(0).steps[5].pitchOff == 3, "a pitch lock on a rest makes a step");
  s.touchStepLock(5, 7, 1);
  check(seq.track(0).steps[5].ratchet == 2, "ratchet");
  s.touchClearStep(5, false);
  check(seq.track(0).steps[5].active && !seq.track(0).steps[5].hasLocks(), "clear locks keeps the step");
  s.touchClearStep(5, true);
  check(!seq.track(0).steps[5].active, "clear step");
  s.touchTool(Surface::Tool::RotateRight);
  check(seq.track(0).steps[3].active && !seq.track(0).steps[2].active, "rotate right");
  s.touchTool(Surface::Tool::ClearPattern);
  check(!seq.track(0).steps[3].active, "clear pattern");

  // a step's notes dragged up and down; its gate dragged past legato into a tie over the rests after
  // it, up to the next step that plays
  s.touchStep(0);
  s.touchStep(4);
  const int16_t note = seq.stepFirstNote(0, 0);
  s.touchStepNote(0, 3);
  check(seq.stepFirstNote(0, 0) == note + 3, "a step's note moved up three semitones");
  s.touchStepNote(0, -5);
  check(seq.stepFirstNote(0, 0) == note - 2, "and down five");
  s.touchStepLock(0, 2, 30);  // far past legato
  check(seq.track(0).steps[0].tieSteps == 4, "a tie holds over the rests, up to the next step");
  check(seq.isStepInTieTail(0, 3) && !seq.isStepInTieTail(0, 4), "the rests it holds over");
  s.touchStepLock(4, 2, 40);
  check(seq.track(0).steps[4].tieSteps == seq.track(0).length - 4, "a tie ends with the pattern");
  s.touchStepLock(0, 2, -1);
  check(seq.track(0).steps[0].tieSteps == 3, "a tie shortened a step");
  s.touchTool(Surface::Tool::ClearPattern);

  // the Steps bank's encoders: length (2)
  const uint8_t len = seq.track(0).length;
  s.touchTurn(Bank::Steps, 2, -1);
  check(seq.track(0).length == len - 1, "steps bank: length");

  // note-edit: while a step is being edited the keys toggle its notes (its pitch offset taken off),
  // sounding them, and count what they toggled; let go, they play again
  s.touchStep(6);
  const int16_t first = seq.stepFirstNote(0, 6);
  s.touchStepLock(6, 0, 2);  // the step sounds two semitones up
  s.setEditStep(6);
  s.onLk4KeybedMsg(mc::MidiMsg::noteOn(1, 64, 90));
  s.onLk4KeybedMsg(mc::MidiMsg::noteOff(1, 64));
  check(seq.stepHasNote(0, 6, 62) && seq.stepNoteCount(0, 6) == 2, "note-edit: a key adds its note, the offset taken off");
  s.onLk4KeybedMsg(mc::MidiMsg::noteOn(1, first + 2, 90));
  s.onLk4KeybedMsg(mc::MidiMsg::noteOff(1, first + 2));
  check(!seq.stepHasNote(0, 6, static_cast<uint8_t>(first)) && seq.stepNoteCount(0, 6) == 1, "note-edit: the note it plays again takes it off");
  check(s.editToggleCount() == 2, "note-edit: two toggles counted");
  s.onLk4KeybedMsg(mc::MidiMsg::noteOn(10, 36, 90));
  s.onLk4KeybedMsg(mc::MidiMsg::noteOff(10, 36));
  check(!seq.stepHasNote(0, 6, 36) && s.editToggleCount() == 2, "note-edit: a drum pad on a melodic track toggles nothing");
  s.setEditStep(-1);
  s.onLk4KeybedMsg(mc::MidiMsg::noteOn(1, 70, 90));
  s.onLk4KeybedMsg(mc::MidiMsg::noteOff(1, 70));
  check(!seq.stepHasNote(0, 6, 68) && seq.stepNoteCount(0, 6) == 1 && s.editToggleCount() == 0, "note-edit: let go, the keys play");
  s.touchTool(Surface::Tool::ClearPattern);

  // a drum track: a tap writes the chosen lane's note
  s.selectTrack(3);
  check(s.isDrumSeqTrack(), "track 4 plays drums");
  s.touchDrumLane(10);
  check(s.selectedDrumPadIdx() == 10, "drum lane chosen");
  s.touchStep(0);
  check(seq.stepHasNote(3, 0, s.selectedDrumNote()), "a tap writes the lane's note");
  s.touchDrumLane(8);
  s.touchStep(0);
  check(seq.stepHasNote(3, 0, s.selectedDrumNote()) && seq.stepNoteCount(3, 0) == 2, "a second lane on the same step");
  s.touchTool(Surface::Tool::ClearLane);
  check(!seq.stepHasNote(3, 0, s.selectedDrumNote()), "clear lane");
  s.setEditStep(2);  // a drum step edited: the pads toggle their drums on it
  s.onLk4KeybedMsg(mc::MidiMsg::noteOn(10, 38, 90));
  s.onLk4KeybedMsg(mc::MidiMsg::noteOff(10, 38));
  check(seq.stepHasNote(3, 2, 38), "note-edit: a drum pad toggles its drum on a drum step");
  s.setEditStep(-1);
  // the drum step off as a whole keeps its drums; a tap with one of them chosen brings all back
  s.onLk4KeybedMsg(mc::MidiMsg::noteOff(10, 38));
  s.touchDrumLane(8);
  s.touchStep(2);
  s.touchStepOn(2, false);
  check(!seq.track(3).steps[2].active && seq.stepNoteCount(3, 2) == 2, "a drum step off keeps its drums");
  s.touchStep(2);
  check(seq.stepHasNote(3, 2, 38) && seq.stepHasNote(3, 2, s.selectedDrumNote()), "a tap on it off brings its drums back");

  // a melodic step off keeps its notes, tie and locks; what is edited meanwhile leaves it off
  s.selectTrack(0);
  s.touchStep(4);
  const uint8_t kept = static_cast<uint8_t>(seq.stepFirstNote(0, 4));
  seq.addStepNote(0, 4, 72, 90);
  seq.track(0).steps[4].tieSteps = 4;
  s.touchStep(4);
  check(!seq.track(0).steps[4].active && seq.stepNoteCount(0, 4) == 2, "a step off keeps its notes");
  s.touchStepLock(4, 1, -3);
  check(!seq.track(0).steps[4].active && seq.track(0).steps[4].vel != 100, "a lock set on a step off leaves it off");
  s.setEditStep(4);
  s.onLk4KeybedMsg(mc::MidiMsg::noteOn(1, 72, 90));
  s.onLk4KeybedMsg(mc::MidiMsg::noteOff(1, 72));
  check(!seq.track(0).steps[4].active && seq.stepNoteCount(0, 4) == 1, "a note taken from a step off leaves it off");
  s.touchStep(6);
  s.touchStepOn(4, true);
  check(seq.stepHasNote(0, 4, kept) && seq.track(0).steps[4].tieSteps == 2, "on again it is as it was, its tie up to the next step");
  s.touchStepOn(4, false);
  s.onLk4KeybedMsg(mc::MidiMsg::noteOn(1, 67, 90));
  s.onLk4KeybedMsg(mc::MidiMsg::noteOff(1, 67));
  check(seq.stepHasNote(0, 4, kept) && seq.stepHasNote(0, 4, 67), "a note added switches it on, the others kept");
  s.setEditStep(-1);
  s.touchTool(Surface::Tool::ClearPattern);
  s.selectTrack(3);

  // Euclid: the chosen lane's pulses, the lanes view's accent, the lane's rate; the view as it was
  s.touchEuclidLane(9);
  check(s.euclidLaneIdx() == 9, "euclid lane chosen");
  const bool view = s.euclidLanesView();
  s.touchTurn(Bank::Euclid, 2, 3, false);
  check(seq.euclidLane(3, 9).pulses == 3, "euclid pulses");
  const uint8_t accent = seq.euclidGlobals().accent;
  s.touchTurn(Bank::Euclid, 2, 1, true);
  check(seq.euclidGlobals().accent != accent, "lanes view: accent");
  check(seq.euclidLane(3, 9).pulses == 3, "lanes view leaves the lane");
  const uint8_t rate = seq.euclidLane(3, 9).rate;
  s.touchTurn(Bank::Euclid, 1, 1, false, true);
  check(seq.euclidLane(3, 9).rate != rate, "lane rate");
  check(seq.euclidLane(3, 9).len() == 16, "rate leaves the steps");
  check(s.euclidLanesView() == view, "the controller's view unchanged");
  s.touchEuclidFlip(1);
  check(seq.euclidLane(3, 9).flips == 0x2, "flip");
  s.touchEuclidMute(9);
  check(seq.euclidLane(3, 9).muted, "mute");
  s.touchTool(Surface::Tool::EuclidClearLane);
  check(seq.euclidLane(3, 9).pulses == 0 && !seq.euclidLane(3, 9).muted, "euclid clear lane");

  // what the screen shows of the banks
  char out[8][6];
  s.bankValues(Bank::Euclid, out, false);
  check(std::string(out[0]) == "10", "euclid values: the lane");
  s.bankValues(Bank::Steps, out);
  check(std::string(out[2]) == std::to_string(seq.track(3).length), "steps values: the length");

  if (failures) return 1;
  std::printf("touch: every check passed\n");
  return 0;
}
