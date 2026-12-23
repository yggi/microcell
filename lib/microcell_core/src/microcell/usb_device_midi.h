#pragma once
#include <Arduino.h>
#include "log.h"
#include "midi.h"
#include "usb_watch.h"

// Opt-in TinyUSB Device MIDI transport.
// Guarded so USB-Host builds (ARDUINO_USB_MODE=1) and non-OTG chips (ESP32-C3) compile
// cleanly as a zero-overhead stub without pulling in <USB.h> / TinyUSB.
#if defined(MC_ENABLE_USB_DEVICE_MIDI) && (MC_ENABLE_USB_DEVICE_MIDI == 1) && \
    defined(ARDUINO_USB_MODE) && (ARDUINO_USB_MODE == 0) && !defined(CONFIG_IDF_TARGET_ESP32C3)
  #define MC_HAS_USB_DEVICE_MIDI 1
  #include <USB.h>
  #include "esp32-hal-tinyusb.h"
  #include "tusb.h"
  // the endpoint size: Arduino 4.0 spells it right, 3.x as CFG_TUD_ENDOINT_SIZE
  #if defined(CFG_TUD_ENDPOINT_SIZE)
    #define MC_TUD_EP_SIZE CFG_TUD_ENDPOINT_SIZE
  #else
    #define MC_TUD_EP_SIZE CFG_TUD_ENDOINT_SIZE
  #endif
#else
  #define MC_HAS_USB_DEVICE_MIDI 0
#endif

// A lost connection is counted and logged (usb_watch.h) unless a device's build says 0.
#ifndef MC_USB_WATCH
  #define MC_USB_WATCH 1
#endif

namespace mc {

// Class-compliant TinyUSB MIDI Device implementing both mc::MidiIn and mc::MidiOut, with up to
// four virtual cables (ports) on one interface: cable 0 the main port, the rest named by
// `cableNames` (a configuration port, for one). A message's `port` is its cable; SysEx is
// assembled per cable and handed to onSysEx(). The descriptor is our own (the core's USBMIDI
// declares one cable only), so no USBMIDI instance may exist beside this one.
class UsbDeviceMidi : public MidiIn, public MidiOut {
public:
  static constexpr uint8_t MAX_CABLES = 4;

  bool begin(const char* productName = "microcell MIDI",
             const char* manufacturer = "microcell",
             uint8_t cables = 1,
             const char* const* cableNames = nullptr) {
#if MC_HAS_USB_DEVICE_MIDI
    if (cables < 1) cables = 1;
    if (cables > MAX_CABLES) cables = MAX_CABLES;
    descCables() = cables;
    for (uint8_t i = 0; i < MAX_CABLES; ++i) descNames()[i] = (cableNames && i < cables) ? cableNames[i] : nullptr;
    tinyusb_enable_interface(USB_INTERFACE_MIDI, descLen(cables), loadDescriptor);
    USB.manufacturerName(manufacturer);
    USB.productName(productName);
    USB.begin();
    nCables = cables;
    ready = true;
    return true;
#else
    (void)productName;
    (void)manufacturer;
    (void)cables;
    (void)cableNames;
    return false;
#endif
  }

  bool isSupported() const {
#if MC_HAS_USB_DEVICE_MIDI
    return ready;
#else
    return false;
#endif
  }

  uint8_t cables() const {
#if MC_HAS_USB_DEVICE_MIDI
    return nCables;
#else
    return 0;
#endif
  }

  // Where writes go: the cable a reply should leave by (0 the main port).
  void setTxCable(uint8_t cable) {
#if MC_HAS_USB_DEVICE_MIDI
    txCable = cable < nCables ? cable : 0;
#else
    (void)cable;
#endif
  }

  // The connection's losses since the start, for a device to show; stepped by poll()
  UsbWatch watch;

