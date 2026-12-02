#pragma once
#include <Arduino.h>
#include "midi.h"

// Opt-in TinyUSB Device MIDI transport.
// Guarded so USB-Host builds (ARDUINO_USB_MODE=1) and non-OTG chips (ESP32-C3) compile
// cleanly as a zero-overhead stub without pulling in <USB.h> / <USBMIDI.h>.
#if defined(MC_ENABLE_USB_DEVICE_MIDI) && (MC_ENABLE_USB_DEVICE_MIDI == 1) && \
    defined(ARDUINO_USB_MODE) && (ARDUINO_USB_MODE == 0) && !defined(CONFIG_IDF_TARGET_ESP32C3)
  #define MC_HAS_USB_DEVICE_MIDI 1
  #include <USB.h>
  #include <USBMIDI.h>
#else
  #define MC_HAS_USB_DEVICE_MIDI 0
#endif

namespace mc {

// Class-compliant TinyUSB MIDI Device implementing both mc::MidiIn and mc::MidiOut.
class UsbDeviceMidi : public MidiIn, public MidiOut {
public:
  bool begin(const char* productName = "microcell MIDI",
             const char* manufacturer = "microcell") {
#if MC_HAS_USB_DEVICE_MIDI
    USB.manufacturerName(manufacturer);
    USB.productName(productName);
    midi.begin();
    USB.begin();
    ready = true;
    return true;
#else
    (void)productName;
    (void)manufacturer;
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

  bool poll(MidiMsg& out) override {
#if MC_HAS_USB_DEVICE_MIDI
    if (!ready) return false;
    midiEventPacket_t pkt = {0, 0, 0, 0};
    while (midi.readPacket(&pkt)) {
      uint8_t cable = (pkt.header >> 4) & 0x0F;
      uint8_t cin   = pkt.header & 0x0F;
      if (cin >= 0x08 && cin <= 0x0E) {
        out = {cable, pkt.byte1, pkt.byte2, pkt.byte3};
        lastRxMs = millis();
        seenRx = true;
        return true;
      }
      if ((cin == 0x0F || cin == 0x05) && pkt.byte1 >= 0xF8) {
        out = MidiMsg::realtime(pkt.byte1, cable);
        return true;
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
    if (!ready || !data || len == 0) return;
    midiEventPacket_t pkt = {0, 0, 0, 0};
    if (data[0] >= 0xF8) {
      pkt.header = 0x0F;
      pkt.byte1  = data[0];
      midi.writePacket(&pkt);
    } else {
      uint8_t cin = (data[0] >> 4) & 0x0F;
      if (cin < 0x08 || cin > 0x0E) return;
      pkt.header = cin;
      pkt.byte1  = data[0];
      pkt.byte2  = (len >= 2) ? data[1] : 0;
      pkt.byte3  = (len >= 3) ? data[2] : 0;
      midi.writePacket(&pkt);
    }
    if (markActivity) {
      lastTxMs = millis();
      seenTx = true;
    }
#else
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
  USBMIDI midi;
  bool ready = false;
  volatile uint32_t lastRxMs = 0;
  volatile uint32_t lastTxMs = 0;
  volatile bool seenRx = false;
  volatile bool seenTx = false;
#endif
};

} // namespace mc
