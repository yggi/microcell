#pragma once
#include <Arduino.h>
#include <microcell/usb_midi_link.h>

#include "tiny_host_probe.h"

// The controller on the USB-A port for the brain's surface (mc::UsbMidiLink), on TinyUSB's host:
// the first MIDI device that mounts, a Novation one (VID 0x1235, the Launchkey) before any other.
// A message's port is its cable, as mc::UsbMidiHost gives it for a device with one endpoint each
// way (the Launchkey MK4 enumerated so on the Tab5, 2026-12-14: one MIDI interface, 4 jacks).
// TinyUSB runs on the task that calls task(): no task of its own.
namespace fifth {

class TinyMidiLink : public mc::UsbMidiLink {
public:
  static constexpr uint16_t VID_NOVATION = 0x1235;

  explicit TinyMidiLink(TinyHostProbe& h) : host(h) {}

  bool begin() override { return host.begin(false) == ESP_OK; }

  void task() override {
    if (!host.isInstalled()) return;
    host.pump();
    if (active >= 0 && !tuh_midi_mounted(static_cast<uint8_t>(active))) active = -1;
    if (active < 0) choose();
  }

  bool isConnected() const override { return active >= 0; }

  bool popEvent(mc::MidiMsg& out) override {
    TinyHostProbe::Packet pk;
    while (host.popPacket(pk)) {
      if (pk.idx != active) continue;
      const uint8_t cable = (pk.p[0] >> 4) & 0x0F, cin = pk.p[0] & 0x0F;
      if (cin >= 0x08 && cin <= 0x0E) {
        out = {cable, pk.p[1], pk.p[2], pk.p[3]};
        lastRxMs = millis();
        seenRx = true;
        return true;
      }
    }
    return false;
  }

  bool send(uint8_t port, const uint8_t* data, size_t len) override {
    if (active < 0 || !data || len == 0) return false;
    const uint32_t n = tuh_midi_stream_write(static_cast<uint8_t>(active), port, data, static_cast<uint32_t>(len));
    tuh_midi_write_flush(static_cast<uint8_t>(active));
    return n == len;
  }

  bool isActive(uint32_t nowMs, uint32_t winMs = 120) const override { return seenRx && nowMs - lastRxMs < winMs; }

  // The device it talks to, for the screen: "1235:0141", or "" when none.
  void name(char* out, size_t cap) const {
    out[0] = '\0';
    for (uint8_t i = 0; i < TinyHostProbe::MAX_DEVICES; ++i) {
      const auto& d = host.device(i);
      if (d.present && d.midiIdx == active && active >= 0) std::snprintf(out, cap, "%04x:%04x", d.vid, d.pid);
    }
  }

private:
  TinyHostProbe& host;
  int8_t active = -1;
  uint32_t lastRxMs = 0;
  bool seenRx = false;

  void choose() {
    int8_t any = -1;
    for (uint8_t i = 0; i < TinyHostProbe::MAX_DEVICES; ++i) {
      const auto& d = host.device(i);
      if (!d.present || d.midiIdx < 0 || !tuh_midi_mounted(static_cast<uint8_t>(d.midiIdx))) continue;
      if (d.vid == VID_NOVATION) {
        active = d.midiIdx;
        return;
      }
      if (any < 0) any = d.midiIdx;
    }
    active = any;
  }
};

}  // namespace fifth
