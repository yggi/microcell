// A microcell device's update path as the flasher meets it: the firmware's own ControlProtocol and
// ota::Receiver (lib/microcell_core), compiled natively, over stdin and stdout. Each line in is a
// SysEx message in hex, optionally prefixed "<port> "; each line out is a reply in hex.
//   fake_device <slot file> [--model N] [--chip N] [--slot BYTES] [--drop EVERY] [--device ID]
//               [--version V] [--pending 1]   (pending: kept once confirmed, as its checks would)
//               [--setup 0] [--flash BYTES] [--host H] [--network N] [--password P]
// Setup (60-64, setup_sysex.h) answers unless --setup 0: a network set is joined two asks later,
// unless its password is "wrongpass", when the device opens its setup network instead.
// The slot is written to <slot file> when an update is finished. Signatures: any but all zeros.
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <string>
#include <vector>

#include <microcell/control_protocol.h>
#include <microcell/controls.h>
#include <microcell/ota/receiver.h>
#include <microcell/setup_sysex.h>

using namespace mc;

struct FileFlash : ota::Flash {
  std::string path;
  std::vector<uint8_t> slot;
  uint32_t cap = 1310720;
  uint32_t slotSize() override { return cap; }
  bool begin(uint32_t) override { slot.clear(); return true; }
  bool write(const uint8_t* d, size_t n) override { slot.insert(slot.end(), d, d + n); return true; }
  bool finish() override {
    FILE* f = fopen(path.c_str(), "wb");
    if (!f) return false;
    fwrite(slot.data(), 1, slot.size(), f);
    fclose(f);
    return true;
  }
  void abort() override { slot.clear(); }
};

struct AnyButZeros : ota::Verifier {
  bool verify(const uint8_t[32], const uint8_t s[64]) override {
    for (int i = 0; i < 64; ++i) if (s[i]) return true;
    return false;
  }
};

struct Out : MidiOut {
  void writeRaw(const uint8_t* d, size_t n, bool = true) override {
    static const char* H = "0123456789abcdef";
    std::string s;
    for (size_t i = 0; i < n; ++i) { s += H[d[i] >> 4]; s += H[d[i] & 15]; }
    std::cout << s << std::endl;
  }
};

struct Host : ControlHost {
  float get(uint16_t) override { return 0; }
  void set(uint16_t, float) override {}
  bool recall(uint8_t, uint8_t) override { return false; }
  uint8_t slotCount(uint8_t) override { return 0; }
  const char* slotName(uint8_t, uint8_t) override { return ""; }
  bool slotValue(uint8_t, uint8_t, uint16_t, float&) override { return false; }
};

struct FakeNet : SetupPort {
  uint32_t flash = 4u * 1024 * 1024;
  std::string host = "chipcell", network, password, joined, ip;
  setup::NetState state = setup::NetState::Off;
  int asks = 0;
  setup::About about() override {
    setup::About a;
    a.chip = 9;
    a.revision = 2;
    a.flash = flash;
    const uint8_t mac[6] = {0xdc, 0x54, 0x75, 0xc1, 0x02, 0xff};
    memcpy(a.mac, mac, 6);
    return a;
  }
  setup::Net net() override {
    if (state == setup::NetState::Joining && ++asks >= 2) {
      if (password == "wrongpass") { state = setup::NetState::SetupNetwork; joined = "ChipCell-Setup"; ip = "192.168.4.1"; }
      else { state = setup::NetState::Joined; joined = network; ip = "192.168.1.23"; }
    }
    setup::Net n;
    n.state = state;
    n.rssi = state == setup::NetState::Joined ? -58 : 0;
    n.host = host.c_str();
    n.network = network.c_str();
    n.joined = joined.c_str();
    n.ip = ip.c_str();
    return n;
  }
  bool setNet(const char* h, const char* nw, const char* pw) override {
    if (*h) host = h;
    if (*nw) { network = nw; password = pw; }
    else if (*pw) password = pw;
    state = network.empty() ? setup::NetState::SetupNetwork : setup::NetState::Joining;
    asks = 0;
    joined = ip = "";
    return true;
  }
};

static const Control CTL[] = {{"a", "A", "G", 0, CtlType::Int, 0, 1, 0, 1, CTL_NO_CC, 0, nullptr, 0, ""}};

int main(int argc, char** argv) {
  if (argc < 2) return 2;
  FileFlash flash;
  flash.path = argv[1];
  int model = 2, chip = 9, drop = 0;
  std::string device = "chipcell", version = "0.0.1";
  bool pending = false, withSetup = true;
  FakeNet fakeNet;
  for (int i = 2; i + 1 < argc; i += 2) {
    std::string k = argv[i];
    if (k == "--model") model = atoi(argv[i + 1]);
    else if (k == "--chip") chip = atoi(argv[i + 1]);
    else if (k == "--slot") flash.cap = static_cast<uint32_t>(atol(argv[i + 1]));
    else if (k == "--drop") drop = atoi(argv[i + 1]);
    else if (k == "--device") device = argv[i + 1];
    else if (k == "--version") version = argv[i + 1];
    else if (k == "--pending") pending = atoi(argv[i + 1]) != 0;
    else if (k == "--setup") withSetup = atoi(argv[i + 1]) != 0;
    else if (k == "--flash") fakeNet.flash = static_cast<uint32_t>(atol(argv[i + 1]));
    else if (k == "--host") fakeNet.host = argv[i + 1];
    else if (k == "--network") { fakeNet.network = argv[i + 1]; fakeNet.joined = fakeNet.network; fakeNet.ip = "192.168.1.23"; fakeNet.state = setup::NetState::Joined; }
    else if (k == "--password") fakeNet.password = argv[i + 1];
  }
  static const DeviceDecl DEV = {device.c_str(), "Fake", "0.0.1", static_cast<uint8_t>(model), CTL, 1, nullptr, 0, {0, 0, false}};
  ControlTable table(DEV);
  Host host;
  ControlProtocol proto(table, host);
  AnyButZeros verifier;
  ota::Receiver rx(flash, verifier, device.c_str(), static_cast<uint8_t>(model), static_cast<uint16_t>(chip));
  rx.setVersion(version.c_str());
  rx.setPending(pending);
  proto.setConfigPort(1);
  proto.setExtension(&rx);
  SetupSysEx setupExt(fakeNet);
  if (withSetup) proto.addExtension(&setupExt);
  Out out;
  std::string line;
  long dataSeen = 0;
  while (std::getline(std::cin, line)) {
    uint8_t port = 1;
    size_t sp = line.find(' ');
    if (sp != std::string::npos) { port = static_cast<uint8_t>(atoi(line.substr(0, sp).c_str())); line = line.substr(sp + 1); }
    std::vector<uint8_t> m;
    for (size_t i = 0; i + 1 < line.size(); i += 2) m.push_back(static_cast<uint8_t>(strtol(line.substr(i, 2).c_str(), nullptr, 16)));
    if (m.size() > SysExAssembler::CAP) continue; // the device's assembler drops it
    if (drop && m.size() > 4 && m[4] == ota::cmd::DATA && ++dataSeen % drop == 0) continue; // lost on the way
    proto.handleSysEx(m.data(), m.size(), out, port);
    if (rx.takeReboot()) std::cout << "#reboot" << std::endl;
    if (rx.takeConfirm()) rx.setPending(false);
  }
  return 0;
}
