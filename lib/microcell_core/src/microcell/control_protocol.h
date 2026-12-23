#pragma once
#include <cstddef>
#include <cstdint>
#include <cstring>

#include "controls.h"
#include "midi.h"
#include "route/router.h"

namespace mc {

// ============================================================================
// The microcell control protocol (version 1): one message set, carried alike on a configuration
// port (every channel is control), on a management channel of the main port and DIN (when
// switched on), and over the device's own WebSocket.
//
//   Set a control      NRPN: CC 99 (MSB) and CC 98 (LSB) select its pinned number, CC 6 sets the
//                      value's top 7 bits (and commits, scaled to the full range), CC 38 the low 7
//                      bits (and commits the exact 14-bit value). Values are 0..16383 over [lo, hi].
//   Recall a program   CC 0 (Bank Select MSB) picks the bank (0 the device's snapshots, an engine's
//                      own bank its presets), Program Change the slot.
//   Everything else    SysEx F0 7D 6D 63 <cmd> ... F7 (7D: non-commercial ID; 6D 63: "mc"), below.
//
// SysEx is recognised on every port and channel, since its header names it; NRPN and program
// changes only where control is (`isControl`). Numbers inside SysEx are 7-bit groups, MSB first:
// u14 two bytes, u21 three, u32 five.
//
//   01 HELLO?                          -> 02 HELLO  ver hash(u32) manifestLen(u21) mgmtCh
//                                                  id 00 version 00
//   03 MANIFEST? chunk(u14)            -> 04 MANIFEST chunk(u14) chunks(u14) <ascii bytes>
//   10 GET nrpn(u14)                   -> 11 VALUE nrpn(u14) value(u14)
//   12 GET_ALL                         -> 13 VALUES last count (nrpn(u14) value(u14))*count, in parts
//   20 NAMES? bank                     -> 21 NAMES bank count (name 00)*count
//   22 DUMP? bank slot                 -> 23 DUMP bank slot last count (nrpn value)*count, in parts
//   24 STORE bank slot                 -> 7F ACK 24 | 7E NAK 24 reason
//   30 ROUTES?                         -> 31 ROUTES first last count (route)*count, in parts
//   32 ROUTE_SET index route           -> 7F ACK 32 | 7E NAK 32 reason (an empty route removes)
//   34 ROUTES_STORE                    -> 7F ACK 34 | 7E NAK 34 reason (kept in NVS)
//   35 ROUTES_DEFAULT                  -> 7F ACK 35 (the firmware's routes again, not yet stored)
//   36 INPUTS?                         -> 37 INPUTS count (value flags way range(u14))*count learning phase result clear
//                                         how each input stands now; the configuration port only (else NAK 36 13)
//   40..48 updates                     the configuration port only (ota/receiver.h, docs)
//   70..7D cells pieces                the configuration port only (cells/library.h, docs)
//   60..64 setup                       chip, flash, MAC; Wi-Fi and host name (setup_sysex.h, docs)
//   50 FRAME?                          -> 51 FRAME w(u14) h(u14) row(u14) rows last <rgb packed 8-to-7>,
//                                         in parts of whole rows; the configuration port only (else
//                                         NAK 50 13), at most 15 a second (else NAK 50 05)
//   any unknown command                -> 7E NAK cmd 01
//
// The Universal Device Inquiry (F0 7E <ch> 06 01 F7) is answered as MIDI 1.0 says, manufacturer
// 7D, family 01 00 (microcell), the device's model, its version as four bytes.
// ============================================================================

namespace proto {
static constexpr uint8_t VERSION      = 1;
static constexpr uint8_t MANUFACTURER = 0x7D;
static constexpr uint8_t SIG0         = 0x6D; // 'm'
static constexpr uint8_t SIG1         = 0x63; // 'c'
static constexpr uint8_t FAMILY_LSB   = 0x01;
static constexpr uint8_t FAMILY_MSB   = 0x00;

enum Cmd : uint8_t {
  HELLO_REQ = 0x01, HELLO = 0x02,
  MANIFEST_REQ = 0x03, MANIFEST = 0x04,
  GET = 0x10, VALUE = 0x11, GET_ALL = 0x12, VALUES = 0x13,
  NAMES_REQ = 0x20, NAMES = 0x21, DUMP_REQ = 0x22, DUMP = 0x23, STORE = 0x24,
  ROUTES_REQ = 0x30, ROUTES = 0x31, ROUTE_SET = 0x32, ROUTES_STORE = 0x34, ROUTES_DEFAULT = 0x35,
  INPUTS_REQ = 0x36, INPUTS = 0x37,
  FRAME_REQ = 0x50, FRAME = 0x51,
  NAK = 0x7E, ACK = 0x7F,
};

enum Nak : uint8_t { NAK_UNKNOWN = 1, NAK_RANGE = 2, NAK_READONLY = 3, NAK_FAILED = 4, NAK_BUSY = 5, NAK_PORT = 13 };

static constexpr size_t MANIFEST_CHUNK = 192; // ASCII bytes a MANIFEST message carries
static constexpr uint8_t PAIRS_PER_MSG = 32;   // value pairs a VALUES or DUMP message carries
static constexpr uint8_t ROUTES_PER_MSG = 16;  // routes (12 bytes each) a ROUTES message carries
static constexpr size_t FRAME_BYTES = 168;     // RGB bytes a FRAME message carries at most (192 packed)
static constexpr uint32_t FRAME_GAP_MS = 66;   // at most 15 frames a second
} // namespace proto

// What a device with light shows (out/light.h): its frame in logical order (rows top-down, left to
// right, RGB, before gamma), and a clock for the rate. A preview, read as it stands: a frame drawn
// meanwhile may show in part.
class FrameSource {
public:
  virtual ~FrameSource() = default;
  virtual int width() const = 0;
  virtual int height() const = 0;
  virtual const uint8_t* rgb() const = 0;
  virtual uint32_t nowMs() const = 0;
};

// How a device's declared inputs stand (route/decl.h), for a page that shows them live, and what learning one is at.
struct InputNow {
  enum Flag : uint8_t { GATE = 1 << 0, KNOWN = 1 << 1, FALLS = 1 << 2 };  // held; its range was found by playing it; a press lowers its reading
  static constexpr uint8_t NO_WAY = 0x7F;
  uint8_t value = 0;       // 0..127: held, how firm; else how near
  uint8_t flags = 0;
  uint8_t way = NO_WAY;    // how it is read: the device's ways, in the order its control lists them
  uint16_t range = 0;      // how far a firm press moves its reading, in percent of its rest
};
struct InputLearning {
  enum Phase : uint8_t { IDLE = 0, HANDS_OFF, TOUCH };
  enum Result : uint8_t { NONE = 0, FOUND, NOTHING_FELT, STOPPED, DISTURBED };  // the last learning's
  static constexpr uint8_t NOBODY = 0x7F, EVERY = 0x7E;  // EVERY: where all of them rest, nothing touched
  uint8_t input = NOBODY, phase = IDLE, result = NONE;
  uint8_t clear = 0;       // how clearly a touch is felt so far, 0..127
};
class InputSource {
public:
  static constexpr uint8_t MOST = 40;  // inputs one message carries
  virtual ~InputSource() = default;
  virtual uint8_t count() const = 0;
  virtual InputNow now(uint8_t i) const = 0;
  virtual InputLearning learning() const { return {}; }
};

// Commands a part of the device answers itself (updates: ota/receiver.h), handed the payload
// between the command and F7, and whether it came on the configuration port.
class SysExExtension {
public:
  virtual ~SysExExtension() = default;
  virtual bool owns(uint8_t cmd) const = 0;
  virtual void handle(uint8_t cmd, const uint8_t* p, size_t plen, MidiOut& out, bool fromConfigPort) = 0;
};

// What a device gives the protocol: its values, and its programs.
class ControlHost {
public:
  virtual ~ControlHost() = default;
  virtual float get(uint16_t index) = 0;
  virtual void set(uint16_t index, float value) = 0;
  // A program recalled by bank and slot; false where there is none.
  virtual bool recall(uint8_t bank, uint8_t slot) = 0;
  virtual bool store(uint8_t bank, uint8_t slot) { (void)bank; (void)slot; return false; }
  // The live route table kept (NVS); false where it can't be.
  virtual bool storeRoutes() { return false; }
  virtual uint8_t slotCount(uint8_t bank) = 0;
  virtual const char* slotName(uint8_t bank, uint8_t slot) = 0;
  // A preset control's value in a stored program; false where the slot doesn't hold it.
  virtual bool slotValue(uint8_t bank, uint8_t slot, uint16_t index, float& out) = 0;
  // The version as four bytes for the identity reply.
  virtual void versionBytes(uint8_t out[4]) { out[0] = out[1] = out[2] = out[3] = 0; }
};

// Builds one SysEx message into a fixed buffer.
class SysExWriter {
public:
  static constexpr size_t CAP = 256;
  void begin(uint8_t cmd) {
    n = 0; overflow = false;
    put(0xF0); put(proto::MANUFACTURER); put(proto::SIG0); put(proto::SIG1); put(cmd);
  }
  void put(uint8_t b) { if (n < CAP) buf[n++] = b; else overflow = true; }
  void u7(uint8_t v) { put(v & 0x7F); }
  void u14(uint16_t v) { put((v >> 7) & 0x7F); put(v & 0x7F); }
  void u21(uint32_t v) { put((v >> 14) & 0x7F); put((v >> 7) & 0x7F); put(v & 0x7F); }
  void u32(uint32_t v) {
    put((v >> 28) & 0x0F); put((v >> 21) & 0x7F); put((v >> 14) & 0x7F); put((v >> 7) & 0x7F); put(v & 0x7F);
  }
  void str(const char* s) { while (s && *s) { put(static_cast<uint8_t>(*s) & 0x7F); ++s; } put(0); }
  void end() { put(0xF7); }
  const uint8_t* data() const { return buf; }
  size_t size() const { return n; }
  bool ok() const { return !overflow; }

private:
  uint8_t buf[CAP];
  size_t n = 0;
  bool overflow = false;
};

inline uint16_t rd14(const uint8_t* p) { return static_cast<uint16_t>(((p[0] & 0x7F) << 7) | (p[1] & 0x7F)); }

class ControlProtocol {
public:
  ControlProtocol(const ControlTable& t, ControlHost& h) : table(t), host(h) {}

