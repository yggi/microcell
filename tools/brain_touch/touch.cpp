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

  // the touch surface's notes: each finger's, with its height as a sound of the track
  {
    auto& b = r.brain;
    auto& tn = b.touch;
    auto& tape = golden::tape();
    uint32_t now = millis();
    s.selectTrack(0);
    seq.setBpm(125);  // 20 ms a tick
    const uint8_t route = seq.track(0).bus;
    seq.withLock([&]() { seq.track(0).bus = mc::brain::routes::ExtD; });  // bus D, where nothing else plays
    auto put = [&](const char* id, float v) { b.host.set(static_cast<uint16_t>(b.controlTable.indexOf(id)), v); };
    // what bus D was sent from `from` on: how many messages hold `what` ("90 3C 64": a note's)
    auto sent = [&](size_t from, const std::string& what) {
      int n = 0;
      for (size_t i = from; i < tape.size(); ++i) n += tape.at(i).find(" D.0 " + what) != std::string::npos;
      return n;
    };
    // `ms` go by, a millisecond at a time; the clock's ticks among them while it plays
    int toTick = 0;
    auto run = [&](int ms) {
      for (int i = 0; i < ms; ++i) {
        if (seq.isPlaying() && toTick-- == 0) b.masterClock.dispatchTick(), toTick = 19;
        tn.task(++now);
      }
    };
    run(30);

    size_t at = tape.size();
    tn.finger(0, 60, 80, false);
    check(sent(at, "B0 4A 50") == 1 && sent(at, "90 3C 64") == 1, "touch: a finger plays its note, its height the cutoff");
    check(s.keyHeld(60), "touch: the note lights as a key");
    tn.finger(1, 64, 90, false);
    at = tape.size();
    tn.finger(0, 62, 80, false);
    check(sent(at, "80 3C") == 1 && sent(at, "90 3E 64") == 1 && sent(at, "80 40") == 0, "touch: a finger slid on plays the next note, the other finger's stays");
    tn.finger(0, 64, 80, false);
    at = tape.size();
    tn.lift(1);
    check(sent(at, "80 40") == 0, "touch: a note two fingers hold stays with one of them");
    for (int i = 0; i < 10; ++i) tn.finger(0, 64, static_cast<uint8_t>(20 + i), false), run(2);
    check(sent(at, "B0 4A") <= 2, "touch: a height swept is sent every 20 ms at most");
    run(30);
    check(sent(at, "B0 4A 1D") == 1, "touch: and its last value is sent");
    at = tape.size();
    tn.lift(0);
    char own[12];
    std::snprintf(own, sizeof(own), "B0 4A %02X", seq.track(0).cutoff);
    check(sent(at, "80 40") == 1 && sent(at, own) == 1, "touch: let go, the note ends and the cutoff springs back");

    // the beat with the clock standing: a hit at once, then every 1/16 (6 ticks, 120 ms), each half as long
    put("touch.beat", 3);
    at = tape.size();
    tn.finger(0, 60, 64, false);
    run(2);
    check(sent(at, "90 3C 64") == 1, "beat: the first hit at the touch");
    run(70);
    check(sent(at, "80 3C") == 1, "beat: half a step long");
    run(410);
    check(sent(at, "90 3C 64") == 5, "beat: a hit every sixteenth");
    put("touch.hits", 4);
    at = tape.size();
    run(1920);
    check(sent(at, "90 3C 64") == 4, "beat: four hits of sixteen");
    put("touch.hits", 16);
    put("touch.length", 100);
    run(200);
    at = tape.size();
    tn.lift(0);
    check(sent(at, "80 3C") == 1, "beat: a lift ends a legato note");
    run(300);
    check(sent(at, "90 3C") == 0, "beat: and no more hits");
    put("touch.length", 50);

    // Hold: the notes stay, a new touch takes their place, Hold off ends them
    put("touch.beat", 0);
    put("touch.hold", 1);
    at = tape.size();
    tn.finger(0, 60, 64, false);
    tn.finger(1, 67, 64, false);
    tn.lift(0);
    tn.lift(1);
    uint8_t note = 0, y = 0;
    check(sent(at, "80") == 0 && tn.latched(1, note, y) && note == 67, "hold: lifted, both notes stay");
    tn.finger(2, 62, 64, false);
    check(sent(at, "80 3C") == 1 && sent(at, "80 43") == 1 && sent(at, "90 3E 64") == 1, "hold: the next touch takes their place");
    tn.lift(2);
    put("touch.hold", 0);
    check(sent(at, "80 3E") == 1, "hold: off, it ends");
    put("touch.hold", 1);
    tn.finger(0, 60, 64, false);
    tn.lift(0);
    at = tape.size();
    s.selectTrack(1);
    run(2);
    check(sent(at, "80 3C") == 1, "hold: another track chosen, it ends where it played");
    s.selectTrack(0);
    tn.finger(0, 60, 64, false);
    at = tape.size();
    put("play.panic", 1);
    check(sent(at, "80 3C") >= 1 && !tn.latched(0, note, y), "hold: panic ends it");
    tn.lift(0);
    put("touch.hold", 0);

    // recording: a hit goes into the step playing, with its cutoff
    s.touchTool(Surface::Tool::ClearPattern);
    put("touch.beat", 3);
    seq.start();
    toTick = 0;
    if (!seq.isRecording()) seq.toggleRecord();
    run(125);  // into step 2
    tn.finger(0, 64, 100, false);
    run(240);
    tn.lift(0);
    const auto& tr = seq.track(0);
    check(!tr.steps[1].active && tr.steps[2].active && tr.steps[3].active && !tr.steps[4].active, "record: the steps the finger's hits fell on");
    check(seq.stepHasNote(0, 2, 64) && tr.steps[2].cutLock == 100, "record: its note and its cutoff");
    seq.stop();
    s.touchTool(Surface::Tool::ClearPattern);
    put("touch.beat", 0);

    // an external track's macros; on the SAM2695 those messages choose its effects, so none
    put("touch.sound", 8);
    at = tape.size();
    tn.finger(0, 60, 77, false);
    check(sent(at, "B0 50 4D") == 1, "macro 1 on an external track");
    tn.lift(0);
    seq.withLock([&]() { seq.track(0).bus = route; });
    at = tape.size();
    tn.finger(0, 60, 77, false);
    tn.lift(0);
    int macros = 0;
    for (size_t i = at; i < tape.size(); ++i) macros += tape.at(i).find("B0 50") != std::string::npos;
    check(route != mc::brain::routes::Sam || macros == 0, "and none on the SAM2695");
    put("touch.sound", 1);

    // the range is what fits the scale
    put("touch.range", 3);
    put("keys.scale", 0);
    check(tn.get(mc::brain::N_TOUCH_RANGE) == 1, "range: one octave chromatic");
    put("keys.scale", 5);
    check(tn.get(mc::brain::N_TOUCH_RANGE) == 3, "range: three pentatonic");
    put("keys.scale", 1);
    const auto cols = mc::keys::scaleColumns(3, 48, mc::ScaleType::Major, 2);
    check(cols.count == 15 && cols.notes[0] == 48 && cols.notes[1] == 50 && cols.notes[14] == 72, "columns: C major, C3 to C5");
    const auto top = mc::keys::scaleColumns(7, 59, mc::ScaleType::Major, 3);
    check(top.count > 1 && top.notes[top.count - 1] <= 127, "columns: none past the last note");
  }

  if (failures) return 1;
  std::printf("touch: every check passed\n");
  return 0;
}