  bool poll(MidiMsg& out) override {
#if MC_HAS_USB_DEVICE_MIDI
    if (!ready) return false;
#if MC_USB_WATCH
    watchConnection();
#endif
    uint8_t pkt[4] = {0, 0, 0, 0};
    while (tud_midi_packet_read(pkt)) {
      uint8_t cable = (pkt[0] >> 4) & 0x0F;
      uint8_t cin   = pkt[0] & 0x0F;
      if (cin >= 0x08 && cin <= 0x0E) {
        out = {cable, pkt[1], pkt[2], pkt[3]};
        lastRxMs = millis();
        seenRx = true;
        return true;
      }
      if (cin == 0x0F && pkt[1] >= 0xF8) {
        out = MidiMsg::realtime(pkt[1], cable);
        return true;
      }
      if (cin >= 0x04 && cin <= 0x07 && cable < MAX_CABLES) {
        // SysEx: 4 start/continue (3 bytes), 5/6/7 end with 1/2/3 bytes
        uint8_t n = (cin == 0x04 || cin == 0x07) ? 3 : (cin == 0x05 ? 1 : 2);
        for (uint8_t i = 0; i < n; ++i) {
          if (sysex[cable].feed(pkt[1 + i])) {
            lastRxMs = millis();
            seenRx = true;
            emitSysEx(sysex[cable].data(), sysex[cable].size(), cable);
          }
        }
      }
    }
    return false;
#else
    (void)out;
    return false;
#endif
  }

  void writeRaw(const uint8_t* data, size_t len, bool markActivity = true) override {
#if MC_HAS_USB_DEVICE_MIDI
    writeOn(txCable, data, len, markActivity);
#else
    (void)data;
    (void)len;
    (void)markActivity;
#endif
  }

  // Bytes out on one cable, whatever setTxCable chose: for senders on other tasks (a clock on
  // cable 0 while replies leave on cable 1).
  void writeOn(uint8_t cable, const uint8_t* data, size_t len, bool markActivity = true) {
#if MC_HAS_USB_DEVICE_MIDI
    if (!ready || !data || len == 0) return;
    const uint8_t cn = static_cast<uint8_t>((cable < nCables ? cable : 0) << 4);
    if (data[0] == 0xF0) {
      // SysEx in 3-byte packets, the last one CIN 5/6/7 by how many bytes it ends with
      size_t i = 0;
      while (i < len) {
        size_t left = len - i;
        uint8_t pkt[4] = {0, 0, 0, 0};
        if (left > 3) {
          pkt[0] = cn | 0x04;
          pkt[1] = data[i]; pkt[2] = data[i + 1]; pkt[3] = data[i + 2];
          i += 3;
        } else {
          pkt[0] = cn | static_cast<uint8_t>(0x04 + left);
          for (size_t k = 0; k < left; ++k) pkt[1 + k] = data[i + k];
          i += left;
        }
        writePacket(pkt);
      }
    } else {
      // channel messages, possibly several back to back (an NRPN's three CCs)
      size_t i = 0;
      while (i < len) {
        uint8_t st = data[i];
        uint8_t pkt[4] = {0, 0, 0, 0};
        if (st >= 0xF8) {
          pkt[0] = cn | 0x0F; pkt[1] = st;
          writePacket(pkt);
          i += 1;
          continue;
        }
        uint8_t cin = (st >> 4) & 0x0F;
        if (cin < 0x08 || cin > 0x0E) return;
        uint8_t n = (cin == 0x0C || cin == 0x0D) ? 2 : 3;
        if (i + n > len) return;
        pkt[0] = cn | cin;
        pkt[1] = st;
        pkt[2] = data[i + 1];
        pkt[3] = n > 2 ? data[i + 2] : 0;
        writePacket(pkt);
        i += n;
      }
    }
    if (markActivity) {
      lastTxMs = millis();
      seenTx = true;
    }
#else
    (void)cable;
    (void)data;
    (void)len;
    (void)markActivity;
#endif
  }

  bool isActive(uint32_t nowMs, uint32_t winMs = 120) const override {
#if MC_HAS_USB_DEVICE_MIDI
    return (seenRx && (nowMs - lastRxMs < winMs)) ||
           (seenTx && (nowMs - lastTxMs < winMs));
#else
    (void)nowMs;
    (void)winMs;
    return false;
#endif
  }

private:
#if MC_HAS_USB_DEVICE_MIDI
  bool ready = false;
  uint8_t nCables = 1;
  uint8_t txCable = 0;
  SysExAssembler sysex[MAX_CABLES];
  volatile uint32_t lastRxMs = 0;
  volatile uint32_t lastTxMs = 0;
  volatile bool seenRx = false;
  volatile bool seenTx = false;