  // Where control is: the configuration port (every channel), or the management channel
  // (1..16, 0 off) of any other port.
  void setManagementChannel(uint8_t ch) { mgmtCh = ch <= 16 ? ch : 0; }
  uint8_t managementChannel() const { return mgmtCh; }
  void setConfigPort(uint8_t port) { configPort = port; }
  uint8_t configPortId() const { return configPort; }
  // A device with routes hands over its live table; without one, the route commands are unknown.
  void setRoutes(route::RouteTable* t) { routes = t; }
  // Commands a device adds (updates, ota/receiver.h; setup, setup_sysex.h), each owning its own
  // range; without one, its commands are unknown. Up to MAX_EXTENSIONS, the first that owns wins.
  // setExtension makes `e` the only one (nullptr none); addExtension adds one beside the others.
  static constexpr size_t MAX_EXTENSIONS = 4;
  void setExtension(SysExExtension* e) {
    extensionCount = 0;
    addExtension(e);
  }
  bool addExtension(SysExExtension* e) {
    if (!e || extensionCount >= MAX_EXTENSIONS) return false;
    extensions[extensionCount++] = e;
    return true;
  }
  // A device with light hands over its frame; without one, FRAME? is unknown.
  void setFrames(FrameSource* f) { frames = f; }
  // A device whose inputs a host may watch; without one, INPUTS? is unknown.
  void setInputs(const InputSource* s) { inputs = s; }

