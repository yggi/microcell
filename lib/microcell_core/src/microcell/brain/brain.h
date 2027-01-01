#pragma once
// The brain of a DAW-less rig, wired once: a master clock, eight tracks, the keys' transpose, a Cells
// loop, the gear on its MIDI ports (A the SAM2695, B the LiveTrak L6max, C external gear, and D more of it on a device with a fourth), the
// Launchkey MK4's pages and the controls the configuration port reaches. A device builds one around
// its own ports and USB host, then calls wire(), opens its ports, calls start(), and runs task() from
// its loop. Companion and fifth both run it; tools/companion_golden plays it and compares every byte.
// Lifted from devices/companion/src/main.cpp @ 7eb0874 (its wiring, in the order it ran).
#include <Arduino.h>
#include <microcell/cells/bridge.h>
#include <microcell/clock.h>
#include <microcell/control_protocol.h>
#include <microcell/controls.h>
#include <microcell/event_loop.h>
#include <microcell/params.h>
#include <microcell/scales.h>
#include <microcell/storage.h>
#include <microcell/surface/launchkey_mk4.h>
#include <microcell/usb_midi_link.h>
#include "host.h"
#include "routes.h"
#include "surface.h"
#include "touch.h"
#include "touch_gear.h"
#include "touch_notes.h"
#include "touch_shape.h"
#include "tracks.h"

namespace mc {
namespace brain {

class Brain {
public:
  // `decl` names the device and lists its controls (the brain's rows and any of its own). `portD`: a
  // fourth port, for a device that has one; its table then lists the routes with D (controls.h). `portE`:
  // the device's own engines, beside a port D; its table then lists the Cells route too. `portF`: its chip, beside
  // a port E; the Chip route then too.
  Brain(mc::Storage& st, mc::MidiOut& portA, mc::MidiOut& portB, mc::MidiOut& portC, mc::UsbMidiLink& usbLink,
        const mc::DeviceDecl& decl, mc::MidiOut* portD = nullptr, mc::MidiOut* portE = nullptr, mc::MidiOut* portF = nullptr)
      : storage(st), busA(portA), busB(portB), busC(portC), busD(portD), busE(portD ? portE : nullptr), busF(busE ? portF : nullptr), usb(usbLink), transposeEngine(st), samDevice(portA),
        l6Device(portB, st), circuit(portC), outputs{voices, samDevice, l6Device, circuit}, launchkey(usbLink),
        sequencer(masterClock, voices, transposeEngine, st, TRACK_DEFAULTS),
        cellsBridge(masterClock, voices, transposeEngine, params), surface(outputs, sequencer, launchkey),
        touchGear(sequencer, outputs), shape(sequencer, touchGear), touchNotes(sequencer, shape), touch(sequencer, transposeEngine, touchNotes, shape), controlTable(decl), host(controlTable, outputs, sequencer, transposeEngine, cellsBridge),
        protocol(controlTable, host) {}

  // Ports and routes into the voices, the keys' saved state, the Cells loop onto the surface, and a
  // set from the configuration port redrawing the surface. Sends nothing.
  void wire() {
    voices.addPort(busA, &samDevice);
    voices.addPort(busB);
    voices.addPort(busC);
    if (busD) voices.addPort(*busD);
    if (busE) voices.addPort(*busE, &mc::voice::tonelessGear());  // (its instruments' knobs are CC 70 to 77)
    if (busF) voices.addPort(*busF);
    voices.setRoutes(ROUTES, busF ? routes::COUNT_WITH_CHIP : busE ? routes::COUNT_WITH_CELLS : busD ? routes::COUNT_WITH_D : routes::COUNT);
    voices.setClock(millis);
    host.onChanged([](void* self) { static_cast<Brain*>(self)->surface.notifyExternalConfigChanged(); }, this);
    touchNotes.wire(
      [](void* self, uint8_t note, uint8_t vel, bool drum) {
        const uint8_t ch = drum ? 10 : 1;  // as the Launchkey's keys and its drum pads
        static_cast<Brain*>(self)->surface.onLk4KeybedMsg(vel ? mc::MidiMsg::noteOn(ch, note, vel) : mc::MidiMsg::noteOff(ch, note));
      },
      [](void* self) { return static_cast<Brain*>(self)->surface.activeTrackIdx(); }, this);
    touch.wire([](void* self) { return static_cast<Brain*>(self)->surface.activeTrackIdx(); },
               [](void* self) { return static_cast<Brain*>(self)->surface.isDrumSeqTrack(); }, this);
    shape.wire({[](void* self) { return static_cast<Brain*>(self)->surface.activeTrackIdx(); },
                [](void* self) { return static_cast<Brain*>(self)->surface.fxTargetMask(); },
                [](void* self) { return static_cast<Brain*>(self)->surface.activeL6StripIdx(); },
                [](void* self, TouchAxis a, uint8_t track) {
                  const auto& s = static_cast<Brain*>(self)->surface;
                  return a == TouchAxis::Reverb     ? s.fxHolds(ux::pad::FX_REVERB, track)
                         : a == TouchAxis::Chorus   ? s.fxHolds(ux::pad::FX_CHORUS, track)
                         : a == TouchAxis::Cutoff   ? s.fxHolds(ux::pad::FX_DARK, track)
                         : a == TouchAxis::VibDepth ? s.fxHolds(ux::pad::FX_VIBRATO, track)
                                                    : -1;
                },
                [](void* self) { static_cast<Brain*>(self)->surface.fxRollAgain(); }, this});
    host.attachTouch(&touch, &shape);
    transposeEngine.load();
    surface.attachCells(&cellsBridge.loopPlayer(), &params);
  }

