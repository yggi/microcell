#pragma once
#include <Arduino.h>
#include <cstring>
#include "usb/usb_host.h"

struct UsbMidiEvent {
  uint8_t port;   // 0 = standard MIDI port, 1 = DAW port
  uint8_t status; // MIDI status byte (e.g. 0x90, 0x80, 0xB0, 0xE0)
  uint8_t data1;
  uint8_t data2;
};

class UsbMidiHost {
public:
  bool begin() {
    usb_host_config_t hostCfg = {};
    hostCfg.skip_phy_setup = false;
    hostCfg.intr_flags = ESP_INTR_FLAG_LEVEL1;
    if (usb_host_install(&hostCfg) != ESP_OK) return false;

    usb_host_client_config_t clientCfg = {};
    clientCfg.is_synchronous = false;
    clientCfg.max_num_event_msg = 8;
    clientCfg.async.client_event_callback = onClientEvent;
    clientCfg.async.callback_arg = this;
    return usb_host_client_register(&clientCfg, &clientHdl) == ESP_OK;
  }

  void task() {
    uint32_t flags = 0;
    usb_host_lib_handle_events(0, &flags);
    if (clientHdl) {
      usb_host_client_handle_events(clientHdl, 0);
    }
  }

  bool isConnected() const { return connected && outCount > 0; }

  bool popEvent(UsbMidiEvent& out) {
    if (qTail == qHead) return false;
    out = queue[qTail];
    qTail = (qTail + 1) % QUEUE_SIZE;
    return true;
  }

  // Send raw MIDI bytes (Channel Voice or SysEx) to logical port 0 (MIDI) or 1 (DAW)
  bool send(uint8_t port, const uint8_t* data, size_t len) {
    if (!isConnected() || !data || len == 0) return false;

    // Devices with 2 bulk OUT endpoints use endpoint[port] + cable 0;
    // devices with 1 bulk OUT endpoint multiplex ports via USB cable nibble.
    uint8_t epIdx = (outCount >= 2 && port < outCount) ? port : 0;
    uint8_t cable = (outCount >= 2) ? 0 : (port & 0x0F);

    for (int tries = 0; tries < 25; ++tries) {
      if (!outBusy[epIdx]) break;
      task();
      delay(1);
    }
    if (outBusy[epIdx]) return false;

    usb_transfer_t* xfer = outXfers[epIdx];
    size_t maxPkts = xfer->data_buffer_size / 4;
    size_t pkts = packUsbMidi(data, len, xfer->data_buffer, maxPkts, cable);
    if (pkts == 0) return false;

    xfer->num_bytes = pkts * 4;
    outBusy[epIdx] = true;
    if (usb_host_transfer_submit(xfer) != ESP_OK) {
      outBusy[epIdx] = false;
      return false;
    }
    return true;
  }

private:
  static constexpr size_t QUEUE_SIZE = 64;
  static constexpr size_t MAX_EPS = 4;

  usb_host_client_handle_t clientHdl = nullptr;
  usb_device_handle_t devHdl = nullptr;
  bool connected = false;

  uint8_t claimedIntfs[8] = {};
  uint8_t claimedCount = 0;

  usb_transfer_t* inXfers[MAX_EPS] = {};
  uint8_t inCount = 0;

  usb_transfer_t* outXfers[MAX_EPS] = {};
  volatile bool outBusy[MAX_EPS] = {};
  uint8_t outCount = 0;

  UsbMidiEvent queue[QUEUE_SIZE] = {};
  volatile uint8_t qHead = 0;
  volatile uint8_t qTail = 0;

  void pushEvent(uint8_t port, uint8_t status, uint8_t d1, uint8_t d2) {
    uint8_t next = (qHead + 1) % QUEUE_SIZE;
    if (next == qTail) return; // Drop if full
    queue[qHead] = {port, status, d1, d2};
    qHead = next;
  }

  static size_t packUsbMidi(const uint8_t* data, size_t len, uint8_t* dst,
                            size_t maxPkts, uint8_t cable) {
    const uint8_t cn = (cable & 0x0F) << 4;
    if (data[0] == 0xF0) {
      size_t n = 0, i = 0;
      while (i < len) {
        if (n >= maxPkts) return 0;
        size_t rem = len - i;
        uint8_t* p = dst + n * 4;
        if (rem > 3) {
          p[0] = cn | 0x04;
          p[1] = data[i];
          p[2] = data[i + 1];
          p[3] = data[i + 2];
          i += 3;
        } else {
          p[0] = cn | (rem == 1 ? 0x05 : (rem == 2 ? 0x06 : 0x07));
          p[1] = data[i];
          p[2] = rem >= 2 ? data[i + 1] : 0;
          p[3] = rem >= 3 ? data[i + 2] : 0;
          i += rem;
        }
        ++n;
      }
      return n;
    }

    uint8_t cin = (data[0] >> 4) & 0x0F;
    if (cin < 0x08 || cin > 0x0E || maxPkts < 1) return 0;
    dst[0] = cn | cin;
    dst[1] = data[0];
    dst[2] = (len >= 2) ? data[1] : 0;
    dst[3] = (len >= 3) ? data[2] : 0;
    return 1;
  }

  void claimOnce(uint8_t intfNum, uint8_t alt) {
    for (uint8_t i = 0; i < claimedCount; ++i) {
      if (claimedIntfs[i] == intfNum) return;
    }
    if (claimedCount < 8 &&
        usb_host_interface_claim(clientHdl, devHdl, intfNum, alt) == ESP_OK) {
      claimedIntfs[claimedCount++] = intfNum;
    }
  }