  bool isControl(const MidiMsg& m) const {
    if (m.isRealtime()) return false;
    if (configPort != 0xFF && m.port == configPort) return true;
    return mgmtCh != 0 && m.channel() == mgmtCh;
  }

  // A channel message where control is: NRPN, Bank Select and Program Change act; true when it
  // was control's (consumed, never passed to the engine as content).
  bool handle(const MidiMsg& m) {
    if (!isControl(m)) return false;
    uint8_t ch = static_cast<uint8_t>(m.channel() - 1);
    if (m.isCc()) {
      Sel& s = sel[ch];
      switch (m.data1) {
        case 99: s.msb = m.data2 & 0x7F; s.nrpnValid = true; break;
        case 98: s.lsb = m.data2 & 0x7F; s.nrpnValid = true; break;
        case 101: case 100: s.nrpnValid = false; break; // an RPN deselects
        case 6:
          s.dataMsb = m.data2 & 0x7F;
          commit(s, static_cast<uint16_t>((s.dataMsb << 7) | s.dataMsb));
          break;
        case 38:
          commit(s, static_cast<uint16_t>((s.dataMsb << 7) | (m.data2 & 0x7F)));
          break;
        case 0: bank[ch] = m.data2 & 0x7F; break;
        default: break;
      }
      return true;
    }
    if (m.isProgramChange()) {
      host.recall(bank[ch], m.data1 & 0x7F);
      return true;
    }
    return true; // notes and the rest on a control channel are not content either
  }

