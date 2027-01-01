// fifth's touches as the brain takes them (mc::brain::Surface's touch calls), on the computer:
// a step, a drum lane's step, a step's lock, the tools, the Euclid encoders in either view and the
// lane rate, a flip, a mute. Built and run by tools/brain_touch/run.sh, with the golden test's stubs.
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>
#include <microcell/log.h>
#include <microcell/storage.h>
#include <microcell/usb_midi_host.h>
#include <microcell/brain/brain.h>
#include <microcell/brain/touch_presets.h>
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
    check(b.controlTable.at(static_cast<uint16_t>(route)).hi == mc::brain::routes::Chip, "bus D, the Cells and the Chip route are among the routes");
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

  // the Cells route, fifth's own instruments: a track's notes on port E alone, and no clock there
  {
    const int route = r.brain.controlTable.indexOf("t7.route");
    r.brain.host.set(static_cast<uint16_t>(route), mc::brain::routes::Cells);
    check(seq.track(6).bus == mc::brain::routes::Cells, "a track on the Cells route");
    const size_t at = golden::tape().size();
    r.brain.voices.noteOn(seq.track(6).bus, 3, 60, 100);
    check(golden::tape().size() == at + 1 && golden::tape().last().find(" E.0 92 3C 64") != std::string::npos, "a note on port E, and nowhere else");
    r.brain.voices.noteOff(seq.track(6).bus, 3, 60);
    const size_t clk = golden::tape().size();
    r.brain.midiClockOut.onClockTick(0);
    bool onE = false;
    for (size_t i = clk; i < golden::tape().size(); ++i) onE = onE || golden::tape().at(i).find(" E.") != std::string::npos;
    check(!onE, "no clock on port E");
    // its knobs: a turn is CC 70 + k on the track's channel there; the GM sound controllers go nowhere near them
    const int knob3 = r.brain.controlTable.indexOf("t7.k3");
    check(knob3 >= 0, "a track's knobs among the controls");
    const size_t k0 = golden::tape().size();
    r.brain.host.set(static_cast<uint16_t>(knob3), 99);
    check(golden::tape().size() == k0 + 1 && golden::tape().last().find(" E.0 B") != std::string::npos && golden::tape().last().find(" 48 63") != std::string::npos, "a knob turned: CC 72 on port E");
    check(r.brain.host.get(static_cast<uint16_t>(knob3)) == 99, "a knob keeps where it was turned");
    const size_t c0 = golden::tape().size();
    r.brain.host.set(static_cast<uint16_t>(r.brain.controlTable.indexOf("t7.cutoff")), 20);
    bool toneOnE = false;
    for (size_t i = c0; i < golden::tape().size(); ++i) toneOnE = toneOnE || golden::tape().at(i).find(" E.") != std::string::npos;
    check(!toneOnE, "no GM sound controller on port E");
    r.brain.host.knobHeard(6, 2, 40);
    check(r.brain.host.get(static_cast<uint16_t>(knob3)) == 40, "a knob as its instrument has it, once built");
  }

  // the Chip route, fifth's chip: a track's notes on port F alone, and no clock there
  {
    const int route = r.brain.controlTable.indexOf("t6.route");
    r.brain.host.set(static_cast<uint16_t>(route), mc::brain::routes::Chip);
    check(seq.track(5).bus == mc::brain::routes::Chip, "a track on the Chip route");
    const size_t at = golden::tape().size();
    r.brain.voices.noteOn(seq.track(5).bus, 10, 36, 100);
    check(golden::tape().size() == at + 1 && golden::tape().last().find(" F.0 99 24 64") != std::string::npos, "a hit on port F, and nowhere else");
    r.brain.voices.noteOff(seq.track(5).bus, 10, 36);
    const size_t clk = golden::tape().size();
    r.brain.midiClockOut.onClockTick(0);
    bool onF = false;
    for (size_t i = clk; i < golden::tape().size(); ++i) onF = onF || golden::tape().at(i).find(" F.") != std::string::npos;
    check(!onF, "no clock on port F");
    // the chip's sound moves by the Tone page's own controls, as the SAM's does
    const size_t c0 = golden::tape().size();
    r.brain.host.set(static_cast<uint16_t>(r.brain.controlTable.indexOf("t6.cutoff")), 20);
    check(golden::tape().size() == c0 + 1 && golden::tape().last().find(" F.0 B") != std::string::npos && golden::tape().last().find(" 4A 14") != std::string::npos, "cutoff on the Chip route: CC 74 on port F");
    const int knob1 = r.brain.controlTable.indexOf("t6.k1");
    const size_t k0 = golden::tape().size();
    r.brain.host.set(static_cast<uint16_t>(knob1), 10);
    check(golden::tape().size() == k0, "a knob on a track that plays no cells instrument sends nothing");
  }

  // a track says what plays it: moved to another route it is named after that one, the others on its old one again
  {
    check(std::string(seq.track(7).label) == "EXT D 1" && std::string(seq.track(6).label) == "CELLS 1" && std::string(seq.track(5).label) == "CHIP 1",
          "tracks moved to bus D, the Cells and the Chip route are named after them");
    check(std::string(seq.track(0).label) == "SAM 1" && std::string(seq.track(3).label) == "DRUMS" && std::string(seq.track(4).label) == "EXT 1",
          "the tracks left where they were keep their names");
    const int ch = r.brain.controlTable.indexOf("t6.channel");
    r.brain.host.set(static_cast<uint16_t>(ch), 10);
    check(std::string(seq.track(5).label) == "CHP KIT", "the chip's drum channel names a kit");
    r.brain.host.set(static_cast<uint16_t>(ch), 2);
  }

  // a track's also: its notes doubled onto a second route after its chain, as that route's gear spells them
  {
    const int also = r.brain.controlTable.indexOf("t7.also");
    check(also >= 0 && r.brain.controlTable.at(static_cast<uint16_t>(also)).hi == mc::brain::routes::Chip + 1, "a track's also offers every route");
    r.brain.host.set(static_cast<uint16_t>(also), mc::brain::routes::ExtD + 1);
    size_t at = golden::tape().size();
    r.brain.voices.noteOn(seq.track(6).bus, seq.track(6).midiCh, 62, 90);
    check(golden::tape().size() == at + 2 && golden::tape().at(at).find(" D.0 93 3E 5A") != std::string::npos && golden::tape().at(at + 1).find(" E.0 93 3E 5A") != std::string::npos,
          "a note on the Cells route also on bus D");
    r.brain.voices.noteOff(seq.track(6).bus, seq.track(6).midiCh, 62);
    check(r.brain.host.get(static_cast<uint16_t>(also)) == mc::brain::routes::ExtD + 1, "the also kept");
    at = golden::tape().size();
    r.brain.voices.noteOn(seq.track(5).bus, seq.track(5).midiCh, 62, 90);
    check(golden::tape().size() == at + 1 && golden::tape().last().find(" F.") != std::string::npos, "another route's channel is not doubled");
    r.brain.voices.noteOff(seq.track(5).bus, seq.track(5).midiCh, 62);
    r.brain.host.set(static_cast<uint16_t>(also), 0);
    at = golden::tape().size();
    r.brain.voices.noteOn(seq.track(6).bus, seq.track(6).midiCh, 62, 90);
    check(golden::tape().size() == at + 1 && golden::tape().last().find(" E.0 93") != std::string::npos, "no also: the Cells route alone");
    r.brain.voices.noteOff(seq.track(6).bus, seq.track(6).midiCh, 62);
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

  // the touch surface: the scale's notes across, the cutoff up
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
        now += 1, tn.task(now);
      }
    };
    // a finger over a note, as the screen says it: the middle of its column
    auto over = [&](uint8_t id, uint8_t note, uint8_t y) {
      const auto m = tn.map();
      for (uint8_t c = 0; c < m.notes.count; ++c) if (m.notes.notes[c] == note) return tn.finger(id, mc::brain::TouchMap::middle(c, m.notes.count), y);
      check(false, "touch: the note has a column");
    };
    put("keys.root", 0), put("keys.scale", 1), put("touch.octave", 4);
    seq.withLock([&]() { seq.track(0).cutoff = 71; });
    run(30);

    size_t at = tape.size();
    over(0, 60, 80);
    check(sent(at, "B0 4A 50") == 1 && sent(at, "90 3C 64") == 1, "touch: a finger plays its note, its height the cutoff");
    check(s.keyHeld(60), "touch: the note lights as a key");
    over(1, 64, 90);
    at = tape.size();
    over(0, 62, 80);
    check(sent(at, "80 3C") == 1 && sent(at, "90 3E 64") == 1 && sent(at, "80 40") == 0, "touch: a finger slid on plays the next note, the other finger's stays");
    over(0, 64, 80);
    at = tape.size();
    tn.lift(1);
    check(sent(at, "80 40") == 0, "touch: a note two fingers hold stays with one of them");
    run(30);
    at = tape.size();
    for (int i = 0; i < 10; ++i) over(0, 64, static_cast<uint8_t>(20 + i)), run(1);
    run(30);
    check(sent(at, "B0 4A 1D") == 1, "touch: and its last value is sent");
    at = tape.size();
    tn.lift(0);
    run(5);
    char own[12];
    std::snprintf(own, sizeof(own), "B0 4A %02X", seq.track(0).cutoff);
    check(sent(at, "80 40") == 1 && sent(at, own) == 1, "touch: let go, the note ends and the cutoff springs back");

    // the beat with the clock standing: a hit at once, then every 1/16 (6 ticks, 120 ms), each half as long
    put("touch.beat", 3);
    at = tape.size();
    over(0, 60, 64);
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
    over(0, 60, 64);
    over(1, 67, 64);
    tn.lift(0);
    tn.lift(1);
    uint8_t note = 0, y = 0;
    check(sent(at, "80") == 0 && tn.held(1, note, y), "hold: lifted, both notes stay");
    over(2, 62, 64);
    check(sent(at, "80 3C") == 1 && sent(at, "80 43") == 1 && sent(at, "90 3E 64") == 1, "hold: the next touch takes their place");
    tn.lift(2);
    put("touch.hold", 0);
    check(sent(at, "80 3E") == 1, "hold: off, it ends");
    put("touch.hold", 1);
    over(0, 60, 64);
    tn.lift(0);
    run(5);
    at = tape.size();
    s.selectTrack(1);
    run(2);
    check(sent(at, "80 3C") == 1, "hold: another track chosen, it ends where it played");
    s.selectTrack(0);
    over(0, 60, 64);
    at = tape.size();
    put("play.panic", 1);
    check(sent(at, "80 3C") >= 1 && !tn.held(0, note, y), "hold: panic ends it");
    tn.lift(0);
    put("touch.hold", 0);

    // recording: a hit goes into the step playing, with its cutoff
    s.touchTool(Surface::Tool::ClearPattern);
    put("touch.beat", 3);
    seq.start();
    toTick = 0;
    if (!seq.isRecording()) seq.toggleRecord();
    run(125);  // into step 2
    over(0, 64, 100);
    run(240);
    tn.lift(0);
    const auto& tr = seq.track(0);
    check(!tr.steps[1].active && tr.steps[2].active && tr.steps[3].active && !tr.steps[4].active, "record: the steps the finger's hits fell on");
    check(seq.stepHasNote(0, 2, 64) && tr.steps[2].cutLock == 100, "record: its note and its cutoff");
    seq.stop();
    s.touchTool(Surface::Tool::ClearPattern);
    put("touch.beat", 0);

    // chords up, over the notes: the plainest at the bottom; what two of them share sounds on
    put("touch.preset", 2);
    check(tn.map().y == mc::brain::TouchAxis::Chords && b.host.get(static_cast<uint16_t>(b.controlTable.indexOf("touch.octave"))) == 3 && !tn.changed(), "presets: Chords recalled, its octave with it");
    put("touch.octave", 4);
    check(tn.changed(), "presets: a setting turned since shows");
    at = tape.size();
    over(0, 62, 80);  // the third zone of four
    check(sent(at, "90") == 3 && sent(at, "90 3E 64") && sent(at, "90 41 64") && sent(at, "90 45 64"), "chords: D minor on D in C major");
    at = tape.size();
    over(0, 62, 110);
    check(sent(at, "90") == 1 && sent(at, "90 48 64") && sent(at, "80") == 0, "chords: its seventh added, the rest held");
    at = tape.size();
    over(0, 62, 10);
    check(sent(at, "80") == 3 && sent(at, "90") == 0, "chords: and down to the note alone");
    tn.lift(0);
    put("touch.beat", 3);
    over(0, 60, 80);
    at = tape.size();
    run(480);
    check(sent(at, "90") == 15 && sent(at, "80") == 12, "chords: a beat repeats all of it");
    tn.lift(0);
    put("touch.beat", 0);

    // the notes up instead: at most eight, and the value across; chords without notes over the root
    put("touch.x", 3), put("touch.y", 20);
    check(tn.map().steps(1) == 8 && tn.map().steps(0) == 0, "notes up: eight of them");
    at = tape.size();
    tn.finger(0, 90, mc::brain::TouchMap::middle(2, 8));
    check(sent(at, "90 40 64") == 1 && sent(at, "B0 5B 5A") == 1, "notes up: the third, its reverb across");
    tn.lift(0);
    put("touch.x", 21), put("touch.y", 1);
    at = tape.size();
    tn.finger(0, 127, 20);
    check(sent(at, "90") == 4 && sent(at, "90 3C 64") == 1, "chords alone: the root's");
    tn.lift(0);
    put("touch.y", 21);
    check(tn.map().y == mc::brain::TouchAxis::Off, "the same on both ways: the second does nothing");

    // Hold's notes play on under a preset without notes, which shapes them; its values do not
    put("touch.preset", 1), put("touch.octave", 4), put("touch.hold", 1);
    over(0, 60, 30), tn.lift(0);
    run(5);
    at = tape.size();
    put("touch.preset", 3);
    run(10);
    check(sent(at, "80") == 0 && s.keyHeld(60) && sent(at, own) == 1, "presets: under Filter the held note plays on, its cutoff back");
    at = tape.size();
    tn.finger(0, 10, 99), run(5), tn.finger(1, 90, 90), run(5), tn.lift(0), run(5);
    check(sent(at, "80") == 0 && sent(at, "B0 4A 0A") == 1 && sent(at, "B0 4A 5A") == 0 && b.shape.active(), "presets: one finger shapes it, a second does nothing");
    put("touch.hold", 0);
    run(5);
    check(!s.keyHeld(60) && !b.shape.active(), "presets: Hold off, all of it goes");

    // a motion with notes: played again each bar, on its track alone
    put("touch.preset", 2), put("touch.octave", 4), put("touch.motion", 1);
    over(0, 60, 80), run(400), over(0, 64, 80), run(400), tn.lift(0);
    run(1100);
    check(tn.looping(), "motion: with notes it loops");
    at = tape.size();
    run(1920);
    check(sent(at, "90") == 4 && sent(at, "80") == 4 && sent(at, "90 43 64") == 1 && sent(at, "90 47 64") == 1, "motion: two chords a bar, their shared notes held");
    put("touch.preset", 1), put("touch.octave", 4);
    at = tape.size();
    run(1920);
    check(sent(at, "90") == 2 && sent(at, "90 40 64") == 1, "motion: another preset, the same path through it");
    s.selectTrack(1);
    run(5);
    check(!tn.looping(), "motion: another track chosen, its notes end");
    s.selectTrack(0);
    put("touch.motion", 0);
    seq.withLock([&]() { seq.track(0).bus = route; });

    // a preset kept, written and read
    put("touch.preset", 11), put("touch.x", 21), put("touch.y", 3), put("touch.hits", 7);
    tn.keep(11, "Wide pads and more");
    check(tn.current() == 11 && !tn.changed() && std::string(tn.preset(11).name) == "Wide pads an", "presets: kept, under twelve letters");
    mc::brain::TouchPreset all[mc::brain::TOUCH_PRESET_COUNT], back[mc::brain::TOUCH_PRESET_COUNT];
    for (uint8_t i = 0; i < mc::brain::TOUCH_PRESET_COUNT; ++i) all[i] = tn.preset(i);
    const std::string text = mc::brain::writeTouchPresets(all);
    std::string err;
    check(mc::brain::readTouchPresets(text, back, err) && text.find("\"slot\":12") != std::string::npos && text.find("\"slot\":1,") == std::string::npos, "presets: the file names what differs");
    bool same = true;
    for (uint8_t i = 0; i < mc::brain::TOUCH_PRESET_COUNT; ++i) same = same && mc::brain::samePreset(all[i], back[i]);
    check(same, "presets: read back the same");
    check(!mc::brain::readTouchPresets("{}", back, err) && mc::brain::samePreset(back[11], mc::brain::TOUCH_DEFAULTS[11]), "presets: no such file, the built-in ones");
    tn.give(11, mc::brain::TOUCH_DEFAULTS[11]);
    check(tn.changed(), "presets: the default back, the settings stay");
    put("touch.preset", 1);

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

  {  // the values: two where one finger lies, over the track's own, which come back when it lifts
    auto& b = r.brain;
    auto& sh = b.shape;
    auto& tn = b.touch;
    auto& tape = golden::tape();
    auto index = [&](const char* id) { return static_cast<uint16_t>(b.controlTable.indexOf(id)); };
    auto put = [&](const char* id, float v) { b.host.set(index(id), v); };
    auto is = [&](const char* id) { return static_cast<int>(b.host.get(index(id))); };
    int toTick = 0;
    auto run = [&](int ms) {
      for (int i = 0; i < ms; ++i) {
        if (seq.isPlaying() && toTick-- == 0) b.masterClock.dispatchTick(), toTick = 19;
        delay(1);
        b.task(millis());
      }
    };
    auto sent = [&](size_t from, const char* what) {
      int n = 0;
      for (size_t i = from; i < tape.size(); ++i) n += tape.at(i).find(what) != std::string::npos;
      return n;
    };
    auto cc = [](int ch, int num, int v) {
      static char s[4][12];
      static int k = 0;
      k = (k + 1) & 3;
      std::snprintf(s[k], sizeof(s[k]), "%02X %02X %02X", 0xB0 | (ch - 1), num, v);
      return static_cast<const char*>(s[k]);
    };
    auto cut = [&](int ch, int v) { return cc(ch, 0x4A, v); };
    if (seq.isPlaying()) seq.stop();
    b.surface.selectTrack(0);
    const int ch = 1;
    for (int t = 0; t < 8; ++t) {
      put(("t" + std::to_string(t + 1) + ".route").c_str(), t < 4 ? 2 : 0);  // four outside, four on the SAM2695
      put(("t" + std::to_string(t + 1) + ".channel").c_str(), t + 1);
    }
    put("t1.cutoff", 70), put("t1.resonance", 60);
    put("touch.preset", 3);
    run(50);

    size_t at = tape.size();
    tn.finger(0, 20, 100);
    run(20);
    check(sent(at, cut(ch, 20)) == 1 && sent(at, cc(ch, 0x47, 100)) == 1, "shape: a finger sets the cutoff across and the resonance up");
    check(is("t1.cutoff") == 70 && sh.home(0) == 70 && sh.home(1) == 60 && sh.active(), "shape: the track's own stay, to go back to");
    at = tape.size();
    tn.lift(0);
    run(20);
    check(sent(at, cut(ch, 70)) == 1 && sent(at, cc(ch, 0x47, 60)) == 1 && !sh.active(), "shape: lifted, both spring back");
    at = tape.size();
    run(200);
    check(tape.size() == at, "shape: and then nothing is sent");

    put("touch.hold", 1);
    tn.finger(0, 30, 90);
    run(20);
    at = tape.size();
    tn.lift(0);
    run(50);
    check(tape.size() == at && sh.active() && !tn.touched(), "hold: the shape stays when the finger lifts");
    b.surface.selectTrack(1);
    run(50);
    check(sent(at, " 4A ") == 0, "hold: on the track it was laid on, another chosen or not");
    at = tape.size();
    tn.finger(0, 40, 90);
    run(30);
    check(sent(at, cut(ch, 70)) == 1 && sent(at, cut(seq.track(1).midiCh, 40)) == 1, "hold: a touch anew goes to the chosen track, the first one's back");
    tn.lift(0);
    at = tape.size();
    put("touch.hold", 0);
    run(30);
    check(sent(at, " 4A ") == 1 && !sh.active(), "hold: off, it springs back");
    b.surface.selectTrack(0);

    // a port keeps half its room for the clock and the notes, however fast the finger and however many tracks
    put("touch.reach", 2), put("touch.reach_y", 2);
    at = tape.size();
    for (int i = 0; i < 400; ++i) tn.finger(0, static_cast<uint8_t>(i % 128), static_cast<uint8_t>(127 - i % 128)), run(1);
    size_t bytes = 0;
    int per[8] = {};
    for (size_t i = at; i < tape.size(); ++i) {
      const std::string& l = tape.at(i);
      if (l.find(" A.0 ") == std::string::npos) continue;
      bytes += (l.size() - l.find(" A.0 ") - 4) / 3;
      for (int t = 4; t < 8; ++t) {
        char head[16];
        std::snprintf(head, sizeof(head), " B%X 10", t);
        per[t] += l.find(head) != std::string::npos;
      }
    }
    check(bytes > 300 && bytes <= 400 * 3 / 2 + 60, "all: a finger never still takes at most half of the port");
    check(per[4] >= 3 && per[7] >= 3 && std::abs(per[4] - per[7]) <= 1, "all: and every track gets its turn");
    tn.finger(0, 1, 2);
    run(150);
    at = tape.size();
    run(50);
    check(tape.size() == at, "all: still, it is sent once");
    tn.lift(0);
    run(150);
    at = tape.size();
    run(50);
    check(tape.size() == at, "all: and all go back");

    // the FX page's tracks; a throw of theirs held there is what comes back
    put("touch.reach", 1), put("touch.reach_y", 1);
    s.touchPad(Bank::FxMaster, 0, true), s.touchPad(Bank::FxMaster, 0, false);  // track 1 out
    s.touchPad(Bank::FxMaster, 8 + 2, true), s.touchPad(Bank::FxMaster, 8 + 2, false);  // Dark, latched
    run(20);
    at = tape.size();
    tn.finger(0, 99, 99);
    run(150);
    check(sent(at, cut(ch, 99)) == 0 && sent(at, cut(seq.track(1).midiCh, 99)) == 1, "FX tracks: those the performance effects reach");
    at = tape.size();
    tn.lift(0);
    run(150);
    check(sent(at, cut(seq.track(1).midiCh, 12)) == 1, "FX tracks: a throw under it comes back, not the track's own");
    s.touchPad(Bank::FxMaster, 8 + 2, true), s.touchPad(Bank::FxMaster, 8 + 2, false);
    s.touchPad(Bank::FxMaster, 0, true), s.touchPad(Bank::FxMaster, 0, false);
    put("touch.reach", 0), put("touch.reach_y", 0);

    // the SAM2695's own, kept as it was
    put("touch.preset", 4), put("sam.reverb_time", 64);
    at = tape.size();
    tn.finger(0, 10, 111);
    run(20);
    check(sent(at, "34 6F") == 1 && is("sam.reverb_time") == 64, "space: the reverb's time, its own kept");
    at = tape.size();
    tn.lift(0);
    run(20);
    check(sent(at, "34 40") == 1, "space: and back");

    // the macros are an external track's
    put("touch.preset", 9);
    b.surface.selectTrack(4);
    at = tape.size();
    tn.finger(0, 5, 6);
    run(20);
    check(tape.size() == at && !sh.reaches(0), "macros: nothing on the SAM2695, whose effects' types those CCs are");
    tn.lift(0);
    b.surface.selectTrack(0);
    tn.finger(0, 5, 6);
    run(20);
    check(sent(at, cc(ch, 80, 5)) == 1 && sent(at, cc(ch, 81, 6)) == 1 && sh.reaches(0), "macros: on an external track");
    tn.lift(0);
    run(20);

    // the mixer's sends: controls of their own, and shaped on the channel used last
    put("l6.ch3.aux1", 33);
    check(is("l6.ch3.aux1") == 33 && is("l6.ch3.aux2") == 0 && sh.channel() == 2, "sends: a strip's aux is a control, its channel the one used last");
    put("touch.preset", 10);
    at = tape.size();
    tn.finger(0, 77, 88);
    run(20);
    const auto& map = b.outputs.l6.ccMap();
    check(sent(at, cc(map.midiCh, map.of(mc::gear::L6Param::Aux1, 2), 77)) == 1 && sent(at, cc(map.midiCh, map.of(mc::gear::L6Param::Aux2, 2), 88)) == 1, "sends: both on that channel");
    at = tape.size();
    tn.lift(0);
    run(20);
    check(sent(at, cc(map.midiCh, map.of(mc::gear::L6Param::Aux1, 2), 33)) == 1 && is("l6.ch3.aux1") == 33, "sends: and back to what they were");

    // the roll: none in the first quarter; a step of its own once it is over the line
    put("touch.preset", 8);
    check(is("touch.x") == 15 && is("touch.y") == 1, "preset: its two are the pickers'");
    seq.start();
    tn.finger(0, 10, 64);
    run(20);
    const int len = seq.track(0).length;
    tn.finger(0, 120, 64);  // 1/16: the step it stands on, again and again
    run(300);
    int moved = 0;
    for (int i = 0, was = seq.track(0).curStep; i < 1000; ++i) run(1), moved += seq.track(0).curStep != was, was = seq.track(0).curStep;
    check(moved == 0, "roll: 1/16 repeats one step");
    tn.lift(0);
    run(20);
    for (int i = 0, was = seq.track(0).curStep; i < 1000; ++i) run(1), moved += seq.track(0).curStep != was, was = seq.track(0).curStep;
    check(moved >= 7 && len > 1, "roll: let go, the pattern goes on");

    // a step's lock taken off would leave the track's own: the shape is said again after it
    put("touch.preset", 3);
    for (int i = 0; i < 16; ++i) s.touchStepOn(static_cast<uint8_t>(i), i % 2 == 0), seq.track(0).steps[i].cutLock = i % 4 == 0 ? 5 : 0xFF;
    tn.finger(0, 101, 50);
    at = tape.size();
    run(1000);
    check(sent(at, cut(ch, 5)) >= 1, "locks: a step's lock is still played");
    std::string lastCut;
    int asked = 0;
    for (size_t i = tape.size(); i-- > 0 && asked < 1;)
      if (tape.at(i).find(std::string("B0 4A")) != std::string::npos) lastCut = tape.at(i), ++asked;
    check(lastCut.find(cut(ch, 101)) != std::string::npos, "locks: the finger's value is the last one said");
    for (auto& st : seq.track(0).steps) st.cutLock = 0xFF, st.active = false;
    tn.lift(0);
    run(50);
    seq.stop();

    // motion: the finger's path round and round, on the clock's bars (a tick is 20 ms here, a bar 1920)
    put("touch.preset", 3), put("touch.motion", 1), put("touch.bars", 0);
    seq.start();
    toTick = 0;
    run(20 * 96);  // the second bar's first beat: the finger for half a bar, from low to high
    for (int i = 0; i < 48; ++i) tn.finger(0, static_cast<uint8_t>(i * 2), 50), run(20);
    at = tape.size();
    tn.lift(0);
    run(200);
    check(sent(at, cut(ch, 70)) == 1 && !sh.active() && tn.looping(), "motion: where no finger was, the values are back");
    auto heard = [&](size_t from) {  // the cutoffs said since, in order
      std::vector<int> v;
      for (size_t i = from; i < tape.size(); ++i) {
        const size_t p = tape.at(i).find("B0 4A ");
        if (p != std::string::npos) v.push_back(static_cast<int>(std::strtol(tape.at(i).c_str() + p + 6, nullptr, 16)));
      }
      return v;
    };
    run(20 * 48 - 200 - 40);
    at = tape.size();
    run(20 * 48 + 80);
    auto bar = heard(at);
    bool rises = bar.size() >= 45;
    for (size_t i = 1; i + 1 < bar.size(); ++i) rises = rises && bar[i] > bar[i - 1];
    check(rises && bar.front() <= 4 && bar.back() == 70, "motion: the next bar plays the path, then lets go again");
    at = tape.size();
    run(20 * 96);
    check(heard(at).size() == bar.size(), "motion: and every bar after");
    put("touch.hold", 1);
    run(20 * 96);
    at = tape.size();
    run(20 * 96);
    bar = heard(at);
    check(std::count(bar.begin(), bar.end(), 70) == 1, "motion: with Hold it stays between");
    check(sh.active(), "motion: laid all the way round");
    put("touch.hold", 0);
    b.surface.selectTrack(1);
    at = tape.size();
    run(20 * 96);
    check(sent(at, "B1 4A") == 0, "motion: it stays on the track it was drawn on");
    b.surface.selectTrack(0);
    put("touch.bars", 1);
    at = tape.size();
    run(20 * 96 * 2);
    check(heard(at).size() >= 90, "motion: two bars long, it is the bar twice");
    seq.stop();
    run(500);
    at = tape.size();
    run(20 * 96 * 2);
    check(heard(at).size() >= 90, "motion: the clock stopped, it goes on at the tempo");
    at = tape.size();
    tn.finger(0, 5, 5);
    run(100);
    tn.lift(0);
    run(20 * 96);
    check(heard(at).size() <= 4, "motion: a touch anew draws a new one");
    put("touch.motion", 0);
    run(30);
    at = tape.size();
    run(20 * 96 * 2);
    check(tape.size() == at && !tn.looping(), "motion: off, it is gone");
    put("touch.bars", 0);

    // each way with a reach of its own
    put("touch.reach_y", 2);
    at = tape.size();
    tn.finger(0, 12, 34);
    run(150);
    check(sent(at, cut(ch, 12)) == 1 && sent(at, cut(seq.track(1).midiCh, 12)) == 0 && sent(at, cc(seq.track(1).midiCh, 0x47, 34)) == 1, "reach: across this track, up all of them");
    tn.lift(0);
    run(150);
    put("touch.reach_y", 0);
    put("touch.hold", 1);
    tn.finger(0, 1, 1), tn.lift(0);
    run(20);
    put("play.panic", 1);
    check(!sh.active(), "panic: lets go of the values too");
    put("touch.hold", 0);
    tn.finger(0, 50, 50);
    check(b.host.get(index("touch.preset")) == 3, "preset: the one recalled");
    tn.lift(0);
    run(20);
  }

  if (failures) return 1;
  std::printf("touch: every check passed\n");
  return 0;
}
