#pragma once
#include <Arduino.h>
#include <cstdio>

#include "esp32-hal-tinyusb.h"
#include "tusb.h"

#include "host_probe.h"

// The USB-A port as a host on TinyUSB, Arduino 4.0's own host stack on the P4's high-speed
// controller (tinyusb_host_init, rhport 1, esp32-hal-tinyusb.c; read, not run). Its hub driver and
// MIDI host class are built into the core (tusb_config.h: CFG_TUH_HUB 2, CFG_TUH_MIDI 1). The check
// tries it because ESP-USB on this core saw the Launchkey connect and never reset the port (Tab5,
// 2026-12-14).
namespace fifth {

class TinyHostProbe : public HostProbe {
public:
  static constexpr uint8_t MAX_DEVICES = 8;

  struct Device {
    bool present = false;
    uint8_t addr = 0;
    uint16_t vid = 0, pid = 0;
    tusb_speed_t speed = TUSB_SPEED_INVALID;
    bool isHub = false;
    int8_t midiIdx = -1;
    volatile uint32_t midiMessages = 0;
    volatile uint8_t last[4] = {};
  };

  static TinyHostProbe* self;

  // `ownTask`: TinyUSB runs in a task of its own (the hardware test); without one, whoever reads the
  // MIDI pumps it (pump(), fifth's brain from its own task), so the callbacks, the reads and the
  // writes all run on one task, as TinyUSB wants.
  esp_err_t begin(bool ownTask = true) {
    self = this;
    const esp_err_t err = tinyusb_host_init();
    if (err != ESP_OK) return err;
    if (ownTask) xTaskCreatePinnedToCore(taskMain, "tuh", 6144, this, 5, &task, 0);
    installed = true;
    return ESP_OK;
  }
  void pump() { tuh_task_ext(0, false); }

  // A MIDI device's state, by slot.
  const Device& device(uint8_t i) const { return devs[i]; }

  // Each packet a MIDI device sent, with the MIDI index it came from, in the order they came.
  struct Packet {
    uint8_t idx;
    uint8_t p[4];
  };
  bool popPacket(Packet& out) {
    if (rxTail == rxHead) return false;
    out = rx[rxTail];
    rxTail = (rxTail + 1) % RX_SIZE;
    return true;
  }

  bool isInstalled() const override { return installed; }
  const char* modeWord() const override { return "TinyUSB HS"; }
  uint8_t maxDevices() const override { return MAX_DEVICES; }
  bool present(uint8_t i) const override { return devs[i].present; }
  uint8_t deviceCount() const override {
    uint8_t n = 0;
    for (const auto& d : devs) n += d.present ? 1 : 0;
    return n;
  }
  uint8_t midiCount() const override {
    uint8_t n = 0;
    for (const auto& d : devs) n += (d.present && d.midiIdx >= 0) ? 1 : 0;
    return n;
  }
  uint32_t midiMessages() const override {
    uint32_t n = 0;
    for (const auto& d : devs) n += d.present ? d.midiMessages : 0;
    return n;
  }
  uint32_t newDevents() const override { return mounts; }

  void line(uint8_t i, char* out, size_t cap) const override {
    const Device& d = devs[i];
    std::snprintf(out, cap, "#%u %04x:%04x %s%s%s", d.addr, d.vid, d.pid, speedWord(d.speed), d.isHub ? " hub" : "",
                  d.midiIdx >= 0 ? " MIDI" : "");
  }
  void midiTail(uint8_t i, char* out, size_t cap) const override {
    const Device& d = devs[i];
    if (d.midiIdx < 0) {
      out[0] = '\0';
      return;
    }
    std::snprintf(out, cap, "  %lu msgs, last %02X %02X %02X", (unsigned long)d.midiMessages, d.last[1], d.last[2],
                  d.last[3]);
  }

  static const char* speedWord(tusb_speed_t s) {
    switch (s) {
      case TUSB_SPEED_LOW: return "low 1.5";
      case TUSB_SPEED_FULL: return "full 12";
      case TUSB_SPEED_HIGH: return "high 480";
      default: return "?";
    }
  }