  // A complete SysEx message from any port (`port` as MidiMsg::port says it, 0xFF unknown);
  // replies go to `out`. True when it was ours.
  bool handleSysEx(const uint8_t* d, size_t len, MidiOut& out, uint8_t port = 0xFF) {
    if (len >= 6 && d[0] == 0xF0 && d[1] == 0x7E && d[3] == 0x06 && d[4] == 0x01) {
      identity(out);
      return true;
    }
    if (len < 6 || d[0] != 0xF0 || d[1] != proto::MANUFACTURER || d[2] != proto::SIG0 || d[3] != proto::SIG1) return false;
    const uint8_t cmd = d[4];
    const uint8_t* p = d + 5;
    const size_t plen = len - 6; // between cmd and F7
    for (size_t e = 0; e < extensionCount; ++e) {
      if (!extensions[e]->owns(cmd)) continue;
      extensions[e]->handle(cmd, p, plen, out, configPort != 0xFF && port == configPort);
      return true;
    }
    switch (cmd) {
      case proto::HELLO_REQ: hello(out); break;
      case proto::MANIFEST_REQ:
        if (plen < 2) { nak(out, cmd, proto::NAK_RANGE); break; }
        manifest(rd14(p), out);
        break;
      case proto::GET: {
        if (plen < 2) { nak(out, cmd, proto::NAK_RANGE); break; }
        int i = table.indexOfNrpn(rd14(p));
        if (i < 0) { nak(out, cmd, proto::NAK_UNKNOWN); break; }
        w.begin(proto::VALUE);
        w.u14(table.at(i).nrpn);
        w.u14(toWire(table.at(i), host.get(i)));
        w.end();
        send(out);
        break;
      }
      case proto::GET_ALL: values(out, proto::VALUES, 0, 0, false); break;
      case proto::NAMES_REQ: {
        if (plen < 1) { nak(out, cmd, proto::NAK_RANGE); break; }
        uint8_t b = p[0];
        uint8_t count = host.slotCount(b);
        w.begin(proto::NAMES);
        w.u7(b);
        w.u7(count);
        for (uint8_t s = 0; s < count; ++s) w.str(host.slotName(b, s));
        w.end();
        if (!w.ok()) { nak(out, cmd, proto::NAK_FAILED); break; }
        send(out);
        break;
      }
      case proto::DUMP_REQ:
        if (plen < 2) { nak(out, cmd, proto::NAK_RANGE); break; }
        if (p[1] >= host.slotCount(p[0])) { nak(out, cmd, proto::NAK_RANGE); break; }
        values(out, proto::DUMP, p[0], p[1], true);
        break;
      case proto::STORE:
        if (plen < 2) { nak(out, cmd, proto::NAK_RANGE); break; }
        if (host.store(p[0], p[1])) ack(out, cmd);
        else nak(out, cmd, proto::NAK_READONLY);
        break;
      case proto::ROUTES_REQ:
        if (!routes) { nak(out, cmd, proto::NAK_UNKNOWN); break; }
        routeList(out);
        break;
      case proto::ROUTE_SET: {
        if (!routes) { nak(out, cmd, proto::NAK_UNKNOWN); break; }
        route::Route r;
        if (plen < 1 + route::ROUTE_BYTES || !route::decode(p + 1, r) || !routes->set(p[0], r)) {
          nak(out, cmd, proto::NAK_RANGE);
          break;
        }
        ack(out, cmd);
        break;
      }
      case proto::ROUTES_STORE:
        if (!routes) { nak(out, cmd, proto::NAK_UNKNOWN); break; }
        if (host.storeRoutes()) ack(out, cmd);
        else nak(out, cmd, proto::NAK_FAILED);
        break;
      case proto::ROUTES_DEFAULT:
        if (!routes) { nak(out, cmd, proto::NAK_UNKNOWN); break; }
        routes->reset();
        ack(out, cmd);
        break;
      case proto::INPUTS_REQ:
        if (!inputs) { nak(out, cmd, proto::NAK_UNKNOWN); break; }
        if (configPort == 0xFF || port != configPort) { nak(out, cmd, proto::NAK_PORT); break; }
        inputsNow(out);
        break;
      case proto::FRAME_REQ:
        if (!frames) { nak(out, cmd, proto::NAK_UNKNOWN); break; }
        if (configPort == 0xFF || port != configPort) { nak(out, cmd, proto::NAK_PORT); break; }
        frame(out);
        break;
      default:
        nak(out, cmd, proto::NAK_UNKNOWN);
        break;
    }
    return true;
  }

