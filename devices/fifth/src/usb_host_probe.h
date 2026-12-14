#pragma once
#include <Arduino.h>
#include <cstdio>
#include <cstring>

#include "soc/usb_dwc_struct.h"
#include "usb/usb_host.h"

// The USB-A port as a host, for the hardware test: every device that enumerates (through a hub too)
// listed with its IDs, speed and class, and every USB MIDI streaming interface claimed and read, so
// its messages are counted and the last one shown.
//
// `fsls_only` runs the P4's high-speed controller as a full-speed host. ESP-USB's hub driver has no
// transaction translator, so without it a full-speed device (nearly every MIDI controller) behind a
// high-speed hub does not enumerate (ESP-USB host guide, "Limitations"; read, not run). The check
// starts with it on and can be restarted with it off to see the difference.
//
// The IDF that Arduino 4.0.0 bundles (6.1.1) has no USB_DWC_HAL_INIT_HAS_CONFIG, so ESP-USB refuses
// `fsls_only` with ESP_ERR_NOT_SUPPORTED (esp-usb host/usb/src/hcd_dwc.c, hcd_port_init; seen on a
// Tab5 2026-12-14). Then the host is installed with its root port unpowered, the controller's
// HCFG.FSLSSupp bit is set by hand (what that HAL config does, usb_dwc_ll_hcfg_set_fsls_supp_only)
// and the port is powered: the HAL's set_defaults ran at install and does not run again until a
// port recovery, which this test does not do (IDF 6.1.1 usb_dwc_hal.c; read, not run).
//
// Unlike mc::UsbMidiHost (one device), this holds several; a host for fifth's real firmware will
// grow from it into the library.
namespace fifth {

class UsbHostProbe {
public:
  static constexpr uint8_t MAX_DEVICES = 8;
  static constexpr uint8_t MAX_MIDI_EPS = 4;

  struct Device {
    bool present = false;
    uint8_t addr = 0;
    uint16_t vid = 0, pid = 0;
    uint8_t devClass = 0;
    usb_speed_t speed = USB_SPEED_FULL;
    bool isHub = false;
    bool isMidi = false;
    char product[32] = "";
    usb_device_handle_t hdl = nullptr;
    usb_transfer_t* in[MAX_MIDI_EPS] = {};
    uint8_t inCount = 0;
    uint8_t claimed[4] = {};
    uint8_t claimedCount = 0;
    volatile uint32_t midiMessages = 0;
    volatile uint8_t last[4] = {};  // the last USB-MIDI event packet
  };

  // Installs the host on the high-speed controller (the USB-A port) and starts its task on core 0.
  // Returns the install's error code (ESP_OK when it is up).
  enum class Mode : uint8_t { High, FullIdf, FullRegister };

  esp_err_t begin(bool fslsOnly) {
    usb_host_config_t cfg = {};
    cfg.skip_phy_setup = false;
    cfg.intr_flags = ESP_INTR_FLAG_LEVEL1;
    cfg.fsls_only = fslsOnly;
    mode = fslsOnly ? Mode::FullIdf : Mode::High;
    esp_err_t err = usb_host_install(&cfg);
    if (err == ESP_ERR_NOT_SUPPORTED && fslsOnly) {
      cfg.fsls_only = false;
      cfg.root_port_unpowered = true;
      err = usb_host_install(&cfg);
      if (err != ESP_OK) return err;
      USB_DWC_HS.hcfg_reg.fslssupp = 1;
      err = usb_host_lib_set_root_port_power(true);
      if (err != ESP_OK) return err;
      mode = Mode::FullRegister;
    }
    if (err != ESP_OK) return err;
    usb_host_client_config_t ccfg = {};
    ccfg.is_synchronous = false;
    ccfg.max_num_event_msg = 16;
    ccfg.async.client_event_callback = onClientEvent;
    ccfg.async.callback_arg = this;
    err = usb_host_client_register(&ccfg, &client);
    if (err != ESP_OK) return err;
    xTaskCreatePinnedToCore(taskMain, "usbh", 6144, this, 5, &task, 0);
    installed = true;
    return ESP_OK;
  }

