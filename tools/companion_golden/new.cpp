// companion as it is now, wired as its main.cpp wires it (without the screen, Wi-Fi and the web
// page), for tools/companion_golden. Follows companion as it is split into components.
#include <microcell/clock.h>
#include <microcell/log.h>
#include <microcell/params.h>
#include <microcell/scales.h>
#include <microcell/storage.h>
#include <microcell/usb_midi_host.h>
#include <microcell/cells/bridge.h>
#include "companion_host.h"
#include "surface.h"
#include "controls.h"
#include <microcell/surface/launchkey_mk4.h>
#include "routes.h"
#include "tracks.h"
#include "session.h"

namespace {

struct Rig {
  mc::Storage storage{"keycomp"};
  mc::UsbMidiHost usbMidi;
  golden::TapePort busA{"A"}, busB{"B"}, busC{"C"};
  mc::MasterClock masterClock;
  mc::MidiClockOut midiClockOut;
  mc::TransposeEngine transposeEngine{storage};
  mc::ParamRegistry params;
  mc::gear::Sam2695 samDevice{busA};
  mc::gear::LiveTrakL6max l6Device{busB, storage};
  mc::gear::CircuitTracks circuit{busC};
  mc::voice::Voices voices;
  Outputs outputs{voices, samDevice, l6Device, circuit};
  mc::surface::LaunchkeyMk4 launchkey{usbMidi};
  Sequencer sequencer{masterClock, voices, transposeEngine, storage, TRACK_DEFAULTS};
  mc::cells::Bridge cellsBridge{masterClock, voices, transposeEngine, params};
  Surface controller{outputs, sequencer, launchkey};
  // The configuration port's side: built as main.cpp builds it; the session sends it nothing.
  mc::ControlTable controlTable{companion::COMPANION};
  companion::Host host{controlTable, outputs, sequencer, transposeEngine, cellsBridge};
  mc::ControlProtocol protocol{controlTable, host};

  void boot() {
    voices.addPort(busA, &samDevice);
    voices.addPort(busB);
    voices.addPort(busC);
    voices.setRoutes(ROUTES, routes::COUNT);
    voices.setClock(millis);
    transposeEngine.load();
    controller.attachCells(&cellsBridge.loopPlayer(), &params);
    cellsBridge.registerParams();
    l6Device.begin();
    samDevice.begin();
    sequencer.begin();
    applySamVoices(sequencer, voices);
    cellsBridge.begin();
    midiClockOut.addOutput(busB);
    midiClockOut.addOutput(busC);
    masterClock.addListener(&midiClockOut);
    masterClock.addListener(&transposeEngine);
    masterClock.addListener(&sequencer);
    masterClock.addListener(&cellsBridge.loopPlayer());
    masterClock.begin();
    usbMidi.begin();
  }
  void loop() {
    launchkey.task(controller);
    char name[mc::EventLoopPlayer::NAME_CAP];
    if (cellsBridge.consumePushPopup(name, sizeof(name))) controller.notifyCellsPushed(name);
    controller.updateUi(millis());
  }
  bool clockPlaying() const { return masterClock.isPlaying(); }
  uint64_t clockUsPerTick() const { return masterClock.usPerTick(); }
  void tick() { masterClock.dispatchTick(); }
  mc::UsbMidiHost& usb() { return usbMidi; }
  void cells(const char* json) {
    mc::cells::ParseResult res;
    bool ok = cellsBridge.ingestLoopJson(json, std::strlen(json), res);
    golden::tape().note(ok ? "cells loop loaded" : std::string("cells loop refused: ") + res.error);
  }
  void buttonClick() { controller.cyclePage(); }
  void buttonHold() { controller.triggerPanic(); }
};

}  // namespace

int main() {
  static Rig rig;
  golden::Session<Rig> session(rig);
  session.run();
  golden::tape().print();
  return 0;
}