  // The manifest's chunk count, for HELLO and MANIFEST.
  uint16_t manifestChunks() const {
    size_t len = table.manifestLength();
    return static_cast<uint16_t>((len + proto::MANIFEST_CHUNK - 1) / proto::MANIFEST_CHUNK);
  }

private:
  struct Sel {
    uint8_t msb = 0x7F, lsb = 0x7F, dataMsb = 0;
    bool nrpnValid = false;
  };

  const ControlTable& table;
  ControlHost& host;
  uint8_t mgmtCh = 0;
  uint8_t configPort = 0xFF;
  Sel sel[16];
  uint8_t bank[16] = {};
  route::RouteTable* routes = nullptr;
  SysExExtension* extensions[MAX_EXTENSIONS] = {};
  size_t extensionCount = 0;
  FrameSource* frames = nullptr;
  const InputSource* inputs = nullptr;
  bool framed = false;
  uint32_t lastFrameMs = 0;
  SysExWriter w;

  void inputsNow(MidiOut& out) {
    const uint8_t n = inputs->count() < InputSource::MOST ? inputs->count() : InputSource::MOST;
    w.begin(proto::INPUTS);
    w.u7(n);
    for (uint8_t i = 0; i < n; ++i) {
      const InputNow in = inputs->now(i);
      w.u7(in.value);
      w.u7(in.flags);
      w.u7(in.way);
      w.u14(in.range > 0x3FFF ? 0x3FFF : in.range);
    }
    const InputLearning l = inputs->learning();
    w.u7(l.input);
    w.u7(l.phase);
    w.u7(l.result);
    w.u7(l.clear);
    w.end();
    send(out);
  }