  bool isInstalled() const { return installed; }
  uint32_t newDevents() const { return newDevEvents; }
  // The root port as the controller sees it (HPRT): "pwr 1 conn 1 en 0 spd 1 oc 0"; spd 0 high,
  // 1 full, 2 low. Connected but never enabled means the port reset or the speed did not work out.
  // Whether the controller's interrupt can reach the host library: host mode, global interrupt
  // enable, a port interrupt pending, the port interrupt unmasked. A port interrupt pending and
  // unmasked with the global enable on, yet no new device, means the ISR is not running.
  void irqLine(char* out, size_t cap) const {
    std::snprintf(out, cap, "host %u gie %u prtint %u/%u det %u", (unsigned)USB_DWC_HS.gintsts_reg.curmod,
                  (unsigned)USB_DWC_HS.gahbcfg_reg.glbllntrmsk, (unsigned)USB_DWC_HS.gintsts_reg.prtint,
                  (unsigned)USB_DWC_HS.gintmsk_reg.prtintmsk, (unsigned)USB_DWC_HS.hprt_reg.prtconndet);
  }
  void portLine(char* out, size_t cap) const {
    const auto& h = USB_DWC_HS.hprt_reg;
    std::snprintf(out, cap, "pwr %u conn %u en %u spd %u oc %u", (unsigned)h.prtpwr, (unsigned)h.prtconnsts,
                  (unsigned)h.prtena, (unsigned)h.prtspd, (unsigned)h.prtovrcurract);
  }
  bool fslsOnly() const { return mode != Mode::High; }
  // Whether the controller really holds full-speed-only now (HCFG.FSLSSupp), whichever way it was set.
  bool fslsBit() const { return USB_DWC_HS.hcfg_reg.fslssupp; }
  const char* modeWord() const {
    switch (mode) {
      case Mode::FullIdf: return "FS-only";
      case Mode::FullRegister: return "FS-only (HCFG)";
      default: return "HS";
    }
  }

  uint8_t deviceCount() const {
    uint8_t n = 0;
    for (const auto& d : devs) n += d.present ? 1 : 0;
    return n;
  }
  uint8_t midiCount() const {
    uint8_t n = 0;
    for (const auto& d : devs) n += (d.present && d.isMidi) ? 1 : 0;
    return n;
  }
  uint32_t midiMessages() const {
    uint32_t n = 0;
    for (const auto& d : devs) n += d.present ? d.midiMessages : 0;
    return n;
  }
  const Device& device(uint8_t i) const { return devs[i]; }

  static const char* speedWord(usb_speed_t s) {
    switch (s) {
      case USB_SPEED_LOW: return "low 1.5";
      case USB_SPEED_FULL: return "full 12";
      case USB_SPEED_HIGH: return "high 480";
      default: return "?";
    }
  }

  // One line per device for the screen and the report: "3 0x1235:0x0141 full 12 MIDI Launchkey Mini"
  void line(uint8_t i, char* out, size_t cap) const {
    const Device& d = devs[i];
    std::snprintf(out, cap, "#%u %04x:%04x %s%s%s %s", d.addr, d.vid, d.pid, speedWord(d.speed),
                  d.isHub ? " hub" : "", d.isMidi ? " MIDI" : "", d.product);
  }

private:
  usb_host_client_handle_t client = nullptr;
  TaskHandle_t task = nullptr;
  bool installed = false;
  Mode mode = Mode::High;
  volatile uint32_t newDevEvents = 0;
  Device devs[MAX_DEVICES];