  void openDevice(uint8_t addr) {
    if (usb_host_device_open(clientHdl, addr, &devHdl) != ESP_OK) return;

    const usb_config_desc_t* cfgDesc = nullptr;
    if (usb_host_get_active_config_descriptor(devHdl, &cfgDesc) != ESP_OK || !cfgDesc) {
      return;
    }

    const uint8_t* raw = reinterpret_cast<const uint8_t*>(cfgDesc);
    size_t offset = 0;
    bool inMidiIntf = false;
    uint8_t curIntf = 0, curAlt = 0;

    while (offset < cfgDesc->wTotalLength) {
      auto* desc = reinterpret_cast<const usb_standard_desc_t*>(raw + offset);
      if (desc->bLength == 0) break;

      if (desc->bDescriptorType == USB_B_DESCRIPTOR_TYPE_INTERFACE) {
        auto* intf = reinterpret_cast<const usb_intf_desc_t*>(desc);
        inMidiIntf = (intf->bInterfaceClass == 0x01 && intf->bInterfaceSubClass == 0x03);
        curIntf = intf->bInterfaceNumber;
        curAlt = intf->bAlternateSetting;
      } else if (inMidiIntf && desc->bDescriptorType == USB_B_DESCRIPTOR_TYPE_ENDPOINT) {
        auto* ep = reinterpret_cast<const usb_ep_desc_t*>(desc);
        if ((ep->bmAttributes & USB_BM_ATTRIBUTES_XFERTYPE_MASK) == USB_BM_ATTRIBUTES_XFER_BULK) {
          claimOnce(curIntf, curAlt);
          if ((ep->bEndpointAddress & 0x80) && inCount < MAX_EPS) {
            usb_transfer_t* xfer = nullptr;
            if (usb_host_transfer_alloc(ep->wMaxPacketSize, 0, &xfer) == ESP_OK) {
              xfer->device_handle = devHdl;
              xfer->bEndpointAddress = ep->bEndpointAddress;
              xfer->num_bytes = ep->wMaxPacketSize;
              xfer->callback = onInTransfer;
              xfer->context = this;
              inXfers[inCount++] = xfer;
            }
          } else if (!(ep->bEndpointAddress & 0x80) && outCount < MAX_EPS) {
            usb_transfer_t* xfer = nullptr;
            if (usb_host_transfer_alloc(ep->wMaxPacketSize, 0, &xfer) == ESP_OK) {
              xfer->device_handle = devHdl;
              xfer->bEndpointAddress = ep->bEndpointAddress;
              xfer->callback = onOutTransfer;
              xfer->context = this;
              outBusy[outCount] = false;
              outXfers[outCount++] = xfer;
            }
          }
        }
      }
      offset += desc->bLength;
    }

    connected = true;
    for (uint8_t i = 0; i < inCount; ++i) {
      usb_host_transfer_submit(inXfers[i]);
    }
  }

  void closeDevice() {
    connected = false;
    for (uint8_t i = 0; i < inCount; ++i) {
      if (inXfers[i]) {
        usb_host_endpoint_halt(devHdl, inXfers[i]->bEndpointAddress);
        usb_host_endpoint_flush(devHdl, inXfers[i]->bEndpointAddress);
        usb_host_transfer_free(inXfers[i]);
        inXfers[i] = nullptr;
      }
    }
    for (uint8_t i = 0; i < outCount; ++i) {
      if (outXfers[i]) {
        usb_host_transfer_free(outXfers[i]);
        outXfers[i] = nullptr;
      }
      outBusy[i] = false;
    }
    inCount = outCount = 0;

    for (uint8_t i = 0; i < claimedCount; ++i) {
      usb_host_interface_release(clientHdl, devHdl, claimedIntfs[i]);
    }
    claimedCount = 0;

    if (devHdl) {
      usb_host_device_close(clientHdl, devHdl);
      devHdl = nullptr;
    }
  }

  static void onClientEvent(const usb_host_client_event_msg_t* msg, void* arg) {
    auto* self = static_cast<UsbMidiHost*>(arg);
    if (msg->event == USB_HOST_CLIENT_EVENT_NEW_DEV) {
      self->openDevice(msg->new_dev.address);
    } else if (msg->event == USB_HOST_CLIENT_EVENT_DEV_GONE) {
      self->closeDevice();
    }
  }

  static void onInTransfer(usb_transfer_t* xfer) {
    auto* self = static_cast<UsbMidiHost*>(xfer->context);
    if (!self->connected) return;

    uint8_t epIdx = 0;
    for (uint8_t i = 0; i < self->inCount; ++i) {
      if (self->inXfers[i] == xfer) {
        epIdx = i;
        break;
      }
    }

    if (xfer->status == USB_TRANSFER_STATUS_COMPLETED) {
      for (int i = 0; i + 4 <= xfer->actual_num_bytes; i += 4) {
        uint8_t b0 = xfer->data_buffer[i];
        uint8_t cable = (b0 >> 4) & 0x0F;
        uint8_t cin = b0 & 0x0F;
        if (cin >= 0x08 && cin <= 0x0E) {
          uint8_t port = (self->inCount >= 2) ? epIdx : cable;
          self->pushEvent(port, xfer->data_buffer[i + 1],
                          xfer->data_buffer[i + 2], xfer->data_buffer[i + 3]);
        }
      }
    }
    if (self->connected) {
      usb_host_transfer_submit(xfer);
    }
  }

  static void onOutTransfer(usb_transfer_t* xfer) {
    auto* self = static_cast<UsbMidiHost*>(xfer->context);
    for (uint8_t i = 0; i < self->outCount; ++i) {
      if (self->outXfers[i] == xfer) {
        self->outBusy[i] = false;
        break;
      }
    }
  }
};