  // What moves the tracks from scene to scene (song_player.h), where a device plays songs: before start().
  void attachSong(mc::ClockListener* s) { song = s; }

  // Once the ports are open: the gear's state, the tracks, the SAM2695's parts, the Cells loop, and the
  // 24 PPQN clock fanned out to clock out (ports B and C, and D), the keys, the tracks and the loop.
  void start() {
    l6Device.begin();
    samDevice.begin();
    sequencer.begin();
    nameTracks(sequencer);
    applySamVoices(sequencer, voices);
    cellsBridge.begin();
    midiClockOut.addOutput(busB);
    midiClockOut.addOutput(busC);
    if (busD) midiClockOut.addOutput(*busD);
    masterClock.addListener(&midiClockOut);
    masterClock.addListener(&transposeEngine);
    if (song) masterClock.addListener(song);
    masterClock.addListener(&sequencer);
    masterClock.addListener(&cellsBridge.loopPlayer());
    masterClock.begin();
  }

  // The Launchkey's messages into the surface (and the USB stack's events), then the surface's feedback.
  void task(uint32_t nowMs) {
    launchkey.task(surface);
    char name[mc::EventLoopPlayer::NAME_CAP];
    if (cellsBridge.consumePushPopup(name, sizeof(name))) surface.notifyCellsPushed(name);
    touch.task(nowMs);
    surface.updateUi(nowMs);
  }

  // A message from the configuration port: NRPN sets and reads; SysEx answered on `reply`.
  void config(const mc::MidiMsg& m) { protocol.handle(m); }
  void configSysEx(const uint8_t* d, size_t n, mc::MidiOut& reply, uint8_t port) { protocol.handleSysEx(d, n, reply, port); }

  mc::Storage& storage;
  mc::MidiOut& busA;
  mc::MidiOut& busB;
  mc::MidiOut& busC;
  mc::MidiOut* busD;  // none on a device with three
  mc::MidiOut* busE;  // the device's own engines: none on a device without
  mc::MidiOut* busF;  // its chip: likewise
  mc::UsbMidiLink& usb;
  mc::MasterClock masterClock;
  mc::MidiClockOut midiClockOut;
  mc::TransposeEngine transposeEngine;
  mc::ParamRegistry params;
  mc::gear::Sam2695 samDevice;
  mc::gear::LiveTrakL6max l6Device;
  mc::gear::CircuitTracks circuit;
  mc::voice::Voices voices;
  Outputs outputs;
  mc::surface::LaunchkeyMk4 launchkey;
  Sequencer sequencer;
  mc::cells::Bridge cellsBridge;
  Surface surface;
  TouchGear touchGear;  // a touch surface, where a device has one: what its values go to, the values, the notes, the fingers
  TouchShape shape;
  TouchNotes touchNotes;
  Touch touch;
  mc::ControlTable controlTable;
  Host host;
  mc::ControlProtocol protocol;

private:
  mc::ClockListener* song = nullptr;  // hears each tick before the tracks do
};

}  // namespace brain
}  // namespace mc