  static void taskMain(void* arg) {
    auto* self = static_cast<UsbHostProbe*>(arg);
    for (;;) {
      uint32_t flags = 0;
      usb_host_lib_handle_events(pdMS_TO_TICKS(5), &flags);
      usb_host_client_handle_events(self->client, pdMS_TO_TICKS(5));
    }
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

  static void copyString(const usb_str_desc_t* s, char* out, size_t cap) {
    out[0] = '\0';
    if (!s) return;
    size_t n = 0;
    const size_t chars = (s->bLength - 2) / 2;
    for (size_t i = 0; i < chars && n + 1 < cap; ++i) {
      const uint16_t c = s->wData[i];
      out[n++] = (c >= 0x20 && c < 0x7F) ? static_cast<char>(c) : '?';
    }
    out[n] = '\0';
  }

  void claimOnce(Device& d, uint8_t intf, uint8_t alt) {
    for (uint8_t i = 0; i < d.claimedCount; ++i)
      if (d.claimed[i] == intf) return;
    if (d.claimedCount < sizeof(d.claimed) && usb_host_interface_claim(client, d.hdl, intf, alt) == ESP_OK)
      d.claimed[d.claimedCount++] = intf;
  }

  void open(uint8_t addr) {
    Device* d = freeSlot();
    if (!d) return;
    *d = Device{};
    if (usb_host_device_open(client, addr, &d->hdl) != ESP_OK) return;
    d->addr = addr;
    d->present = true;

    usb_device_info_t info;
    if (usb_host_device_info(d->hdl, &info) == ESP_OK) {
      d->speed = info.speed;
      copyString(info.str_desc_product, d->product, sizeof(d->product));
    }
    const usb_device_desc_t* dd = nullptr;
    if (usb_host_get_device_descriptor(d->hdl, &dd) == ESP_OK && dd) {
      d->vid = dd->idVendor;
      d->pid = dd->idProduct;
      d->devClass = dd->bDeviceClass;
      d->isHub = dd->bDeviceClass == 0x09;
    }
    if (d->isHub) return;  // the host library's hub driver owns it

    const usb_config_desc_t* cfg = nullptr;
    if (usb_host_get_active_config_descriptor(d->hdl, &cfg) != ESP_OK || !cfg) return;
    const uint8_t* raw = reinterpret_cast<const uint8_t*>(cfg);
    size_t off = 0;
    bool inMidi = false;
    uint8_t curIntf = 0, curAlt = 0;
    while (off < cfg->wTotalLength) {
      auto* desc = reinterpret_cast<const usb_standard_desc_t*>(raw + off);
      if (desc->bLength == 0) break;
      if (desc->bDescriptorType == USB_B_DESCRIPTOR_TYPE_INTERFACE) {
        auto* intf = reinterpret_cast<const usb_intf_desc_t*>(desc);
        inMidi = intf->bInterfaceClass == 0x01 && intf->bInterfaceSubClass == 0x03;
        curIntf = intf->bInterfaceNumber;
        curAlt = intf->bAlternateSetting;
        if (inMidi) d->isMidi = true;
      } else if (inMidi && desc->bDescriptorType == USB_B_DESCRIPTOR_TYPE_ENDPOINT) {
        auto* ep = reinterpret_cast<const usb_ep_desc_t*>(desc);
        const bool bulk = (ep->bmAttributes & USB_BM_ATTRIBUTES_XFERTYPE_MASK) == USB_BM_ATTRIBUTES_XFER_BULK;
        if (bulk && (ep->bEndpointAddress & 0x80) && d->inCount < MAX_MIDI_EPS) {
          claimOnce(*d, curIntf, curAlt);
          usb_transfer_t* x = nullptr;
          if (usb_host_transfer_alloc(ep->wMaxPacketSize, 0, &x) == ESP_OK) {
            x->device_handle = d->hdl;
            x->bEndpointAddress = ep->bEndpointAddress;
            x->num_bytes = ep->wMaxPacketSize;
            x->callback = onIn;
            x->context = d;
            d->in[d->inCount++] = x;
          }
        }
      }
      off += desc->bLength;
    }
    for (uint8_t i = 0; i < d->inCount; ++i) usb_host_transfer_submit(d->in[i]);
  }

  void close(usb_device_handle_t hdl) {
    for (auto& d : devs) {
      if (!d.present || d.hdl != hdl) continue;
      d.present = false;
      for (uint8_t i = 0; i < d.inCount; ++i) {
        usb_host_endpoint_halt(d.hdl, d.in[i]->bEndpointAddress);
        usb_host_endpoint_flush(d.hdl, d.in[i]->bEndpointAddress);
        usb_host_transfer_free(d.in[i]);
        d.in[i] = nullptr;
      }
      d.inCount = 0;
      for (uint8_t i = 0; i < d.claimedCount; ++i) usb_host_interface_release(client, d.hdl, d.claimed[i]);
      d.claimedCount = 0;
      usb_host_device_close(client, d.hdl);
      d.hdl = nullptr;
    }
  }

  static void onClientEvent(const usb_host_client_event_msg_t* msg, void* arg) {
    auto* self = static_cast<UsbHostProbe*>(arg);
    if (msg->event == USB_HOST_CLIENT_EVENT_NEW_DEV) {
      ++self->newDevEvents;
      if (!self->slotFor(msg->new_dev.address)) self->open(msg->new_dev.address);
    } else if (msg->event == USB_HOST_CLIENT_EVENT_DEV_GONE) {
      self->close(msg->dev_gone.dev_hdl);
    }
  }

  static void onIn(usb_transfer_t* x) {
    auto* d = static_cast<Device*>(x->context);
    if (!d->present) return;
    if (x->status == USB_TRANSFER_STATUS_COMPLETED) {
      for (int i = 0; i + 4 <= x->actual_num_bytes; i += 4) {
        const uint8_t cin = x->data_buffer[i] & 0x0F;
        if (cin < 0x02) continue;  // padding and reserved
        d->midiMessages = d->midiMessages + 1;
        for (int k = 0; k < 4; ++k) d->last[k] = x->data_buffer[i + k];
      }
    }
    if (d->present && x->status != USB_TRANSFER_STATUS_NO_DEVICE) usb_host_transfer_submit(x);
  }
};

}  // namespace fifth
