#pragma once
#include <cstddef>
#include <cstdint>
#include <cstdio>

#include "soc/usb_dwc_struct.h"

// What the USB-A check asks of a host stack, so it can run on ESP-USB or on TinyUSB, whichever
// works on this core (a third Tab5 run, 2026-12-14, saw ESP-USB see a connection and never reset
// the port).
namespace fifth {

class HostProbe {
public:
  virtual ~HostProbe() = default;
  virtual bool isInstalled() const = 0;
  virtual const char* modeWord() const = 0;
  virtual uint8_t maxDevices() const = 0;
  virtual bool present(uint8_t i) const = 0;
  virtual uint8_t deviceCount() const = 0;
  virtual uint8_t midiCount() const = 0;
  virtual uint32_t midiMessages() const = 0;
  virtual uint32_t newDevents() const = 0;
  // "#1 1235:0141 full 12 MIDI Launchkey"
  virtual void line(uint8_t i, char* out, size_t cap) const = 0;
  // "  14 msgs, last 90 3C 64", empty when the device is not MIDI
  virtual void midiTail(uint8_t i, char* out, size_t cap) const = 0;
  // the stack's own counters, for when a device enumerates and its MIDI does not come up
  virtual void countsLine(char* out, size_t cap) const { out[0] = '\0'; }

  // The high-speed controller's registers, the same whichever stack drives it.
  // HPRT: "pwr 1 conn 1 en 0 spd 1 oc 0"; spd 0 high, 1 full, 2 low. Connected but never enabled
  // means the port reset or the speed did not work out.
  static void portLine(char* out, size_t cap) {
    const auto& h = USB_DWC_HS.hprt_reg;
    std::snprintf(out, cap, "pwr %u conn %u en %u spd %u oc %u", (unsigned)h.prtpwr, (unsigned)h.prtconnsts,
                  (unsigned)h.prtena, (unsigned)h.prtspd, (unsigned)h.prtovrcurract);
  }
  // Host mode, global interrupt enable, port interrupt pending/unmasked, connect detected. A port
  // interrupt pending and masked is ESP-USB's debounce lock: the ISR ran and handed the connection on.
  static void irqLine(char* out, size_t cap) {
    std::snprintf(out, cap, "host %u gie %u prtint %u/%u det %u", (unsigned)USB_DWC_HS.gintsts_reg.curmod,
                  (unsigned)USB_DWC_HS.gahbcfg_reg.glbllntrmsk, (unsigned)USB_DWC_HS.gintsts_reg.prtint,
                  (unsigned)USB_DWC_HS.gintmsk_reg.prtintmsk, (unsigned)USB_DWC_HS.hprt_reg.prtconndet);
  }
};

}  // namespace fifth