  void watchConnection() {
    const bool mounted = tud_mounted();
    switch (watch.step(mounted && !tud_suspended(), millis())) {
      case UsbWatch::LOST:
        // (a cable pulled looks like a computer asleep: the bus goes quiet)
        logPrintf("warning: usb lost, %s%s", mounted ? "asleep or unplugged" : "the port was reset", watch.byTouch ? ", pins touched" : "");
        break;
      case UsbWatch::BACK: logPrintf("usb back after %lu ms", static_cast<unsigned long>(watch.awayMs)); break;
      default: break;
    }
  }

  void writePacket(const uint8_t pkt[4]) {
    // a full FIFO with a host attached drains within a frame; without one, drop rather than block
    for (int tries = 0; tries < 50; ++tries) {
      if (!tud_midi_mounted()) return;
      if (tud_midi_packet_write(pkt)) return;
      delayMicroseconds(100);
    }
  }

  static uint8_t& descCables() { static uint8_t n = 1; return n; }
  static const char** descNames() { static const char* names[MAX_CABLES] = {}; return names; }

  static uint16_t descLen(uint8_t cables) {
    return static_cast<uint16_t>(TUD_MIDI_DESC_HEAD_LEN + cables * TUD_MIDI_DESC_JACK_LEN + 2 * (TUD_MIDI_DESC_EP_LEN(cables)));
  }

  // The interface descriptor for N cables, each jack named where a name was given.
  static uint16_t loadDescriptor(uint8_t* dst, uint8_t* itf) {
    static bool loaded = false;
    if (loaded) return 0;
    loaded = true;
    const uint8_t cables = descCables();
    uint8_t strIdx = tinyusb_add_string_descriptor("microcell MIDI");
    uint8_t epIn = tinyusb_get_free_in_endpoint();
    TU_VERIFY(epIn != 0);
    uint8_t epOut = tinyusb_get_free_out_endpoint();
    TU_VERIFY(epOut != 0);

    uint8_t* p = dst;
    const uint8_t head[] = {TUD_MIDI_DESC_HEAD(*itf, strIdx, cables)};
    memcpy(p, head, sizeof(head)); p += sizeof(head);
    for (uint8_t c = 1; c <= cables; ++c) {
      const char* name = descNames()[c - 1];
      uint8_t jackStr = name ? tinyusb_add_string_descriptor(name) : 0;
      const uint8_t jack[] = {TUD_MIDI_DESC_JACK_DESC(c, jackStr)};
      memcpy(p, jack, sizeof(jack)); p += sizeof(jack);
    }
    const uint8_t epo[] = {TUD_MIDI_DESC_EP(epOut, MC_TUD_EP_SIZE, cables)};
    memcpy(p, epo, sizeof(epo)); p += sizeof(epo);
    for (uint8_t c = 1; c <= cables; ++c) *p++ = TUD_MIDI_JACKID_IN_EMB(c);
    const uint8_t epi[] = {TUD_MIDI_DESC_EP(static_cast<uint8_t>(0x80 | epIn), MC_TUD_EP_SIZE, cables)};
    memcpy(p, epi, sizeof(epi)); p += sizeof(epi);
    for (uint8_t c = 1; c <= cables; ++c) *p++ = TUD_MIDI_JACKID_OUT_EMB(c);
    *itf += 2;
    return static_cast<uint16_t>(p - dst);
  }
#endif
};

// One cable of a UsbDeviceMidi as a port of its own (the music cable, the configuration cable).
class UsbDeviceCable : public MidiOut {
public:
  UsbDeviceCable(UsbDeviceMidi& d, uint8_t c) : dev(d), cable(c) {}
  void writeRaw(const uint8_t* data, size_t len, bool markActivity = true) override { dev.writeOn(cable, data, len, markActivity); }

private:
  UsbDeviceMidi& dev;
  uint8_t cable;
};

} // namespace mc