  // from TinyUSB's callbacks, in the tuh task
  void mounted(uint8_t addr) {
    ++mounts;
    // tuh_midi_mount_cb comes first (the class's set_config runs before the device's mount
    // callback, TinyUSB 0.21.0 usbh.c), so keep what it recorded
    Device* d = slotFor(addr);
    if (!d) {
      d = freeSlot();
      if (!d) return;
      *d = Device{};
    }
    d->present = true;
    d->addr = addr;
    tuh_vid_pid_get(addr, &d->vid, &d->pid);
    d->speed = tuh_speed_get(addr);
    tusb_desc_device_t desc;
    if (tuh_descriptor_get_device_local(addr, &desc)) d->isHub = desc.bDeviceClass == TUSB_CLASS_HUB;
  }
  void unmounted(uint8_t addr) {
    if (Device* d = slotFor(addr)) d->present = false;
  }
  void midiMounted(uint8_t idx, uint8_t addr) {
    ++midiMounts;
    Device* d = slotFor(addr);
    if (!d) {
      d = freeSlot();  // the MIDI interface comes up before the device's mount callback
      if (!d) return;
      *d = Device{};
      d->present = true;
      d->addr = addr;
    }
    d->midiIdx = static_cast<int8_t>(idx);
  }
  void midiDescribed(uint8_t jacks) {
    ++midiDescs;
    midiJacks = jacks;
  }
  // "mounts 1, MIDI seen 1 (6 jacks), MIDI mounted 1"
  void countsLine(char* out, size_t cap) const override {
    std::snprintf(out, cap, "mounts %lu, MIDI seen %lu (%u jacks), MIDI mounted %lu", (unsigned long)mounts,
                  (unsigned long)midiDescs, (unsigned)midiJacks, (unsigned long)midiMounts);
  }
  void midiUnmounted(uint8_t idx) {
    for (auto& d : devs)
      if (d.midiIdx == idx) d.midiIdx = -1;
  }
  void midiReceived(uint8_t idx) {
    Device* d = nullptr;
    for (auto& x : devs)
      if (x.present && x.midiIdx == idx) d = &x;
    uint8_t p[4];
    while (tuh_midi_packet_read(idx, p)) {
      if (!d || (p[0] & 0x0F) < 0x02) continue;  // padding and reserved
      d->midiMessages = d->midiMessages + 1;
      for (int k = 0; k < 4; ++k) d->last[k] = p[k];
      const uint16_t next = (rxHead + 1) % RX_SIZE;
      if (next == rxTail) continue;  // full: the reader is behind, drop the newest
      rx[rxHead].idx = idx;
      for (int k = 0; k < 4; ++k) rx[rxHead].p[k] = p[k];
      rxHead = next;
    }
  }

private:
  bool installed = false;
  TaskHandle_t task = nullptr;
  volatile uint32_t mounts = 0, midiDescs = 0, midiMounts = 0;
  volatile uint8_t midiJacks = 0;
  Device devs[MAX_DEVICES];
  static constexpr uint16_t RX_SIZE = 256;
  Packet rx[RX_SIZE];
  volatile uint16_t rxHead = 0, rxTail = 0;

  static void taskMain(void*) {
    for (;;) tuh_task_ext(UINT32_MAX, false);
  }
  Device* slotFor(uint8_t addr) {
    for (auto& d : devs)
      if (d.present && d.addr == addr) return &d;
    return nullptr;
  }
  Device* freeSlot() {
    for (auto& d : devs)
      if (!d.present) return &d;
    return nullptr;
  }
};

inline TinyHostProbe* TinyHostProbe::self = nullptr;

}  // namespace fifth

// TinyUSB's host callbacks (weak in the core): hand them to the probe
extern "C" {
void tuh_mount_cb(uint8_t addr) {
  if (fifth::TinyHostProbe::self) fifth::TinyHostProbe::self->mounted(addr);
}
void tuh_umount_cb(uint8_t addr) {
  if (fifth::TinyHostProbe::self) fifth::TinyHostProbe::self->unmounted(addr);
}
void tuh_midi_mount_cb(uint8_t idx, const tuh_midi_mount_cb_t* m) {
  if (fifth::TinyHostProbe::self) fifth::TinyHostProbe::self->midiMounted(idx, m->daddr);
}
void tuh_midi_descriptor_cb(uint8_t, const tuh_midi_descriptor_cb_t* desc) {
  if (fifth::TinyHostProbe::self) fifth::TinyHostProbe::self->midiDescribed(desc->jack_num);
}
void tuh_midi_umount_cb(uint8_t idx) {
  if (fifth::TinyHostProbe::self) fifth::TinyHostProbe::self->midiUnmounted(idx);
}
void tuh_midi_rx_cb(uint8_t idx, uint32_t) {
  if (fifth::TinyHostProbe::self) fifth::TinyHostProbe::self->midiReceived(idx);
}
}