  // The frame, a part for each run of whole rows that fits (a row wider than a part is cut to it).
  void frame(MidiOut& out) {
    const uint32_t now = frames->nowMs();
    if (framed && now - lastFrameMs < proto::FRAME_GAP_MS) { nak(out, proto::FRAME_REQ, proto::NAK_BUSY); return; }
    framed = true;
    lastFrameMs = now;
    const int W = frames->width(), H = frames->height();
    const uint8_t* rgb = frames->rgb();
    const size_t row = static_cast<size_t>(W) * 3;
    int per = row ? static_cast<int>(proto::FRAME_BYTES / row) : 1;
    if (per < 1) per = 1;
    for (int y = 0; y < H; y += per) {
      const int rows = y + per > H ? H - y : per;
      size_t n = static_cast<size_t>(rows) * row;
      if (n > proto::FRAME_BYTES) n = proto::FRAME_BYTES;
      w.begin(proto::FRAME);
      w.u14(static_cast<uint16_t>(W));
      w.u14(static_cast<uint16_t>(H));
      w.u14(static_cast<uint16_t>(y));
      w.u7(static_cast<uint8_t>(rows));
      w.u7(y + rows >= H ? 1 : 0);
      packInto(w, rgb + static_cast<size_t>(y) * row, n);
      w.end();
      send(out);
    }
  }

  // Bytes 8-to-7, as the updates pack them: for each group of up to 7, a byte of their top bits
  // (bit i for byte i), then their low 7 bits.
  static void packInto(SysExWriter& to, const uint8_t* b, size_t n) {
    for (size_t i = 0; i < n; i += 7) {
      const size_t k = n - i < 7 ? n - i : 7;
      uint8_t top = 0;
      for (size_t j = 0; j < k; ++j) top |= static_cast<uint8_t>((b[i + j] >> 7) << j);
      to.put(top);
      for (size_t j = 0; j < k; ++j) to.put(b[i + j] & 0x7F);
    }
  }

  // The live routes, in parts (an empty table is one part with count 0).
  void routeList(MidiOut& out) {
    uint8_t total = routes->size(), first = 0;
    do {
      uint8_t count = static_cast<uint8_t>(total - first);
      if (count > proto::ROUTES_PER_MSG) count = proto::ROUTES_PER_MSG;
      bool last = first + count >= total;
      w.begin(proto::ROUTES);
      w.u7(first);
      w.u7(last ? 1 : 0);
      w.u7(count);
      uint8_t b[route::ROUTE_BYTES];
      for (uint8_t i = 0; i < count; ++i) {
        route::encode(routes->at(static_cast<uint8_t>(first + i)), b);
        for (uint8_t k = 0; k < route::ROUTE_BYTES; ++k) w.put(b[k]);
      }
      w.end();
      send(out);
      first = static_cast<uint8_t>(first + count);
    } while (first < total);
  }

  // Takes bytes [from, from+cap) of the manifest as it is written: a chunk with no heap.
  struct Window {
    size_t from, cap, pos = 0;
    SysExWriter* w;
    Window& operator+=(char ch) {
      if (pos >= from && pos < from + cap) w->put(static_cast<uint8_t>(ch) & 0x7F);
      ++pos;
      return *this;
    }
    Window& operator+=(const char* s) { while (s && *s) *this += *s++; return *this; }
  };

  void commit(const Sel& s, uint16_t value14) {
    if (!s.nrpnValid) return;
    int i = table.indexOfNrpn(static_cast<uint16_t>((s.msb << 7) | s.lsb));
    if (i < 0) return;
    const Control& c = table.at(i);
    if (c.flags & CTL_REBOOT) return; // only by SysEx-free, deliberate paths (the web UI)
    host.set(static_cast<uint16_t>(i), fromWire(c, value14));
  }

