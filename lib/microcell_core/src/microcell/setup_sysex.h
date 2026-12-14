#pragma once
// Setting a device up over the control protocol (docs/control-protocol.md, "Setup"): what it is
// made of (chip, flash, MAC) and its network (Wi-Fi, host name), so a host on a USB cable can set
// it up before the device is on any network. The flasher's last steps use it: a page served over
// https can't reach http://<host>.local, but it can reach the configuration port. Pure: the chip
// and the network are the device's (setup_sysex_esp.h).
//
//   60 ABOUT?                -> 61 ABOUT chip(u7) revision(u14) flash(u32) MAC (6 bytes packed: 7)
//   62 NET?                  -> 63 NET state(u7) rssi(u7, -dBm, 0 unknown)
//                                  <"host\0network\0joined\0ip\0" packed 8-to-7>
//   64 NET_SET <"host\0network\0password\0" packed 8-to-7>
//                            -> 7F ACK 64, then the device joins; 7E NAK 64 02 (a bad name or
//                               length), 13 (not the configuration port), 04 (not kept)
//
// NET_SET: an empty host keeps the host; an empty network keeps the network (and its password); an
// empty password with the same network keeps the password. Answer NET? again to see it join.
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <initializer_list>

#include "control_protocol.h"
#include "ota/receiver.h"

namespace mc {

namespace setup {
static constexpr uint8_t ABOUT_REQ = 0x60, ABOUT = 0x61, NET_REQ = 0x62, NET = 0x63, NET_SET = 0x64;
static constexpr size_t HOST_MAX = 31;     // an mDNS label, as NetShell keeps it
static constexpr size_t NETWORK_MAX = 32;  // an SSID
static constexpr size_t PASSWORD_MAX = 63; // WPA2's passphrase

enum class NetState : uint8_t { Off = 0, Joining = 1, Joined = 2, SetupNetwork = 3 };

struct About {
  uint8_t chip = 0;      // as an ESP image header says it (esp32s3 9, esp32c3 5, esp32p4 18)
  uint16_t revision = 0; // major * 100 + minor
  uint32_t flash = 0;    // bytes of flash on the chip
  uint8_t mac[6] = {};
};

struct Net {
  NetState state = NetState::Off;
  int8_t rssi = 0;           // dBm, 0 unknown
  const char* host = "";     // mDNS name, without .local
  const char* network = "";  // the network it is set to join
  const char* joined = "";   // the network it is on (its own setup network when there)
  const char* ip = "";
};

// A host name as mDNS takes it: 1..31 of a-z, 0-9 and '-', neither first nor last a '-'.
inline bool validHost(const char* h) {
  const size_t n = std::strlen(h);
  if (n == 0 || n > HOST_MAX || h[0] == '-' || h[n - 1] == '-') return false;
  for (size_t i = 0; i < n; ++i) {
    const char c = h[i];
    if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-')) return false;
  }
  return true;
}
} // namespace setup

// What the device hands over: its chip, its network, and a way to set the network.
class SetupPort {
public:
  virtual ~SetupPort() = default;
  virtual setup::About about() = 0;
  virtual setup::Net net() = 0;
  // Validated already (empty fields keep what is set); true once kept and the device is joining.
  virtual bool setNet(const char* host, const char* network, const char* password) = 0;
};

class SetupSysEx : public SysExExtension {
public:
  explicit SetupSysEx(SetupPort& p) : port(p) {}

  bool owns(uint8_t c) const override { return c >= setup::ABOUT_REQ && c <= setup::NET_SET; }

  void handle(uint8_t c, const uint8_t* p, size_t plen, MidiOut& out, bool fromConfigPort) override {
    switch (c) {
      case setup::ABOUT_REQ: about(out); break;
      case setup::NET_REQ: net(out); break;
      case setup::NET_SET:
        if (!fromConfigPort) { nak(out, c, proto::NAK_PORT); break; }
        set(p, plen, out);
        break;
      default: nak(out, c, proto::NAK_UNKNOWN); break;
    }
  }

private:
  SetupPort& port;
  SysExWriter w;

  void send(MidiOut& out) { out.sysex(w.data(), w.size()); }
  void ack(MidiOut& out, uint8_t cmd) { w.begin(proto::ACK); w.u7(cmd); w.end(); send(out); }
  void nak(MidiOut& out, uint8_t cmd, uint8_t reason) { w.begin(proto::NAK); w.u7(cmd); w.u7(reason); w.end(); send(out); }

  void packed(const uint8_t* bytes, size_t n) {
    uint8_t buf[200];
    const size_t m = ota::pack7(bytes, n, buf, sizeof(buf));
    for (size_t i = 0; i < m; ++i) w.put(buf[i]);
  }

  void about(MidiOut& out) {
    const setup::About a = port.about();
    w.begin(setup::ABOUT);
    w.u7(a.chip);
    w.u14(a.revision);
    w.u32(a.flash);
    packed(a.mac, 6);
    w.end();
    send(out);
  }

  void net(MidiOut& out) {
    const setup::Net n = port.net();
    uint8_t text[setup::HOST_MAX + setup::NETWORK_MAX * 2 + 16 + 4];
    size_t len = 0;
    for (const char* s : {n.host, n.network, n.joined, n.ip}) {
      const size_t k = s ? std::strlen(s) : 0;
      if (len + k + 1 > sizeof(text)) break;
      if (k) std::memcpy(text + len, s, k);
      len += k;
      text[len++] = 0;
    }
    w.begin(setup::NET);
    w.u7(static_cast<uint8_t>(n.state));
    w.u7(static_cast<uint8_t>(n.rssi < 0 && n.rssi > -128 ? -n.rssi : 0));
    packed(text, len);
    w.end();
    send(out);
  }

  void set(const uint8_t* p, size_t plen, MidiOut& out) {
    char text[setup::HOST_MAX + setup::NETWORK_MAX + setup::PASSWORD_MAX + 3 + 1] = {};
    const size_t n = plen ? ota::unpack7(p, plen, reinterpret_cast<uint8_t*>(text), sizeof(text) - 1) : 0;
    const char* field[3] = {"", "", ""};
    size_t at = 0;
    for (int f = 0; f < 3; ++f) {
      if (at >= n) { nak(out, setup::NET_SET, proto::NAK_RANGE); return; }
      field[f] = text + at;
      const void* z = std::memchr(text + at, 0, n - at);
      if (!z) { nak(out, setup::NET_SET, proto::NAK_RANGE); return; }
      at = static_cast<size_t>(static_cast<const char*>(z) - text) + 1;
    }
    const char* host = field[0];
    const char* network = field[1];
    const char* password = field[2];
    if ((*host && !setup::validHost(host)) || std::strlen(network) > setup::NETWORK_MAX ||
        std::strlen(password) > setup::PASSWORD_MAX || (*password && std::strlen(password) < 8)) {
      nak(out, setup::NET_SET, proto::NAK_RANGE);
      return;
    }
    if (port.setNet(host, network, password)) ack(out, setup::NET_SET);
    else nak(out, setup::NET_SET, proto::NAK_FAILED);
  }
};

} // namespace mc