  void send(MidiOut& out) { out.sysex(w.data(), w.size()); }

  void ack(MidiOut& out, uint8_t cmd) { w.begin(proto::ACK); w.u7(cmd); w.end(); send(out); }
  void nak(MidiOut& out, uint8_t cmd, uint8_t reason) { w.begin(proto::NAK); w.u7(cmd); w.u7(reason); w.end(); send(out); }

  void identity(MidiOut& out) {
    uint8_t v[4];
    host.versionBytes(v);
    const uint8_t msg[15] = {0xF0, 0x7E, 0x7F, 0x06, 0x02, proto::MANUFACTURER, proto::FAMILY_LSB, proto::FAMILY_MSB,
                             static_cast<uint8_t>(table.device().identityModel & 0x7F), 0x00,
                             static_cast<uint8_t>(v[0] & 0x7F), static_cast<uint8_t>(v[1] & 0x7F),
                             static_cast<uint8_t>(v[2] & 0x7F), static_cast<uint8_t>(v[3] & 0x7F), 0xF7};
    out.sysex(msg, sizeof(msg));
  }

  void hello(MidiOut& out) {
    w.begin(proto::HELLO);
    w.u7(proto::VERSION);
    w.u32(table.manifestHash());
    w.u21(static_cast<uint32_t>(table.manifestLength()));
    w.u7(mgmtCh);
    w.str(table.device().id);
    w.str(table.device().version);
    w.end();
    send(out);
  }

  void manifest(uint16_t chunk, MidiOut& out) {
    uint16_t chunks = manifestChunks();
    if (chunk >= chunks) { nak(out, proto::MANIFEST_REQ, proto::NAK_RANGE); return; }
    w.begin(proto::MANIFEST);
    w.u14(chunk);
    w.u14(chunks);
    Window win{static_cast<size_t>(chunk) * proto::MANIFEST_CHUNK, proto::MANIFEST_CHUNK, 0, &w};
    table.appendManifest(win);
    w.end();
    send(out);
  }

  // Every control's value (GET_ALL), or a program's preset values (DUMP), in parts.
  void values(MidiOut& out, uint8_t cmd, uint8_t b, uint8_t slot, bool fromSlot) {
    const EngineDecl* en = table.engineByBank(b);
    uint8_t scope = 0;
    if (en) scope = static_cast<uint8_t>((en - table.device().engines) + 1);
    // which controls: all (GET_ALL), the device's snapshot (bank 0), or an engine's preset controls
    auto takes = [&](const Control& c) {
      if (c.nrpn == CTL_NO_NRPN) return false;
      if (!fromSlot) return c.type != CtlType::Trigger;
      if (!(c.flags & CTL_PRESET)) return false;
      return en ? c.scope == scope : true;
    };
    uint16_t total = 0;
    for (uint16_t i = 0; i < table.size(); ++i) if (takes(table.at(i))) ++total;
    uint16_t sent = 0;
    uint16_t i = 0;
    do {
      uint8_t count = 0;
      uint16_t j = i;
      // count this part first
      while (j < table.size() && count < proto::PAIRS_PER_MSG) { if (takes(table.at(j))) ++count; ++j; }
      bool last = sent + count >= total;
      w.begin(cmd);
      if (fromSlot) { w.u7(b); w.u7(slot); }
      w.u7(last ? 1 : 0);
      w.u7(count);
      for (; i < j; ++i) {
        const Control& c = table.at(i);
        if (!takes(c)) continue;
        float v = c.def;
        if (fromSlot) { if (!host.slotValue(b, slot, i, v)) v = c.def; }
        else v = host.get(i);
        w.u14(c.nrpn);
        w.u14(toWire(c, v));
      }
      w.end();
      send(out);
      sent = static_cast<uint16_t>(sent + count);
    } while (sent < total);
  }
};

} // namespace mc
